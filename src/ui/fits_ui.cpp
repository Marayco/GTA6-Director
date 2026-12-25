// Scenes that fit what stands around an actor. With one actor
// picked and the film standing, the host is asked what is around his feet (core/surroundings.h: the game's own
// lines); each thing gets an arrow on the ground from his ring to it and a chip at it with its name and how many
// scenes fit it. The chip opens the list; a scene chosen there moves and turns him against the thing as the scene
// wants it and puts the scene on his track at the playhead, all in one undo step.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

#include "core/anim_names.h"
#include "core/car_perch.h"
#include "core/cast.h"
#include "core/performance.h"
#include "core/surroundings.h"
#include "core/timecode.h"
#include "core/underneath.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr char kFitsPopup[] = "##fits-list";
// How long a scene is on the timeline when it is put there (as the animation browser's).
constexpr float kFitSceneSeconds = 6.0f;
// The whole list of scenes is asked again this often (the host reads it once; this only notices that it has).
constexpr double kScenesAskEvery = 5.0;
// A vehicle's spot belongs to the face a line met when it is within this of it along the ground: from the middle of a long
// car's side to its hood.
constexpr float kSpotAtFace = 3.0f;

const Item* ActorById(const Shot& shot, int item_id) {
  for (const Item& item : shot.items) {
    if (item.id == item_id && item.kind == ItemKind::Actor) return &item;
  }
  return nullptr;
}

// "Scenes/Lean/Wall Back (Female, Male)": "Wall Back (Female, Male)", and its group "Lean".
std::string SceneName(const std::string& path, std::string* group) {
  const size_t first = path.find('/');
  const size_t second = first == std::string::npos ? std::string::npos : path.find('/', first + 1);
  if (second == std::string::npos) return path;
  if (group) *group = path.substr(first + 1, second - first - 1);
  return path.substr(second + 1);
}

std::string Lowered(const char* text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

}  // namespace

const std::vector<std::string>& DirectorUi::ScenesFitting(const Surround& thing) {
  const double now = ImGui::GetTime();
  if (scene_paths_at_ < 0 || now - scene_paths_at_ > kScenesAskEvery || now < scene_paths_at_) {
    scene_paths_at_ = now;
    const AnimListing listing = host_->Animations("Scenes/", 100000);
    std::vector<std::string> paths;
    paths.reserve(listing.shown.size());
    for (const AnimInfo& clip : listing.shown) {
      if (IsScenePath(clip.name)) paths.push_back(clip.name);
    }
    if (paths != scene_paths_) {
      scene_paths_ = std::move(paths);
      scenes_fitting_.clear();
    }
  }
  const uint8_t kinds = KindsOf(thing);
  const bool rests = TopToRestOn(thing);
  const int key = kinds | (rests ? 0x100 : 0);
  const auto known = scenes_fitting_.find(key);
  if (known != scenes_fitting_.end()) return known->second;
  return scenes_fitting_.emplace(key, ScenesForKinds(kinds, scene_paths_, rests)).first->second;
}

std::vector<DirectorUi::LeanSpot> DirectorUi::LeanSpotsAt(const Surround& thing) const {
  std::vector<LeanSpot> spots;
  if (thing.kind != SurroundKind::Vehicle || !host_->CanPerch()) return spots;
  for (const Item& vehicle : doc_->shot().items) {
    if (vehicle.kind != ItemKind::Vehicle) continue;
    for (const PerchSpotNow& spot : host_->PerchSpots(vehicle.id)) {
      const PerchKind* kind = FindPerch(spot.key);
      if (!kind || kind->on_top) continue;   // sat or stood on, not leaned on
      const float away = std::hypot(spot.position[0] - thing.point[0], spot.position[2] - thing.point[2]);
      if (away <= kSpotAtFace) spots.push_back({vehicle.id, spot.key, away});
    }
  }
  std::stable_sort(spots.begin(), spots.end(), [](const LeanSpot& a, const LeanSpot& b) { return a.distance < b.distance; });
  // Of two cars side by side, the one that stands there.
  if (!spots.empty()) {
    const int nearest = spots.front().vehicle;
    spots.erase(std::remove_if(spots.begin(), spots.end(), [&](const LeanSpot& one) { return one.vehicle != nearest; }), spots.end());
  }
  return spots;
}

void DirectorUi::DrawFitsInPicture(ImDrawList* list, const CameraView& view, float aspect, const Item& actor,
                                   const float feet[3]) {
  std::vector<Surround> found;
  if (!host_->SurroundingsAt(actor.id, feet, &found) || found.empty()) return;
  const auto at = [&](const float world[3], ImVec2* out) {
    float u = 0, v = 0;
    if (!PictureOf(view, aspect, world, &u, &v)) return false;
    *out = ImVec2(monitor_.x + u * monitor_.w, monitor_.y + v * monitor_.h);
    return true;
  };
  const bool open = ImGui::IsPopupOpen(kFitsPopup);
  for (size_t i = 0; i < found.size(); ++i) {
    const Surround& thing = found[i];
    const std::vector<std::string>& fitting = ScenesFitting(thing);
    if (fitting.empty()) continue;
    const float dx = -std::sin(thing.bearing * kPi / 180.0f), dz = -std::cos(thing.bearing * kPi / 180.0f);
    // A flat arrow lying on the ground, from the ring's edge (or nearer, for a thing inside it) to the thing's face,
    // and a thin line from its tip up to the chip over the face: what the chip's scenes are played against.
    const float from_r = std::min(0.5f, thing.distance * 0.3f);
    const float to_r = std::max(from_r + 0.15f, thing.distance - 0.04f);
    const float head = std::min(0.3f, (to_r - from_r) * 0.6f);
    const float y = feet[1] + 0.03f;
    const float ax = -dz, az = dx;   // across the arrow, along the ground
    const auto ground = [&](float along, float across, ImVec2* out) {
      const float p[3] = {feet[0] + dx * along + ax * across, y, feet[2] + dz * along + az * across};
      return at(p, out);
    };
    constexpr float kShaft = 0.045f, kHead = 0.17f;   // half widths, metres
    ImVec2 shape[7];   // tail left, neck left, head left, tip, head right, neck right, tail right
    const bool arrow = ground(from_r, kShaft, &shape[0]) && ground(to_r - head, kShaft, &shape[1]) &&
                       ground(to_r - head, kHead, &shape[2]) && ground(to_r, 0, &shape[3]) &&
                       ground(to_r - head, -kHead, &shape[4]) && ground(to_r - head, -kShaft, &shape[5]) &&
                       ground(from_r, -kShaft, &shape[6]);
    // The chip: over the thing's face, at its top (a wall's, at a hand's height).
    const float lift = std::clamp(thing.top, 0.25f, 1.1f);
    const float label[3] = {thing.point[0], feet[1] + lift, thing.point[2]};
    ImVec2 chip_at;
    if (!at(label, &chip_at)) continue;
    const std::string count = std::to_string(fitting.size());
    const char* name = SurroundName(thing.kind);
    const float name_w = TextWidth(fonts_.caption, name);
    const float count_w = TextWidth(fonts_.caption, count);
    const float width = px(9) + name_w + px(7) + count_w + px(9);
    const float height = fonts_.caption->FontSize + px(9);
    const ImVec2 chip_min(std::round(chip_at.x - width * 0.5f), std::round(chip_at.y - height * 0.5f));
    const ImVec2 chip_max(chip_min.x + width, chip_min.y + height);
    // A chip not wholly in the picture is not there: the drawing is cut at its edge, and a button there would take
    // the pointer from the ruler or the bar under it.
    const bool inside = chip_min.x >= monitor_.x && chip_min.y >= monitor_.y && chip_max.x <= monitor_.x + monitor_.w &&
                        chip_max.y <= monitor_.y + monitor_.h;
    // The chip's button, before the picture's own input so that it wins the pointer.
    bool clicked = false, hovered = false;
    if (inside) {
      ImGui::SetCursorScreenPos(chip_min);
      ImGui::PushID(static_cast<int>(i));
      clicked = ImGui::InvisibleButton("##fit-chip", ImVec2(width, height));
      hovered = ImGui::IsItemHovered();
      ImGui::PopID();
      NoteBox("fit-chip:" + std::to_string(i));
    }
    const bool lit = hovered || (open && fits_item_ == actor.id && fits_thing_.kind == thing.kind &&
                                 std::fabs(fits_thing_.bearing - thing.bearing) < 0.5f);
    if (arrow) {
      const ImU32 fill = lit ? WithAlpha(color::Accent(), 215) : IM_COL32(255, 255, 255, 185);
      list->AddPolyline(shape, 7, IM_COL32(0, 0, 0, 120), ImDrawFlags_Closed, px(3.0f));
      list->AddQuadFilled(shape[0], shape[1], shape[5], shape[6], fill);
      list->AddTriangleFilled(shape[2], shape[3], shape[4], fill);
      // From the tip up to the chip.
      if (inside) {
        const ImVec2 up(std::round(chip_at.x), chip_max.y);
        list->AddLine(shape[3], up, IM_COL32(0, 0, 0, 100), px(2.5f));
        list->AddLine(shape[3], up, lit ? color::Accent() : IM_COL32(255, 255, 255, 130), px(1.0f));
      }
    }
    if (!inside) continue;
    Glass(list, chip_min, chip_max, px(4), lit ? 235 : 200);
    const float text_y = chip_min.y + std::round((height - fonts_.caption->FontSize) * 0.5f);
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(chip_min.x + px(9), text_y), lit ? color::Accent() : color::kText,
                  name);
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(chip_min.x + px(9) + name_w + px(7), text_y), color::kTextDim,
                  count.c_str());
    if (hovered && !open) {
      Tooltip(count + (fitting.size() == 1 ? " scene fits " : " scenes fit ") + "this " + Lowered(name) + ": click to choose one", {});
    }
    if (clicked) {
      fits_item_ = actor.id;
      fits_thing_ = thing;
      for (int k = 0; k < 3; ++k) fits_feet_[k] = feet[k];
      fits_at_ = ImVec2(chip_min.x, chip_max.y + px(4));
      ImGui::OpenPopup(kFitsPopup);
    }
  }
}

void DirectorUi::DrawFitsList() {
  if (!ImGui::IsPopupOpen(kFitsPopup)) return;
  ImGui::SetNextWindowPos(fits_at_, ImGuiCond_Always);
  ImGui::SetNextWindowSizeConstraints(ImVec2(px(260), 0), ImVec2(px(600), px(440)));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  if (ImGui::BeginPopup(kFitsPopup)) {
    const Item* actor = ActorById(doc_->shot(), fits_item_);
    if (!actor) {
      ImGui::CloseCurrentPopup();
    } else {
      ImGui::PushFont(fonts_.caption);
      ImGui::PushStyleColor(ImGuiCol_Text, color::kTextDim);
      ImGui::TextUnformatted((std::string(SurroundHeading(fits_thing_.kind)) + ": " + actor->name +
                              (OnItsMark(*actor) ? " is moved there" : " plays it where " + actor->name + " stands"))
                                 .c_str());
      ImGui::PopStyleColor();
      ImGui::PopFont();
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
      ImGui::PushFont(fonts_.body);
      const std::vector<std::string> fitting = ScenesFitting(fits_thing_);   // a copy: a choice edits the film
      int row = 0;
      // A car's own spots first: the lean stays under whatever is on the track, for the whole film.
      for (const LeanSpot& spot : LeanSpotsAt(fits_thing_)) {
        ImGui::PushID(spot.key.c_str());
        const bool chosen = MenuRow(FindPerch(spot.key)->name, "Under the track");
        NoteBox("fit-spot:" + spot.key);
        if (ImGui::IsItemHovered()) Tooltip("For the whole film. Gestures on the track play on the upper body over it.", {});
        ImGui::PopID();
        if (chosen) {
          PutOnSpot(fits_item_, spot.vehicle, spot.key);
          ImGui::CloseCurrentPopup();
          break;
        }
      }
      for (const std::string& path : fitting) {
        std::string group;
        const std::string name = SceneName(path, &group);
        ImGui::PushID(row);
        const bool chosen = MenuRow(name.c_str(), group.c_str());
        NoteBox("fit-scene:" + std::to_string(row));
        if (ImGui::IsItemHovered()) {
          const SceneUse use = SceneUseOf(path);
          Tooltip(std::string("Played ") + SideWords(use.side) + ", " + std::to_string(static_cast<int>(std::lround(use.standoff * 100))) +
                      " cm from it, from the playhead",
                  {});
        }
        ImGui::PopID();
        if (chosen) {
          FitScene(fits_item_, fits_thing_, fits_feet_, path);
          ImGui::CloseCurrentPopup();
          break;
        }
        ++row;
      }
      ImGui::PopFont();
      ImGui::PopStyleVar();
    }
    ImGui::EndPopup();
  }
  ImGui::PopStyleVar(2);
}

void DirectorUi::FitScene(int item_id, const Surround& thing, const float feet[3], const std::string& path) {
  const Item* actor = ActorById(doc_->shot(), item_id);
  if (!actor) return;
  const SceneUse use = SceneUseOf(path);
  // Leaning on one of the film's cars with gestures on the track: a scene has the whole body, so the two would take turns. The
  // car's own spot leans them under the gestures instead.
  if (std::any_of(actor->clips.begin(), actor->clips.end(), [](const Clip& clip) { return PlaysOver(clip.label); })) {
    const std::vector<LeanSpot> spots = LeanSpotsAt(thing);
    const LeanSpot* best = nullptr;
    for (const LeanSpot& spot : spots) {
      const bool faces_it = spot.key.compare(0, 9, "roof-lean") == 0;
      if (faces_it != (use.side == SceneSide::Front) || PercherOn(doc_->shot(), spot.vehicle, spot.key, item_id) != 0) continue;
      best = &spot;
      break;
    }
    if (best) {
      if (!PutOnSpot(item_id, best->vehicle, best->key)) Notify(actor->name + " leans there already.");
      return;
    }
  }
  // An actor who walks, or whom a performance has taken off his mark, stands where that put him: he is not moved, only given
  // the scene there.
  const bool moves = OnItsMark(*actor);
  float place[3] = {};
  float heading = 0;
  PlaceAgainst(thing, use.side, use.standoff, feet, place, &heading);
  const int fps = std::max(1, doc_->film().fps);
  std::vector<Clip> clips = actor->clips;
  // A scene of his under the playhead is swapped for this one, where it is and as long (a scene tried after another
  // against the same wall); otherwise this one is put there.
  int index = ClipAt(clips, static_cast<double>(doc_->playhead()));
  std::vector<PoseTrack> pose = actor->pose;
  if (index >= 0 && IsScenePath(clips[static_cast<size_t>(index)].label)) {
    clips[static_cast<size_t>(index)].label = path;
    if (moves) host_->PoseBeforeFit(item_id, &pose);   // legs bent for the scene that goes are not for this one
  } else {
    Clip clip;
    clip.start = doc_->playhead();
    clip.length = std::max(1, static_cast<int>(std::lround(kFitSceneSeconds * static_cast<float>(fps))));
    clip.label = path;
    clip.to_end = true;   // until his next clip or the film's end, growing with the film
    index = PlaceClip(&clips, clip, doc_->shot().length);
  }
  if (index < 0) {
    Notify(NoRoomFor(*actor, path, doc_->playhead()), 2);
    return;
  }
  const std::string name = actor->name;
  const int placed = clips[static_cast<size_t>(index)].start;
  if (Item* edit = doc_->EditItem(item_id, "Fit scene")) {
    edit->clips = std::move(clips);
    edit->pose = std::move(pose);
    if (moves) {
      for (int k = 0; k < 3; ++k) edit->position[k] = place[k];
      edit->marked = true;
      edit->heading = heading;
      edit->faced = true;
    }
  }
  host_->MarksChanged();
  // Sitting or leaning it is brought onto the thing itself, once the scene has its pose; arms that rest on a top stay there.
  const std::string words = Lowered(path.c_str());
  const auto has = [&](const char* word) { return words.find(std::string("/") + word) != std::string::npos || words.find(std::string(" ") + word) != std::string::npos; };
  const bool sits = has("sit");
  if (moves && !use.rests && (sits || has("lean"))) host_->FitActor(item_id, {}, doc_->last_step());
  NoteRecentClip(path);
  clip_item_ = item_id;
  clip_index_ = index;
  clip_last_ = -1;
  clip_focus_ = true;
  walk_focus_ = false;
  drive_focus_ = false;
  panels_.timeline = true;
  std::string group;
  const std::string scene = SceneName(path, &group);
  Notify(name + (!moves ? std::string(" plays ") : sits ? " sits on it and plays " : std::string(" stands ") + SideWords(use.side) + " and plays ") + scene + " from " +
             FormatTimecode(placed, fps) + ".",
         1);
}

void DirectorUi::FitShownActor() {
  const Item* actor = ActorById(doc_->shot(), ShownActor());
  if (!actor) {
    Notify("There is no actor to fit.");
    return;
  }
  std::string why;
  if (!host_->CanFitActor(actor->id, &why)) {
    Notify(why.empty() ? actor->name + " is not in the game." : actor->name + " " + why + ".", 2);
    return;
  }
  limbs_away_.erase(actor->id);
  host_->FitActor(actor->id, {}, 0);
}

void DirectorUi::DrawLimbNotice(ImDrawList* list, const Item& actor, ImVec2 name_min, ImVec2 name_max) {
  if (limbs_film_ != doc_->serial()) {
    limbs_film_ = doc_->serial();
    limbs_away_.clear();
  }
  if (limbs_away_.count(actor.id)) return;
  const float middle = (name_min.x + name_max.x) * 0.5f;
  if (middle < monitor_.x || middle > monitor_.x + monitor_.w || name_min.y > monitor_.y + monitor_.h) return;   // out of the picture
  const LimbNotice notice = host_->LimbsIn(actor.id);
  if (notice.text.empty()) return;
  const float size = fonts_.caption->FontSize, height = size + px(9), pad = px(9);
  const float button_w = notice.button.empty() ? 0.0f : TextWidth(fonts_.caption, notice.button) + pad * 2;
  std::string text = notice.text;
  const float room = monitor_.w - px(16) - pad * 2 - button_w - height;
  for (size_t keep = text.size(); keep > 8 && TextWidth(fonts_.caption, text) > room;) {
    --keep;
    if ((static_cast<unsigned char>(notice.text[keep]) & 0xC0) != 0x80) text = notice.text.substr(0, keep) + "...";
  }
  const float text_w = TextWidth(fonts_.caption, text);
  if (text_w > room) return;
  const float width = pad * 2 + text_w + button_w + height;
  // Over the name, or under it where the picture ends, and always wholly in the picture.
  const float over = name_min.y - px(6) - height, least = monitor_.y + px(8);
  const ImVec2 min(std::round(std::clamp(middle - width * 0.5f, monitor_.x + px(8), monitor_.x + monitor_.w - px(8) - width)),
                   std::round(std::clamp(over >= least ? over : name_max.y + px(6), least, std::max(least, monitor_.y + monitor_.h - px(8) - height))));
  const ImVec2 max(min.x + width, min.y + height);
  Glass(list, min, max, px(4), 200);
  const float text_y = min.y + std::round((height - size) * 0.5f);
  list->AddText(fonts_.caption, size, ImVec2(min.x + pad, text_y), color::kText, text.c_str());
  ImGui::PushID("limb-notice");
  if (!notice.button.empty()) {
    const ImVec2 at(min.x + pad * 2 + text_w, min.y);
    ImGui::SetCursorScreenPos(at);
    const bool clicked = ImGui::InvisibleButton("##fit", ImVec2(button_w, height));
    const bool hovered = ImGui::IsItemHovered();
    NoteBox("limb-fit");
    list->AddLine(ImVec2(at.x, min.y + px(4)), ImVec2(at.x, max.y - px(4)), IM_COL32(255, 255, 255, 40), Pixel());
    if (hovered) list->AddRectFilled(ImVec2(at.x + px(2), min.y + px(2)), ImVec2(at.x + button_w - px(2), max.y - px(2)), IM_COL32(255, 255, 255, 26), px(3));
    list->AddText(fonts_.caption, size, ImVec2(at.x + pad, text_y), color::Accent(), notice.button.c_str());
    if (hovered) {
      Tooltip(notice.limb.empty() ? "Brings " + actor.name + " onto it and bends the legs clear. One undo takes it back."
                                  : "Brings that limb alone to the nearest free side. One undo takes it back.",
              {});
    }
    if (clicked) host_->FitActor(actor.id, notice.limb, 0);
  }
  if (IconButton("away", Icon::Close, ImVec2(max.x - height, min.y), height, "Say no more about " + actor.name, {})) limbs_away_.insert(actor.id);
  NoteBox("limb-away");
  // The rest of the chip lets no click through to what is under it.
  ImGui::SetCursorScreenPos(min);
  ImGui::InvisibleButton("##chip", ImVec2(width, height));
  NoteBox("limb-notice");
  ImGui::PopID();
}

}  // namespace gta6d::ui
