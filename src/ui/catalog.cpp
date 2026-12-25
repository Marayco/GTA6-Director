// The catalog, "Select your actor": what + opens. A small
// window beside the outliner holds the kinds of soldier the level can make as cards, each with his
// portrait once he has been seen and, in its corner, how many of his kind the film has; under them the name of the
// one chosen, Select and Back. The cards'
// pictures come with the editor (core/portrait_pack.h). The eye beside the name stands the one chosen in front of
// the camera, in the game's
// own picture, for as long as the catalog is open: off unless the person switches it on.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include "core/cast.h"
#include "core/portrait.h"
#include "core/settings_io.h"
#include "core/stars.h"
#include "imgui_internal.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

// A head and shoulders, for a soldier not seen yet.
void Silhouette(ImDrawList* list, ImVec2 min, ImVec2 max, ImU32 colour) {
  const float w = max.x - min.x, h = max.y - min.y;
  const float middle = min.x + w * 0.5f;
  const float head = w * 0.17f;
  const ImVec2 centre(middle, min.y + h * 0.40f);
  list->PushClipRect(min, max, true);
  list->AddCircleFilled(centre, head, colour, 32);
  const float shoulders = w * 0.36f;
  const float top = centre.y + head * 1.3f;
  list->PathClear();
  list->PathArcTo(ImVec2(middle, top + shoulders), shoulders, IM_PI, IM_PI * 2.0f, 24);
  list->PathLineTo(ImVec2(middle + shoulders, max.y));
  list->PathLineTo(ImVec2(middle - shoulders, max.y));
  list->PathFillConvex(colour);
  list->PopClipRect();
}

ImVec2 Min(const Rect& r) { return ImVec2(r.x, r.y); }
ImVec2 Max(const Rect& r) { return ImVec2(r.right(), r.bottom()); }

// As many kinds as the cards show; more than that are a list (DrawCatalogList).
constexpr int kMostCards = 48;

// A row with a star over it at its right end: the row takes no press while the pointer was on the star in the
// frame before, so the star has it (as the animation browser's rows: regression, 2026-12-09).
constexpr ImGuiButtonFlags kRowUnderAStar =
    static_cast<int>(ImGuiButtonFlags_MouseButtonLeft) | static_cast<int>(ImGuiButtonFlags_AllowItemOverlap);

std::string Lowered(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

// Every word typed is somewhere in the name, the model's own name or the group.
bool MatchesSearch(const SoldierKind& kind, const std::vector<std::string>& words) {
  if (words.empty()) return true;
  const std::string hay = Lowered(kind.name) + " " + Lowered(kind.kit) + " " + Lowered(kind.group);
  for (const std::string& word : words) {
    if (hay.find(word) == std::string::npos) return false;
  }
  return true;
}

// What a kind's star is kept as (Settings::cast_stars): its model's kit, but the C Actor's is a name of its own, for
// its kit is a plain person's model that is listed too, with a star of its own (no model is named so).
std::string CastStarKey(const SoldierKind& kind) { return kind.id == kCustomActorKind ? std::string("C Actor") : kind.kit; }

}  // namespace

void DirectorUi::OpenCatalog() {
  kinds_ = host_->SoldierKinds();
  kinds_read_at_ = ImGui::GetTime();
  if (!kinds_.empty() || !host_->StageState().scanning) catalog_wanted_until_ = -1;
  if (kinds_.empty()) {
    if (host_->StageState().scanning) {
      // The catalog opens by itself once they are read (DrawCatalog).
      if (catalog_wanted_until_ < ImGui::GetTime()) {
        Notify("Reading the game's people...");
        catalog_wanted_until_ = ImGui::GetTime() + 20.0;
      }
      return;
    }
    BeginPlacing(0, "Person", {});   // a level whose soldiers name no kit: the ordinary soldier
    return;
  }
  // The one chosen stands in the picture only when the person asked for that (the catalog's eye).
  if (settings_.catalog_preview && host_->BoothState().can) {
    std::string error;
    if (!host_->OpenBooth(&error)) {
      Notify(error + ".", 2);
      return;
    }
  }
  StopPlayback();
  if (following_) EndFollowing(true);
  if (vehicle_following_) EndVehicleFollowing(true);   // vehicles_ui.cpp: it would turn as the pointer goes over the cards
  if (dragging_) doc_->EndGesture();
  dragging_ = false;
  palette_open_ = false;
  menu_open_ = -1;
  CloseVehiclePicker();       // one picker beside the outliner at a time
  EndPlacingVehicle(true);
  ClosePropPicker();
  EndPlacingProp(true);
  EndPropFollowing(true);
  catalog_open_ = true;
  catalog_filter_[0] = 0;   // the list opens whole: the last search is not this one's (seen live, 2026-12-15)
  catalog_age_ = 0;
  catalog_asked_at_ = -1;
  catalog_told_ = 0;
  catalog_in_view_ = -1;
  catalog_index_ = std::max(0, std::min(catalog_index_, static_cast<int>(kinds_.size()) - 1));
}

void DirectorUi::CloseCatalog() {
  if (!catalog_open_) return;
  catalog_open_ = false;
  catalog_groups_open_ = false;
  catalog_rect_ = catalog_cards_ = catalog_chosen_ = catalog_filter_rect_ = Rect{};
  host_->CloseBooth();
}

void DirectorUi::ChooseInCatalog(int index) {
  const int count = static_cast<int>(kinds_.size());
  if (count == 0) return;
  catalog_index_ = ((index % count) + count) % count;
}

// The one chosen goes on to be placed: he is made, and the pointer carries him over the picture.
void DirectorUi::SelectFromCatalog() {
  if (kinds_.empty()) return;
  const SoldierKind kind = kinds_[static_cast<size_t>(std::max(0, std::min(catalog_index_, static_cast<int>(kinds_.size()) - 1)))];
  if (!kind.ready) {
    // The host lists the C Actor as not ready when it cannot dress people (Host::CanDress).
    Notify(kind.id == kCustomActorKind ? std::string("A C Actor cannot be made here: people cannot be dressed piece by piece now.")
                                       : kind.name + " cannot be made right now: the place of the level that makes this kind is busy.",
           2);
    return;
  }
  CloseCatalog();
  BeginPlacing(kind.id, kind.name, kind.kit);
}

// The one chosen stands in the game's own picture, in front of the camera: a lit ring on the
// ground under him, and his outline while he is on his way.
void DirectorUi::DrawBoothInPicture() {
  if (monitor_.w <= 0 || monitor_.h <= 0 || kinds_.empty()) return;
  const BoothNow booth = host_->BoothState();
  CameraView view;
  if (!booth.can || !booth.open || !host_->View(&view)) return;
  const SoldierKind& chosen = kinds_[static_cast<size_t>(std::max(0, std::min(catalog_index_, static_cast<int>(kinds_.size()) - 1)))];
  const float aspect = monitor_.w / monitor_.h;
  const bool standing = booth.standing && booth.kind == chosen.id;
  ImDrawList* list = ImGui::GetWindowDrawList();
  list->PushClipRect(Min(monitor_), Max(monitor_), true);
  const auto on_monitor = [&](float u, float v) { return ImVec2(monitor_.x + u * monitor_.w, monitor_.y + v * monitor_.h); };
  constexpr int kSegments = 48;
  float ring[kSegments * 2];
  ImVec2 points[kSegments];
  if (RingInPicture(view, aspect, booth.feet, 0.62f, kSegments, ring)) {
    for (int i = 0; i < kSegments; ++i) points[i] = on_monitor(ring[i * 2], ring[i * 2 + 1]);
    list->AddConvexPolyFilled(points, kSegments, WithAlpha(color::Accent(), standing ? 34u : 18u));
    list->AddPolyline(points, kSegments, WithAlpha(color::Accent(), standing ? 230u : 120u), ImDrawFlags_Closed, px(2));
  }
  if (RingInPicture(view, aspect, booth.feet, 0.86f, kSegments, ring)) {
    for (int i = 0; i < kSegments; ++i) points[i] = on_monitor(ring[i * 2], ring[i * 2 + 1]);
    list->AddPolyline(points, kSegments, WithAlpha(color::Accent(), standing ? 80u : 40u), ImDrawFlags_Closed, Pixel());
  }
  if (!standing) {
    Figure figure;
    if (FigureInPicture(view, aspect, booth.feet, &figure) && figure.body.size() >= 6) {
      std::vector<ImVec2> body;
      for (size_t i = 0; i + 1 < figure.body.size(); i += 2) body.push_back(on_monitor(figure.body[i], figure.body[i + 1]));
      const ImU32 line = WithAlpha(color::Accent(), 150);
      list->AddPolyline(body.data(), static_cast<int>(body.size()), line, ImDrawFlags_Closed, px(2));
      list->AddCircle(on_monitor(figure.head[0], figure.head[1]), std::max(px(2), figure.head_radius * monitor_.h), line, 24, px(2));
    }
  }
  list->PopClipRect();
}

// A small window beside the outliner: the cards, what is known of the one chosen, Select and Back.
// The picture stays the game's, with the one chosen standing in it.
void DirectorUi::DrawCatalog() {
  // Asked for while the level's soldiers were still being read: it opens when they are.
  if (!catalog_open_ && catalog_wanted_until_ >= ImGui::GetTime() && ImGui::GetTime() - kinds_read_at_ > 0.5 && !placing_) {
    OpenCatalog();
  }
  if (!catalog_open_) return;
  // A film that plays has the camera: the catalog gives way.
  if (doc_->playing()) {
    CloseCatalog();
    return;
  }
  const double now = ImGui::GetTime();
  if (now - kinds_read_at_ > 0.5) {
    const uint64_t chosen = catalog_index_ < static_cast<int>(kinds_.size()) ? kinds_[static_cast<size_t>(catalog_index_)].id : 0;
    kinds_ = host_->SoldierKinds();
    kinds_read_at_ = now;
    for (size_t i = 0; i < kinds_.size(); ++i) {
      if (kinds_[i].id == chosen) catalog_index_ = static_cast<int>(i);
    }
  }
  if (kinds_.empty()) {
    CloseCatalog();
    return;
  }
  const int count = static_cast<int>(kinds_.size());
  catalog_index_ = std::max(0, std::min(catalog_index_, count - 1));
  const bool first = catalog_age_ == 0;
  catalog_age_ += std::max(in_->dt, 1e-4f);

  // More kinds than cards can show (a game with thousands of people to choose from, and no
  // pictures of them): a list to search instead.
  if (count > kMostCards) {
    DrawCatalogList(first);
    return;
  }

  // Its keys, while nothing is being typed: the arrows choose, Enter selects, Esc goes back.
  constexpr int kAcross = 4;
  if (!ImGui::GetIO().WantTextInput) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
      CloseCatalog();
      return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) {
      SelectFromCatalog();
      if (!catalog_open_) return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, true)) ChooseInCatalog(catalog_index_ + 1);
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true)) ChooseInCatalog(catalog_index_ - 1);
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true) && catalog_index_ + kAcross < count) catalog_index_ += kAcross;
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true) && catalog_index_ - kAcross >= 0) catalog_index_ -= kAcross;
  }

  // The booth shows the one chosen: asked for when another stands there, not while one is on his way.
  const SoldierKind& chosen = kinds_[static_cast<size_t>(catalog_index_)];
  const BoothNow booth = host_->BoothState();
  if (booth.can && booth.open && !booth.busy && booth.kind != chosen.id && now - catalog_asked_at_ > 0.25) {
    host_->ShowInBooth(chosen.id);
    catalog_asked_at_ = now;
  }

  // How big it is: as wide as four cards, as tall as its rows of them and what stands under them.
  // A size below the editor's own: its cards and the room between them at 0.85 of what the
  // editor's scale makes of them, the name under them in the body face.
  const auto small = [this](float units) { return px(units * 0.85f); };
  const float strip = px(46);
  const float width = small(336);
  const float inner = width - px(28);
  const float gap = small(8);
  const float card_w = std::floor((inner - gap * static_cast<float>(kAcross - 1)) / static_cast<float>(kAcross));
  const float card_h = std::round(card_w * 1.25f);
  const int rows = (count + kAcross - 1) / kAcross;
  const float cards_w = static_cast<float>(kAcross) * (card_w + gap) - gap;
  const float grid_h = static_cast<float>(rows) * (card_h + gap) - gap;
  // It shows no more rows of cards than the window has room for between the top of the picture
  // and the status line, and never fewer than two: the others are scrolled to (the wheel, the
  // bar beside the cards, the arrow keys).
  const float around = strip + px(10) + small(12) + fonts_.body->FontSize + small(12) + px(32) + px(14);
  const float top = layout_.picture.y + px(10);
  const float foot = (layout_.status.h > 0 ? layout_.status.y : in_->height) - px(8);
  const int room = static_cast<int>(std::floor((foot - top - around + gap) / (card_h + gap)));
  const int in_view = std::min(rows, std::max(2, room));
  const bool scrolls = in_view < rows;
  const float cards_h = static_cast<float>(in_view) * (card_h + gap) - gap;
  const float height = around + cards_h;
  const ImVec2 anchor((layout_.left.w > 0 ? layout_.left.right() : 0.0f) + px(10) + width, top);

  bool open = true;
  bool select = false;
  Rect content;
  if (BeginPopOut("##catalog", "Select your actor", ImVec2(width, height), ImVec2(width, height), &open, first, &content,
                  &anchor, nullptr)) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    catalog_rect_ = Rect{ImGui::GetWindowPos().x, ImGui::GetWindowPos().y, ImGui::GetWindowSize().x, ImGui::GetWindowSize().y};
    catalog_cards_ = Rect{content.x, content.y, cards_w, cards_h};
    // --- the cards, in a room of their own that scrolls when there are more rows than it shows ---
    // The room reaches `gap` past the cards on every side, for the glow around the one chosen,
    // and when it scrolls as far right as its bar goes, in the window's margin.
    ImGui::SetCursorScreenPos(ImVec2(content.x - gap, content.y - gap));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, px(6));
    ImGui::BeginChild("##cards", ImVec2(scrolls ? gap + inner + px(11) : cards_w + gap * 2, cards_h + gap * 2), false,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | (scrolls ? 0 : ImGuiWindowFlags_NoScrollbar));
    SmoothScrolling();
    ImGui::PopStyleVar();
    ImDrawList* cards = ImGui::GetWindowDrawList();
    const ImVec2 first_card(ImGui::GetCursorScreenPos().x + gap, ImGui::GetCursorScreenPos().y + gap);   // moves as it scrolls
    for (int i = 0; i < count; ++i) {
      const SoldierKind& kind = kinds_[static_cast<size_t>(i)];
      const ImVec2 min(first_card.x + static_cast<float>(i % kAcross) * (card_w + gap),
                       first_card.y + static_cast<float>(i / kAcross) * (card_h + gap));
      const ImVec2 max(min.x + card_w, min.y + card_h);
      ImGui::PushID(i);
      ImGui::SetCursorScreenPos(min);
      if (ImGui::InvisibleButton("##card", ImVec2(card_w, card_h))) catalog_index_ = i;
      const bool hovered = ImGui::IsItemHovered();
      const bool twice = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
      const ImGuiID card = ImGui::GetItemID();
      if (hovered) {
        Tooltip(kind.name + (kind.ready ? "" : " (the place of the level that makes this kind is busy)") +
                    (kind.in_film == 1 ? ": 1 in the film" : kind.in_film > 1 ? ": " + std::to_string(kind.in_film) + " in the film" : ""),
                "");
      }
      ImGui::PopID();
      const bool is_chosen = i == catalog_index_;
      if (is_chosen) catalog_chosen_ = Rect{min.x, min.y, card_w, card_h};
      const float lit = Eased(card, is_chosen ? 1.0f : hovered ? 0.5f : 0.0f, 0.1f);
      Recessed(cards, min, max, px(6), Hex(0x141414));
      const ImVec2 face_min(min.x + Pixel(), min.y + Pixel());
      const ImVec2 face_max(max.x - Pixel(), max.y - Pixel());
      float uv0[2], uv1[2];
      if (in_->portraits && PortraitCell(kind.portrait, uv0, uv1)) {
        cards->AddImageRounded(in_->portraits, face_min, face_max, ImVec2(uv0[0], uv0[1]), ImVec2(uv1[0], uv1[1]),
                               Blend(Hex(0xB4B4B4), IM_COL32_WHITE, lit), px(5));
      } else {
        Silhouette(cards, face_min, face_max, Blend(Hex(0x262626), Hex(0x343434), lit));
      }
      if (!kind.ready) cards->AddRectFilled(face_min, face_max, Hex(0x0C0C0C, 150), px(5));
      if (is_chosen) {
        cards->AddRect(min, max, color::Accent(), px(6), 0, std::max(1.0f, px(2)));
      } else if (lit > 0.01f) {
        cards->AddRect(min, max, WithAlpha(IM_COL32_WHITE, static_cast<unsigned>(70.0f * lit)), px(6), 0, Pixel());
      }
      // How many of his kind the film has: a number in the corner of his icon.
      if (kind.in_film > 0) {
        const std::string number = std::to_string(kind.in_film);
        const float radius = small(9);
        const ImVec2 centre(max.x - radius - px(3), min.y + radius + px(3));
        const float half = std::max(0.0f, (TextWidth(fonts_.caption, number) - radius) * 0.5f);
        cards->AddRectFilled(ImVec2(centre.x - radius - half * 2.0f, centre.y - radius), ImVec2(centre.x + radius, centre.y + radius),
                             color::Accent(), radius);
        cards->AddText(fonts_.caption, fonts_.caption->FontSize,
                       ImVec2(std::round(centre.x - half - TextWidth(fonts_.caption, number) * 0.5f),
                              std::round(centre.y - fonts_.caption->FontSize * 0.5f)),
                       Hex(0x141414), number.c_str());
      }
      if (twice) select = true;
    }
    // As far down as the last row goes, and `gap` under it as there is above the first.
    ImGui::SetCursorScreenPos(ImVec2(first_card.x, first_card.y + grid_h));
    ImGui::Dummy(ImVec2(cards_w, gap));
    // The one chosen comes into view when another was chosen (a key, a click on a card half in
    // view) and when the catalog opens; the wheel and the bar are free to leave him.
    if (scrolls && catalog_index_ != catalog_in_view_) {
      const float row_top = static_cast<float>(catalog_index_ / kAcross) * (card_h + gap);
      if (row_top < ImGui::GetScrollY()) {
        ImGui::SetScrollY(row_top);
      } else if (row_top + card_h > ImGui::GetScrollY() + cards_h) {
        ImGui::SetScrollY(row_top + card_h - cards_h);
      }
    }
    catalog_in_view_ = catalog_index_;
    ImGui::EndChild();
    if (select) {
      SelectFromCatalog();
      if (!catalog_open_) {
        EndPopOut();
        return;
      }
    }

    // --- the one chosen: his name (and, when he could not be shown, why) ---
    const float name_y = content.y + cards_h + small(12);
    const bool failed = booth.failed && booth.kind == chosen.id;
    // At the end of the line, the eye: whether the one chosen stands in the picture, in front of
    // the camera, while he is chosen. Off unless the person switches it on; kept with the settings.
    const float eye = booth.can ? px(22) : 0.0f;
    DrawTextFit(list, fonts_.body, ImVec2(content.x, name_y), inner - (eye > 0 ? eye + px(6) : 0.0f),
                failed || !chosen.ready ? color::kTextDim : color::kText, chosen.name);
    if (failed && catalog_told_ != chosen.id) {
      catalog_told_ = chosen.id;
      Notify(booth.note.empty() ? chosen.name + " could not be brought in front of the camera." : booth.note, 2);
    }
    if (eye > 0) {
      const bool shown = settings_.catalog_preview;
      const ImVec2 eye_pos(content.x + inner - eye, std::round(name_y + (fonts_.body->FontSize - eye) * 0.5f));
      if (IconButton("##catalog-eye", shown ? Icon::Eye : Icon::EyeOff, eye_pos, eye,
                     shown ? "The one chosen stands in the picture. Click to leave the picture as it is."
                           : "Show the one chosen in the picture, in front of the camera",
                     {}, shown, shown ? color::Accent() : 0)) {
        std::string error;
        bool done = true;
        if (shown) {
          host_->CloseBooth();
        } else {
          done = host_->OpenBooth(&error);
          if (!done) Notify(error + ".", 2);
        }
        if (done) {
          Settings settings = settings_;
          settings.catalog_preview = !shown;
          ChangeSettings(settings);
          catalog_asked_at_ = -1;
          catalog_told_ = 0;
        }
      }
    }
    // --- Back and Select, at the foot ---
    const float button_y = content.bottom() - px(32) + px(4);
    const float back = DialogButtonWidth("Back");
    if (DialogButton("Back", ImVec2(content.x, button_y), back, 0)) open = false;
    if (open && DialogButton("Select", ImVec2(content.x + back + px(8), button_y), inner - back - px(8), 1, chosen.ready)) {
      SelectFromCatalog();
      if (!catalog_open_) {
        EndPopOut();
        return;
      }
    }
  }
  EndPopOut();
  if (!open) CloseCatalog();
}

// Whether one of the people is starred in Select your actor: the person's stars once they have starred or taken
// the star of anyone, the city's soldiers until then.
bool DirectorUi::CastStarred(const SoldierKind& kind) const {
  return settings_.cast_stars_set ? IsStarred(settings_.cast_stars, CastStarKey(kind)) : kind.group == kStarredCastGroup;
}

// Stars one of kinds_ in Select your actor, or takes its star away, kept with the settings at once. The first
// change starts from the stars there were, the soldiers', so starring someone else keeps them starred.
void DirectorUi::ToggleCastStar(int index) {
  if (index < 0 || index >= static_cast<int>(kinds_.size())) return;
  const SoldierKind& kind = kinds_[static_cast<size_t>(index)];
  if (kind.kit.empty()) return;
  Settings next = settings_;
  if (!next.cast_stars_set) {
    next.cast_stars.clear();
    for (const SoldierKind& other : kinds_) {
      if (other.group == kStarredCastGroup && !other.kit.empty()) ToggleStar(&next.cast_stars, CastStarKey(other));
    }
    next.cast_stars_set = true;
  }
  const bool now = ToggleStar(&next.cast_stars, CastStarKey(kind));
  ChangeSettings(next);
  Notify(now ? kind.name + " is starred: listed first in Select your actor." : kind.name + " is not starred now.",
         now ? 1 : 0);
}

// The catalog as a list: a line to search in, the kinds it leaves by name with their group beside
// them, Select and Back. For a game with more people to choose from than cards can show, and no
// pictures of them: typing a part of a name finds one among thousands.
void DirectorUi::DrawCatalogList(bool first) {
  const int count = static_cast<int>(kinds_.size());
  std::vector<std::string> words;
  {
    const std::string typed = Lowered(catalog_filter_);
    size_t at = 0;
    while (at < typed.size()) {
      const size_t end = typed.find(' ', at);
      if (end != at) words.push_back(typed.substr(at, end == std::string::npos ? end : end - at));
      if (end == std::string::npos) break;
      at = end + 1;
    }
  }
  // The groups for the filter, in the list's order, with how many each has; a group the list lost is no filter.
  std::vector<std::pair<std::string, int>> groups;
  int starred_all = 0;
  for (const SoldierKind& kind : kinds_) {
    if (CastStarred(kind)) ++starred_all;
    if (kind.group.empty()) continue;
    const auto had = std::find_if(groups.begin(), groups.end(), [&](const auto& g) { return g.first == kind.group; });
    if (had == groups.end()) {
      groups.emplace_back(kind.group, 1);
    } else {
      ++had->second;
    }
  }
  const bool by_star = catalog_group_ == kStarredGroup;
  if (!catalog_group_.empty() && !by_star &&
      std::none_of(groups.begin(), groups.end(), [&](const auto& g) { return g.first == catalog_group_; })) {
    catalog_group_.clear();
  }
  catalog_rows_.clear();
  for (int i = 0; i < count; ++i) {
    const SoldierKind& kind = kinds_[static_cast<size_t>(i)];
    if (by_star ? !CastStarred(kind) : !catalog_group_.empty() && kind.group != catalog_group_) continue;
    if (MatchesSearch(kind, words)) catalog_rows_.push_back(i);
  }
  // The starred first (core/stars.h), each part in the list's own order.
  catalog_rows_ = StarredFirst(catalog_rows_, [this](int i) { return CastStarred(kinds_[static_cast<size_t>(i)]); });
  // The C Actor heads the list, starred or not: it is
  // anyone at all, dressed in the store (wardrobe_ui.cpp).
  const auto custom = std::find_if(catalog_rows_.begin(), catalog_rows_.end(),
                                   [this](int i) { return kinds_[static_cast<size_t>(i)].id == kCustomActorKind; });
  if (custom != catalog_rows_.end()) std::rotate(catalog_rows_.begin(), custom, custom + 1);
  catalog_starred_ = 0;
  for (const int i : catalog_rows_) catalog_starred_ += CastStarred(kinds_[static_cast<size_t>(i)]) ? 1 : 0;
  const int shown = static_cast<int>(catalog_rows_.size());
  // The one chosen is one of those the search leaves: the first of them when it left him out.
  int at = -1;
  for (int row = 0; row < shown; ++row) {
    if (catalog_rows_[static_cast<size_t>(row)] == catalog_index_) at = row;
  }
  if (at < 0 && shown > 0) {
    at = 0;
    catalog_index_ = catalog_rows_[0];
  }

  // Its keys work while the search has the keyboard: the arrows choose, Enter selects, Esc goes back. With
  // the filter's list open, they are the list's.
  if (catalog_groups_open_) {
    // (Esc closes that list by itself.)
  } else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
    CloseCatalog();
    return;
  }
  bool select = !catalog_groups_open_ && shown > 0 && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
  bool moved = false;
  if (shown > 0 && !catalog_groups_open_) {
    int to = at;
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true)) to = std::min(shown - 1, at + 1);
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true)) to = std::max(0, at - 1);
    if (ImGui::IsKeyPressed(ImGuiKey_PageDown, true)) to = std::min(shown - 1, at + 10);
    if (ImGui::IsKeyPressed(ImGuiKey_PageUp, true)) to = std::max(0, at - 10);
    if (to != at) {
      at = to;
      catalog_index_ = catalog_rows_[static_cast<size_t>(at)];
      moved = true;
    }
  }

  const float strip = px(46);
  const float width = px(344);
  const float inner = width - px(32);
  const float search_h = px(30);
  const float filter_h = px(28);
  const float row_h = px(26);
  const float around = strip + px(10) + search_h + px(8) + filter_h + px(8) + px(8) + fonts_.caption->FontSize + px(10) + px(32) + px(14);
  const float top = layout_.picture.y + px(10);
  const float foot = (layout_.status.h > 0 ? layout_.status.y : in_->height) - px(8);
  const int room = static_cast<int>(std::floor((foot - top - around) / row_h));
  const int in_view = std::max(4, std::min(room, 16));
  const float rows_h = static_cast<float>(in_view) * row_h;
  const float height = around + rows_h;
  const ImVec2 anchor((layout_.left.w > 0 ? layout_.left.right() : 0.0f) + px(10) + width, top);

  bool open = true;
  Rect content;
  if (BeginPopOut("##catalog", "Select your actor", ImVec2(width, height), ImVec2(width, height), &open, first, &content,
                  &anchor, nullptr)) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    catalog_rect_ = Rect{ImGui::GetWindowPos().x, ImGui::GetWindowPos().y, ImGui::GetWindowSize().x, ImGui::GetWindowSize().y};
    // --- the search: it has the keyboard for as long as the catalog is open ---
    {
      const ImVec2 min(content.x, content.y);
      const ImVec2 max(content.x + inner, content.y + search_h);
      Recessed(list, min, max, px(6), color::kInset);
      FocusRim(list, min, max, px(6));
      DrawIcon(list, Icon::Search, ImVec2(min.x + px(16), min.y + search_h * 0.5f), px(14), color::kTextDim);
      if (catalog_filter_[0] == 0) {
        const std::string hint = "Search " + std::to_string(count) + " people by name";
        list->AddText(fonts_.body, fonts_.body->FontSize,
                      ImVec2(min.x + px(30), min.y + std::round((search_h - fonts_.body->FontSize) * 0.5f)), color::kTextFaint,
                      hint.c_str());
      }
      ImGui::SetCursorScreenPos(ImVec2(min.x + px(22), min.y));
      PushWellStyle(px(8), search_h);
      ImGui::SetNextItemWidth(inner - px(22));
      if (first || (!catalog_groups_open_ && !ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left))) {
        ImGui::SetKeyboardFocusHere();
      }
      ImGui::InputText("##catalog-search", catalog_filter_, sizeof(catalog_filter_));
      PopWellStyle();
    }
    // --- the filter: everyone, the starred, or one group ---
    {
      const ImVec2 min(content.x, content.y + search_h + px(8));
      const ImVec2 max(content.x + inner, min.y + filter_h);
      ImGui::SetCursorScreenPos(min);
      const bool clicked = ImGui::InvisibleButton("##catalog-filter", ImVec2(inner, filter_h));
      const bool hovered = ImGui::IsItemHovered();
      catalog_filter_rect_ = Rect{min.x, min.y, inner, filter_h};
      Recessed(list, min, max, px(5), hovered || catalog_groups_open_ ? color::kInsetHover : color::kInset);
      const float text_y = min.y + std::round((filter_h - fonts_.body->FontSize) * 0.5f);
      const std::string label = by_star ? std::string("Starred") : catalog_group_.empty() ? std::string("Everyone") : catalog_group_;
      const int in_it = by_star ? starred_all : catalog_group_.empty() ? count : [&] {
        for (const auto& g : groups) {
          if (g.first == catalog_group_) return g.second;
        }
        return 0;
      }();
      list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(min.x + px(10), min.y + std::round((filter_h - fonts_.caption->FontSize) * 0.5f)),
                    color::kTextFaint, "Show");
      const float label_x = min.x + px(14) + TextWidth(fonts_.caption, "Show") + px(4);
      const std::string in_it_text = std::to_string(in_it);
      const float number_w = TextWidth(fonts_.caption, in_it_text);
      DrawTextFit(list, fonts_.body, ImVec2(label_x, text_y), max.x - px(30) - number_w - px(8) - label_x,
                  catalog_group_.empty() ? color::kTextDim : color::kText, label);
      list->AddText(fonts_.caption, fonts_.caption->FontSize,
                    ImVec2(max.x - px(26) - number_w, min.y + std::round((filter_h - fonts_.caption->FontSize) * 0.5f)), color::kTextFaint,
                    in_it_text.c_str());
      const ImVec2 chevron(max.x - px(13), min.y + filter_h * 0.5f);
      list->AddTriangleFilled(ImVec2(chevron.x - px(4), chevron.y - px(2)), ImVec2(chevron.x + px(4), chevron.y - px(2)),
                              ImVec2(chevron.x, chevron.y + px(3)), hovered || catalog_groups_open_ ? color::kText : color::kTextDim);
      if (hovered && !catalog_groups_open_) Tooltip("Show everyone, the starred only, or one group of people", {});
      if (clicked) ImGui::OpenPopup("##catalog-groups");
      ImGui::SetNextWindowPos(ImVec2(min.x, max.y + px(4)));
      ImGui::SetNextWindowSizeConstraints(ImVec2(inner, 0), ImVec2(inner, px(420)));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
      ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
      ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, px(10));
      catalog_groups_open_ = ImGui::BeginPopup("##catalog-groups");
      ImGui::PopStyleVar(3);
      if (catalog_groups_open_) {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
        ImGui::PushFont(fonts_.body);
        const auto option = [&](const std::string& value, const std::string& shown_as, int number) {
          ImGui::PushID(value.c_str());
          const std::string many = std::to_string(number);
          if (MenuRow(shown_as.c_str(), many.c_str(), catalog_group_ == value, number > 0) && catalog_group_ != value) {
            catalog_group_ = value;
            catalog_in_view_ = -1;   // the chosen one comes into view in the new list
          }
          const ImVec2 a = ImGui::GetItemRectMin();
          const ImVec2 b = ImGui::GetItemRectMax();
          boxes_["catalog:group:" + (value.empty() ? std::string("all") : value)] = Rect{a.x, a.y, b.x - a.x, b.y - a.y};
          ImGui::PopID();
        };
        option("", "Everyone", count);
        option(kStarredGroup, "Starred", starred_all);
        ImGui::Separator();
        for (const auto& [group, number] : groups) option(group, group, number);
        ImGui::PopFont();
        ImGui::PopStyleVar();
        ImGui::EndPopup();
      }
    }
    // --- the rows, in a room of their own that scrolls ---
    const float rows_y = content.y + search_h + px(8) + filter_h + px(8);
    catalog_cards_ = Rect{content.x, rows_y, inner, rows_h};
    catalog_chosen_ = Rect{};
    ImGui::SetCursorScreenPos(ImVec2(content.x, rows_y));
    // A bar wide enough to take hold of.
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, px(kListScrollBar));
    ImGui::BeginChild("##rows", ImVec2(inner + px(kListScrollBar + 5), rows_h), false,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
    SmoothScrolling();
    ImGui::PopStyleVar();
    ImDrawList* rows = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();   // moves as it scrolls
    const float scroll = ImGui::GetScrollY();
    const int from = std::max(0, static_cast<int>(std::floor(scroll / row_h)));
    const int to = std::min(shown, from + in_view + 2);
    for (int row = from; row < to; ++row) {
      const int index = catalog_rows_[static_cast<size_t>(row)];
      const SoldierKind& kind = kinds_[static_cast<size_t>(index)];
      const ImVec2 min(origin.x, origin.y + static_cast<float>(row) * row_h);
      const ImVec2 max(min.x + inner, min.y + row_h - Pixel());
      ImGui::PushID(index);
      ImGui::SetCursorScreenPos(min);
      const bool row_clicked = ImGui::InvisibleButton("##row", ImVec2(inner, row_h), kRowUnderAStar);
      ImGui::SetItemAllowOverlap();   // its star, at its right end, is a button of its own
      const bool hovered = ImGui::IsItemHovered();
      // The star: lit when starred, there to click under the pointer; a starred one is listed first.
      const bool starred = CastStarred(kind);
      bool star_clicked = false;
      const bool star_hovered = StarMark(ImVec2(max.x - px(14), min.y + row_h * 0.5f), starred, hovered || starred,
                                         starred ? "Take the star away" : "Star: listed first", &star_clicked);
      if (star_clicked) ToggleCastStar(index);
      if (row_clicked && !star_hovered) {
        catalog_index_ = index;
        at = row;
      }
      if (hovered && !star_hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) select = true;
      ImGui::PopID();
      const bool is_chosen = index == catalog_index_;
      if (is_chosen) {
        catalog_chosen_ = Rect{min.x, min.y, inner, row_h};
        rows->AddRectFilled(min, max, WithAlpha(color::Accent(), 46), px(5));
        rows->AddRectFilled(min, ImVec2(min.x + px(3), max.y), color::Accent(), px(2));
      } else if (hovered) {
        rows->AddRectFilled(min, max, WithAlpha(IM_COL32_WHITE, 14), px(5));
      }
      const float text_y = min.y + std::round((row_h - fonts_.body->FontSize) * 0.5f);
      // How many of his kind the film has, then the group, at the end of the line before the star; the name
      // has the rest.
      float right = max.x - px(30);
      if (kind.in_film > 0) {
        const std::string number = std::to_string(kind.in_film);
        const float w = TextWidth(fonts_.caption, number) + px(10);
        rows->AddRectFilled(ImVec2(right - w, min.y + px(5)), ImVec2(right, max.y - px(5)), color::Accent(), px(8));
        rows->AddText(fonts_.caption, fonts_.caption->FontSize,
                      ImVec2(std::round(right - w + px(5)), min.y + std::round((row_h - fonts_.caption->FontSize) * 0.5f)),
                      Hex(0x141414), number.c_str());
        right -= w + px(6);
      }
      if (!kind.group.empty()) {
        const float w = std::min(TextWidth(fonts_.caption, kind.group), inner * 0.42f);
        DrawTextFit(rows, fonts_.caption, ImVec2(right - w, min.y + std::round((row_h - fonts_.caption->FontSize) * 0.5f)), w,
                    color::kTextFaint, kind.group);
        right -= w + px(8);
      }
      DrawTextFit(rows, fonts_.body, ImVec2(min.x + px(12), text_y), right - (min.x + px(12)),
                  kind.ready ? (is_chosen ? color::kText : color::kTextDim) : color::kTextFaint, kind.name);
    }
    // As far down as the last row goes.
    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + static_cast<float>(shown) * row_h));
    ImGui::Dummy(ImVec2(inner, 0));
    // The one chosen comes into view when a key chose another, when the search changed what is
    // listed, and when the catalog opens; the wheel and the bar are free to leave him.
    if (at >= 0 && (moved || first || catalog_index_ != catalog_in_view_)) {
      const float row_top = static_cast<float>(at) * row_h;
      if (row_top < scroll) {
        ImGui::SetScrollY(row_top);
      } else if (row_top + row_h > scroll + rows_h) {
        ImGui::SetScrollY(row_top + row_h - rows_h);
      }
    }
    catalog_in_view_ = catalog_index_;
    ImGui::EndChild();

    // --- how many the search leaves, and the model's own name of the one chosen ---
    const float note_y = rows_y + rows_h + px(8);
    std::string note = shown == 0 ? std::string(words.empty() ? "No one here" : "No one by that name")
                                  : std::to_string(shown) + (shown == count ? " people" : " of " + std::to_string(count));
    if (at >= 0) note += "  \xC2\xB7  " + kinds_[static_cast<size_t>(catalog_index_)].kit;
    DrawTextFit(list, fonts_.caption, ImVec2(content.x, note_y), inner, color::kTextFaint, note);

    // --- Back and Select, at the foot ---
    const bool can = at >= 0 && kinds_[static_cast<size_t>(catalog_index_)].ready;
    const float button_y = content.bottom() - px(32) + px(4);
    const float back = DialogButtonWidth("Back");
    if (DialogButton("Back", ImVec2(content.x, button_y), back, 0)) open = false;
    if (open && DialogButton("Select", ImVec2(content.x + back + px(8), button_y), inner - back - px(8), 1, can)) select = true;
    if (select && at >= 0) {
      SelectFromCatalog();
      if (!catalog_open_) {
        EndPopOut();
        return;
      }
    }
  }
  EndPopOut();
  if (!open) CloseCatalog();
}

}  // namespace gta6d::ui
