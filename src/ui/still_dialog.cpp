// File > Export still: a small window of its own beside the outliner, as Export video's. A preset sets the file and
// how large the game draws it; the size, the HUD and the layers beside it (core/layers.h) are chosen under it. The bottom
// line says what will be made and about how long it takes.

#include <algorithm>
#include <cmath>
#include <ctime>
#include <iterator>
#include <string>
#include <vector>

#include "core/file_names.h"
#include "core/overlay_tracks.h"
#include "core/still_settings.h"
#include "ui/director_ui.h"
#include "ui/files.h"

#include "imgui_internal.h"

namespace gta6d::ui {

namespace {

constexpr Choice kStillPresets[] = {
    {0, "Quick", "A PNG of the picture as it is, at once"},
    {1, "Best", "Every shade the game drew (16 bits), drawn at twice the size: a few seconds"},
};
constexpr Choice kStillFiles[] = {
    {0, "PNG", "8 bits a channel: opens anywhere"},
    {1, "PNG 16-bit", "Every shade the game drew (it draws 10 bits), for grading"},
};
constexpr Choice kStillDetail[] = {
    {1.0f, "1x", "The picture as the game draws it"},
    {1.5f, "1.5x", "Drawn at 1.5 times the size and made smaller by the game: finer"},
    {2.0f, "2x", "Drawn at twice the size: the finest, and the game slows for a few seconds"},
};
// Where the game cannot draw larger but the still can be joined from narrower views (core/render_samples.h).
constexpr Choice kStillParts[] = {
    {1.0f, "1x", "The picture as the game draws it"},
    {2.0f, "2x", "Drawn as 2 x 2 narrower views and joined: twice as wide and high, with the game's own detail"},
    {3.0f, "3x", "3 x 3 views: three times as wide and high; slower"},
};
constexpr Choice kStillSamples[] = {
    {1.0f, "Off", "One frame of the game"},
    {8.0f, "8", "The mean of 8 frames, the camera moved by less than a pixel between them: smooth edges and hair"},
    {16.0f, "16", "16 frames: smoother"},
    {32.0f, "32", "32 frames: the smoothest, slower"},
};
constexpr Choice kLensFrames[] = {
    {0, "Off", "The editor's own blur, made of the picture and its depth"},
    {64, "64", "The blur of a real lens: 64 frames, each taken from another point of its glass. What is behind a blurred edge "
               "shows through it, as in a camera"},
    {128, "128", "128 frames: smoother where the blur is wide, twice as slow"},
    {256, "256", "256 frames: for something very near in front of the lens"},
};
constexpr Choice kNoLens[] = {{0, "Off", "Not with the phone's viewfinder: it is drawn into every frame, and the lens would blur it"}};
// In core/layers.h kLayers' order.
constexpr Choice kStillLayers[] = {
    {0, "Depth", "How far everything is: a 16-bit PNG, black at the camera and white at the distance chosen below, which a text "
                 "file beside it says. Glass, smoke, rain and fine hair are not in it"},
    {1, "Green screen", "The people and vehicles alone, cut out on green. The edges are sharp: for a clean cut turn depth of field "
                        "off, or focus on them"},
    {2, "Matte", "White where the people and vehicles are, black elsewhere. Its edges are sharp, and glass, smoke, rain and fine "
                 "hair are not in it"},
    {3, "Clean plate", "The picture without the people and vehicles, and without their shadows. Props, lights and smoke stay"},
    {4, "Overlays", "Each of the film's overlays alone, and the picture without them. One that ends in (Screen), (Add) or (Multiply) is "
                    "laid over that picture in this way; any other is a PNG that is see-through where it covers nothing."},
};
static_assert(std::size(kStillLayers) == std::size(kLayers));
constexpr Choice kDepthEnds[] = {
    {10, "10 m", "Black at the camera, white from 10 m on: the finest steps, for a face or a room"},
    {25, "25 m", "Black at the camera, white from 25 m on"},
    {50, "50 m", "Black at the camera, white from 50 m on: a street"},
    {200, "200 m", "Black at the camera, white from 200 m on"},
    {1000, "1 km", "Black at the camera, white from 1 km on: a view over the city"},
};
constexpr int kStillHeights[] = {720, 1080, 1440, 2160};
// What this still cannot have (`overlays`: the film has some), left out of what the window says it will be: it stays chosen, and the still's own answer
// says what is missing.
void LeaveOut(const StillNow& still, bool viewfinder, bool overlays, StillSettings* settings) {
  if (!still.finer || viewfinder) settings->lens = 0;
  if (!still.can_layer || settings->lens > 0) settings->layers = {};
  if (!still.no_depth.empty()) settings->layers.depth = settings->layers.green = settings->layers.matte = false;
  if (!overlays) settings->layers.overlays = false;
}
constexpr const char* kStillHeightNames[] = {"720p", "1080p", "1440p", "2160p"};
static_assert(std::size(kStillHeightNames) == std::size(kStillHeights));

}  // namespace

// Whom a layer cuts out: everyone of the film, or those ticked in a list that stays open. By item; none is everyone.
void DirectorUi::WhoField(const char* window, std::vector<int>* who) {
  std::vector<const Item*> there;
  for (const Item& item : doc_->shot().items) {
    if (item.kind == ItemKind::Actor || item.kind == ItemKind::Vehicle) there.push_back(&item);
  }
  const auto chosen = [&](int id) { return std::find(who->begin(), who->end(), id) != who->end(); };
  // Another scene's are no one here.
  who->erase(std::remove_if(who->begin(), who->end(),
                            [&](int id) { return std::none_of(there.begin(), there.end(), [&](const Item* one) { return one->id == id; }); }),
             who->end());
  std::string label = there.empty() ? "Nobody in this scene" : "Everyone, and every vehicle";
  if (!who->empty()) {
    label.clear();
    for (const Item* one : there) {
      if (chosen(one->id)) label += (label.empty() ? "" : ", ") + one->name;
    }
  }
  const ImVec2 at = ImGui::GetCursorScreenPos();
  RowLabel("Cut out");
  const ImVec2 box_min = ImGui::GetCursorScreenPos();
  const ImVec2 box_max(at.x + row_width_, box_min.y + px(28));
  ImDrawList* list = ImGui::GetWindowDrawList();
  const std::string name = std::string(window) + ":who";
  boxes_[name] = Rect{box_min.x, box_min.y, box_max.x - box_min.x, box_max.y - box_min.y};
  ImGui::PushID(name.c_str());
  ImGui::BeginDisabled(there.empty());
  const bool clicked = ImGui::InvisibleButton("##box", ImVec2(std::max(1.0f, box_max.x - box_min.x), px(28)));
  const bool hovered = ImGui::IsItemHovered();
  const bool open = ImGui::IsPopupOpen("##who");
  Recessed(list, box_min, box_max, px(5), hovered || open ? color::kInsetHover : color::kInset);
  DrawTextFit(list, fonts_.body, ImVec2(box_min.x + px(8), box_min.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)),
              box_max.x - box_min.x - px(30), there.empty() ? color::kTextDim : color::kText, label);
  const ImVec2 tip(box_max.x - px(13), box_min.y + px(14));
  list->AddTriangleFilled(ImVec2(tip.x - px(4), tip.y - px(2)), ImVec2(tip.x + px(4), tip.y - px(2)), ImVec2(tip.x, tip.y + px(3)),
                          hovered || open ? color::kText : color::kTextDim);
  if (hovered && !open) Tooltip("Who is on the green screen and in the matte, and gone from the clean plate. Whoever rides in a chosen vehicle goes with it. Props are part of the scene and are not cut out", {});
  if (clicked) ImGui::OpenPopup("##who");
  // Over the box where there is no room under it, and never longer than there is.
  const float below = in_->height - box_max.y - px(8), over = box_min.y - px(8);
  const bool above = below < std::min(px(420), px(12 + 24 * static_cast<float>(there.size() + 1))) && over > below;
  ImGui::SetNextWindowPos(ImVec2(box_min.x, above ? box_min.y - px(4) : box_max.y + px(4)), ImGuiCond_Always, ImVec2(0, above ? 1.0f : 0.0f));
  ImGui::SetNextWindowSizeConstraints(ImVec2(box_max.x - box_min.x, 0), ImVec2(px(420), std::min(px(420), std::max(px(80), above ? over : below))));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  const bool shown = ImGui::BeginPopup("##who");
  ImGui::PopStyleVar(2);
  if (shown) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
    ImGui::PushFont(fonts_.body);
    if (ImGui::MenuItem("Everyone, and every vehicle", nullptr, who->empty())) who->clear();
    ImGui::PushItemFlag(ImGuiItemFlags_SelectableDontClosePopup, true);
    for (const Item* one : there) {
      ImGui::PushID(one->id);
      const bool mine = chosen(one->id);
      if (ImGui::MenuItem(one->name.c_str(), one->kind == ItemKind::Vehicle ? "vehicle" : nullptr, mine)) {
        if (mine) who->erase(std::remove(who->begin(), who->end(), one->id), who->end());
        else who->push_back(one->id);
      }
      const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
      boxes_[name + ":" + std::to_string(one->id)] = Rect{min.x, min.y, max.x - min.x, max.y - min.y};
      ImGui::PopID();
    }
    ImGui::PopItemFlag();
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::EndPopup();
  }
  ImGui::EndDisabled();
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

// Whether a still or a video of the open film has overlays.
bool DirectorUi::OverlaysToExport() const { return !doc_->shot().overlays.empty() && host_->OverlayProblem().empty(); }

// The cells of a Layers row, `all` in core/layers.h kLayers' order. That of the overlays, the last, is there while there are
// some, and says which of them have no layer; `tip` holds its words.
std::vector<Choice> DirectorUi::LayerCells(const Choice (&all)[std::size(kLayers)], bool overlays, std::string* tip) const {
  std::vector<Choice> cells(std::begin(all), std::end(all));
  if (!overlays) {
    cells.pop_back();
    return cells;
  }
  *tip = cells.back().tip;
  const std::vector<OverlayTrack> tracks = OverlayTracksOf(doc_->shot(), 0, doc_->shot().length - 1);
  if (const std::string none = OverlayTracksNote(tracks, true); !none.empty()) *tip += " " + none + ".";
  if (const std::string less = OverlayTracksNote(tracks, false); !less.empty()) *tip += " " + less;
  cells.back().tip = tip->c_str();
  return cells;
}

// The distance a depth has as white.
void DirectorUi::DepthEndField(LayerChoice* layers) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const int end = ChoiceField("Depth distance", kDepthEnds, static_cast<int>(std::size(kDepthEnds)), layers->far_metres);
  if (end >= 0) layers->far_metres = kDepthEnds[end].value;
  const ImVec2 below = ImGui::GetCursorScreenPos(), label(std::round(row_width_ * label_share_) - px(4), px(28));
  ImGui::SetCursorScreenPos(at);
  ImGui::InvisibleButton("##depth-distance", label);
  boxes_["depth-distance"] = Rect{at.x, at.y, label.x, label.y};
  if (ImGui::IsItemHovered()) {
    Tooltip("Black at the camera, white from this far on. Choose a little more than the farthest thing you want to work with.", {});
  }
  ImGui::SetCursorScreenPos(below);
  ImGui::Dummy(ImVec2(row_width_, 0));
}

// Those ticked are items of the film they were ticked in: the same numbers in another film are other people.
void DirectorUi::ForgetWhoOfAnotherFilm() {
  if (still_film_ == doc_->serial()) return;
  still_film_ = doc_->serial();
  if (settings_.still.layers.who.empty() && settings_.video.layers.who.empty()) return;
  Settings next = settings_;
  next.still.layers.who.clear();
  next.video.layers.who.clear();
  ChangeSettings(next);
}

void DirectorUi::OpenStillDialog() {
  const StillNow still = host_->StillState();
  if (!still.can) {
    Notify("A still cannot be taken here yet.", 2);
    return;
  }
  if (still_open_) {   // the menu or the action again closes it, as Export video's does
    still_open_ = false;
    return;
  }
  still_open_ = true;
  still_focus_ = true;
}

void DirectorUi::DrawStillDialog() {
  if (!still_open_) return;
  ForgetWhoOfAnotherFilm();
  const StillNow still = host_->StillState();
  StillSettings chosen = settings_.still;
  const Item* camera = Camera();
  const bool portrait = camera && camera->phone_portrait;
  const bool single = portrait && camera->phone_overlay;
  // The picture's own width, which the interface's is not in a window of another shape.
  const uint32_t picture_width = static_cast<uint32_t>(std::max(0.0f, std::round(in_->height * in_->picture_aspect)));
  const uint32_t picture_height = static_cast<uint32_t>(std::max(0.0f, in_->height));
  LayerChoice& layers = chosen.layers;
  const bool overlays = OverlaysToExport();   // theirs is not offered in a film that has none
  const bool no_depth = !still.no_depth.empty();   // those that need it stay chosen, for when there is one again
  const bool viewfinder = camera && camera->phone_overlay;     // a part of every frame, which the lens's frames would smear
  const bool through_glass = still.finer && chosen.lens > 0 && !viewfinder;   // it has no layers, and its frames are the smoothing too
  const bool depth_row = still.can_layer && !through_glass && layers.depth && !no_depth;
  const bool who_row = still.can_layer && !through_glass && (layers.clean || (layers.Cuts() && !no_depth));
  const int rows = (still.finer ? (through_glass ? 5 : 6) : 4) + (still.hides_interface ? 1 : 0) + (still.can_layer ? 1 : 0) + (depth_row ? 1 : 0) + (who_row ? 1 : 0);
  const float strip = px(46);
  const float width = px(440);
  const float height = strip + px(10) + px(34) * static_cast<float>(rows) + still_below_ + px(12) + px(40) + px(32) + px(18);
  // Beside the outliner, over the top of the picture, as the other small windows are.
  const ImVec2 anchor((layout_.left.w > 0 ? layout_.left.right() : 0.0f) + px(10) + width, layout_.picture.y + px(10));
  Rect content;
  const bool focus = still_focus_;
  still_focus_ = false;
  bool start = false;
  if (BeginPopOut("##still", "Export still", ImVec2(width, height), ImVec2(width, height), &still_open_, focus, &content,
                  &anchor)) {
    const float page_width = row_width_;
    const float page_share = label_share_;
    row_width_ = content.w;
    label_share_ = 0.26f;
    ImGui::SetCursorScreenPos(ImVec2(content.x, content.y));
    // Each row from the content's left edge (the window has no padding of its own).
    const auto row = [&] { ImGui::SetCursorScreenPos(ImVec2(content.x, ImGui::GetCursorScreenPos().y)); };

    StillPreset preset = StillPreset::Quick;
    const float lit = StillPresetOf(chosen, &preset) ? static_cast<float>(preset) : NAN;
    const int picked = ChoiceField("Preset", kStillPresets, 2, lit);
    if (picked >= 0) ApplyStillPreset(static_cast<StillPreset>(picked), &chosen);

    row();
    const int file = ChoiceField("File", kStillFiles, 2, chosen.format == StillFormat::Png16 ? 1.0f : 0.0f);
    if (file >= 0) chosen.format = file == 1 ? StillFormat::Png16 : StillFormat::Png;

    // Drawn larger needs the game's own settings: elsewhere (the stand-in) only 1x is offered. A host that joins
    // narrower views offers those instead, and the frames each is made of.
    row();
    if (still.finer) {
      const int parts = ChoiceField("Detail", kStillParts, single ? 1 : 3, single ? 1.0f : static_cast<float>(chosen.parts));
      if (parts >= 0) chosen.parts = static_cast<int>(kStillParts[parts].value);
      if (!through_glass) {
        row();
        const int samples = ChoiceField("Smoothing", kStillSamples, 4, static_cast<float>(chosen.samples));
        if (samples >= 0) chosen.samples = static_cast<int>(kStillSamples[samples].value);
      }
      row();
      const int lens = ChoiceField("Real lens", viewfinder ? kNoLens : kLensFrames, viewfinder ? 1 : 4, viewfinder ? 0.0f : static_cast<float>(chosen.lens));
      if (lens >= 0 && !viewfinder) chosen.lens = static_cast<int>(kLensFrames[lens].value);
    } else {
      const int detail_count = still.supersample ? 3 : 1;
      const int detail = ChoiceField("Detail", kStillDetail, detail_count, NearestSupersample(chosen.supersample));
      if (detail >= 0) chosen.supersample = kStillDetail[detail].value;
    }

    // The picture's size, or a smaller one of the usual heights.
    const float largest = in_->height * static_cast<float>(still.finer && !single ? std::max(1, chosen.parts) : 1);
    std::vector<Choice> sizes{{0, "Picture", still.finer && chosen.parts > 1 ? "As large as the views make it" : "The game's picture as it is"}};
    for (size_t i = 0; i < std::size(kStillHeights); ++i) {
      if (static_cast<float>(kStillHeights[i]) < largest - 0.5f) {
        sizes.push_back({static_cast<float>(kStillHeights[i]), kStillHeightNames[i],
                         "Made smaller, in linear light"});
      }
    }
    if (chosen.height > 0 && static_cast<float>(chosen.height) >= largest - 0.5f) chosen.height = 0;
    row();
    const int size = ChoiceField("Size", sizes.data(), static_cast<int>(sizes.size()), static_cast<float>(chosen.height));
    if (size >= 0) chosen.height = static_cast<int>(sizes[static_cast<size_t>(size)].value);

    if (still.hides_interface) {
      row();
      ToggleField("Hide the HUD", &chosen.hide_interface);
      if (ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y), ImVec2(field_box_.right(), field_box_.bottom()))) {
        Tooltip("Leaves out what the game draws over its picture: map, messages, ammo, crosshair, subtitles", {});
      }
    }
    // Files of their own beside the picture. One lit by this click gets its row with the next frame, as the window its size.
    if (still.can_layer) {
      row();
      uint32_t shown_lit = 0, off = 0;
      for (size_t i = 0; i < std::size(kLayers); ++i) {
        if (layers.Has(kLayers[i]) && !through_glass) shown_lit |= 1u << i;
        if (through_glass || (no_depth && kLayers[i] != Layer::Clean && kLayers[i] != Layer::Overlays)) off |= 1u << i;
      }
      std::string tip;
      const std::vector<Choice> choices = LayerCells(kStillLayers, overlays, &tip);
      const int layer = SeveralField("Layers", choices.data(), static_cast<int>(choices.size()), shown_lit, off,
                                     through_glass ? std::string("A still through the real lens has no layers: they are cut out along one frame's edges")
                                                   : "Depth, green screen and matte: " + still.no_depth);
      if (depth_row) {
        row();
        DepthEndField(&layers);
      }
      if (who_row) {
        row();
        WhoField("still", &layers.who);
      }
      if (layer >= 0) layers.Set(kLayers[layer], !layers.Has(kLayers[layer]));
    }
    row_width_ = page_width;
    label_share_ = page_share;
    still_below_ = std::max(0.0f, ImGui::GetCursorScreenPos().y - content.y - px(34) * static_cast<float>(rows));

    // What will be made; then Take still.
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float y = ImGui::GetCursorScreenPos().y + px(8);
    StillSettings shown = chosen;
    if (!still.supersample) shown.supersample = 1.0f;
    if (!still.finer) shown.samples = shown.parts = 1;
    if (single) shown.parts = 1;
    LeaveOut(still, viewfinder, overlays, &shown);
    const std::string line = StillSummary(PlanStill(shown, picture_width, picture_height, portrait, ImGui::GetIO().Framerate));
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(content.x, y), color::kTextDim, line.c_str(), nullptr,
                  content.w);
    const char* label = still.busy ? "Taking..." : "Take still";
    const float button = std::max(px(110), DialogButtonWidth(label));
    const ImVec2 at(content.right() - button, y + px(44));
    start = DialogButton(label, at, button, 1, !still.busy);
    boxes_["still:start"] = Rect{at.x, at.y, button, px(32)};
    if (CaptionButton("##show-stills", "Show the folder", ImVec2(at.x - px(12), at.y + px(6)), "Documents\\GTA6 Director\\Stills")) {
      const std::string folder = StillsFolder();
      std::string error;
      if (folder.empty() || !ShowFolder(folder, &error)) Notify("The stills folder cannot be shown: " + error, 2);
    }
  }
  EndPopOut();
  if (chosen != settings_.still) {
    Settings next = settings_;
    next.still = chosen;
    ChangeSettings(next);
  }
  if (start) StartStill();   // the window stays: a still is taken in a few seconds, and often again
}

// A still as the window says, into Documents\GTA6 Director\Stills: "<film> <time>.png".
void DirectorUi::StartStill() {
  if (phone_take_.active()) {   // a still pauses the film, which ends the take
    Notify("End the phone take first, then take the still.");
    return;
  }
  const StillNow still = host_->StillState();
  if (!still.can) {
    Notify("A still cannot be taken here yet.", 2);
    return;
  }
  if (still.busy) return;
  PutDownForAnExport();
  const std::string folder = StillsFolder();
  if (folder.empty()) {
    Notify("Windows did not say where Documents is: the still has nowhere to go.", 2);
    return;
  }
  const std::time_t seconds = std::time(nullptr);
  std::tm now = {};
  localtime_s(&now, &seconds);
  char stamp[32];
  std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H-%M-%S", &now);
  const std::string name = SafeFileName(FilmName());
  ForgetWhoOfAnotherFilm();
  StillSettings settings = settings_.still;
  const Item* camera = Camera();
  const bool portrait = camera && camera->phone_portrait;
  if (portrait && camera->phone_overlay) settings.parts = 1;
  if (!still.supersample) settings.supersample = 1.0f;
  const bool viewfinder = camera && camera->phone_overlay;
  if (!still.finer || viewfinder) settings.lens = 0;
  if (!still.can_layer || settings.lens > 0) settings.layers = {};
  if (!OverlaysToExport()) settings.layers.overlays = false;   // the window does not offer them then
  if (settings.layers.Hides()) {
    // Those of another scene are no one in this one.
    auto& who = settings.layers.who;
    const auto& items = doc_->shot().items;
    who.erase(std::remove_if(who.begin(), who.end(),
                             [&](int id) { return std::none_of(items.begin(), items.end(), [&](const Item& one) { return one.id == id; }); }),
              who.end());
  }
  host_->ExportStill(folder + "\\" + (name.empty() ? std::string("Still") : name) + " " + stamp + ".png", settings);
  if (!still.finer) settings.samples = settings.parts = 1;
  LeaveOut(still, viewfinder, OverlaysToExport(), &settings);
  const StillPlan plan = PlanStill(settings, static_cast<uint32_t>(std::max(0.0f, in_->width)),
                                   static_cast<uint32_t>(std::max(0.0f, in_->height)), portrait, ImGui::GetIO().Framerate);
  Notify(Sampled(settings) ? "Taking a still of " + std::to_string(plan.samples) + " frames" +
                                 (plan.parts > 1 ? " in " + std::to_string(plan.parts * plan.parts) + " views" : std::string()) +
                                 ": about " + StillTime(plan) + "."
         : settings.supersample > 1.0f ? "Taking a still, drawn larger: a few seconds..."
                                       : "Taking a still...");
}

}  // namespace gta6d::ui
