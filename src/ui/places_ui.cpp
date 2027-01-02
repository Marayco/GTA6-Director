// Go to a place (World page): a small window beside the properties with a line to search in and the places the host
// has
// (core/places.h): the director's presets first, then the ones the person starred, then the city's named places
// by region, each with its area at the end of its line and a star. Go (or Enter, or a double click) takes the
// camera there and the person's character onto the ground under it; how that went is told when it is done.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/places.h"
#include "core/settings_io.h"
#include "core/stars.h"
#include "imgui_internal.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

// A row with a star over it at its right end: the row takes no press while the pointer was on the star.
constexpr ImGuiButtonFlags kRowUnderAStar =
    static_cast<int>(ImGuiButtonFlags_MouseButtonLeft) | static_cast<int>(ImGuiButtonFlags_AllowItemOverlap);

}  // namespace

void DirectorUi::OpenPlaces() {
  if (places_.empty()) places_ = host_->Places();
  if (places_.empty()) {
    Notify("There are no places to go to here.", 2);
    return;
  }
  places_open_ = true;
  places_age_ = 0;
  places_filter_[0] = 0;
  places_index_ = -1;
  places_in_view_ = -1;
}

void DirectorUi::ClosePlaces() {
  places_open_ = false;
  places_rect_ = Rect{};
}

bool DirectorUi::PlaceStarred(const Place& place) const { return IsStarred(settings_.place_stars, place.name); }

void DirectorUi::TogglePlaceStar(int index) {
  if (index < 0 || index >= static_cast<int>(places_.size())) return;
  const Place& place = places_[static_cast<size_t>(index)];
  Settings next = settings_;
  const bool now = ToggleStar(&next.place_stars, place.name);
  ChangeSettings(next);
  Notify(now ? place.name + " is starred: listed first in Go to a place." : place.name + " is not starred now.", now ? 1 : 0);
}

void DirectorUi::GoToChosenPlace() {
  if (places_index_ < 0 || places_index_ >= static_cast<int>(places_.size())) return;
  const Place place = places_[static_cast<size_t>(places_index_)];
  std::string error;
  if (!host_->GoToPlace(place, &error)) {
    Notify(error + ".", 2);
    return;
  }
  if (doc_->playing()) doc_->Stop();
  if (doc_->looking_through()) doc_->SetLookingThrough(false);
  ClosePlaces();
  Notify("Moving camera to " + place.name + " (streaming ground\xE2\x80\xA6)");
}

// How the last trip went, told once it is over.
void DirectorUi::WatchTravel() {
  const TravelNow now = host_->TravelState();
  if (!now.can || now.ended == travel_seen_) return;
  const bool first = travel_seen_ == ~0ull;
  travel_seen_ = now.ended;
  if (first || now.said.empty()) return;
  Notify(now.said, now.ok ? 1 : 2);
}

void DirectorUi::DrawPlaces() {
  WatchTravel();
  if (!places_open_) return;
  // A film that plays has the camera: the window gives way, as the catalog does.
  if (doc_->playing()) {
    ClosePlaces();
    return;
  }
  const bool first = places_age_ == 0;
  places_age_ += std::max(in_->dt, 1e-4f);
  const int count = static_cast<int>(places_.size());

  // What the search leaves, in the order shown: the presets, the starred, the rest (cached until filter/stars/list change).
  if (places_cached_count_ != places_.size() || places_cached_filter_ != places_filter_ ||
      places_cached_stars_ != settings_.place_stars) {
    places_cached_count_ = places_.size();
    places_cached_filter_ = places_filter_;
    places_cached_stars_ = settings_.place_stars;
    const std::vector<std::string> words = SearchWordsOf(places_filter_);
    std::vector<int> listed;
    listed.reserve(places_.size());
    for (int i = 0; i < count; ++i) {
      if (PlaceMatches(places_[static_cast<size_t>(i)], words)) listed.push_back(i);
    }
    places_rows_ = PlaceOrder(places_, listed, settings_.place_stars);
  }
  const int shown = static_cast<int>(places_rows_.size());
  int at = -1;
  for (int row = 0; row < shown; ++row) {
    if (places_rows_[static_cast<size_t>(row)] == places_index_) at = row;
  }
  if (at < 0 && shown > 0) {
    at = 0;
    places_index_ = places_rows_[0];
  }

  // Its keys work while the search has the keyboard: the arrows choose, Enter goes, Esc goes back.
  if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
    ClosePlaces();
    return;
  }
  bool go = shown > 0 && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
  bool moved = false;
  if (shown > 0) {
    int to = at;
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true)) to = std::min(shown - 1, at + 1);
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true)) to = std::max(0, at - 1);
    if (ImGui::IsKeyPressed(ImGuiKey_PageDown, true)) to = std::min(shown - 1, at + 10);
    if (ImGui::IsKeyPressed(ImGuiKey_PageUp, true)) to = std::max(0, at - 10);
    if (to != at) {
      at = to;
      places_index_ = places_rows_[static_cast<size_t>(at)];
      moved = true;
    }
  }

  const float strip = px(46);
  const float width = px(364);
  const float inner = width - px(32);
  const float search_h = px(30);
  const float row_h = px(26);
  const float around = strip + px(10) + search_h + px(8) + px(8) + fonts_.caption->FontSize + px(10) + px(32) + px(14);
  const float top = layout_.picture.y + px(10);
  const float foot = (layout_.status.h > 0 ? layout_.status.y : in_->height) - px(8);
  const int room = static_cast<int>(std::floor((foot - top - around) / row_h));
  const int in_view = std::max(4, std::min(room, 16));
  const float rows_h = static_cast<float>(in_view) * row_h;
  const float height = around + rows_h;
  // Its top right corner beside the properties, where the World page that opened it is.
  const float right_edge = layout_.right.w > 0 ? layout_.right.x - px(10) : in_->width - px(10);
  const ImVec2 anchor(right_edge, top);

  bool open = true;
  Rect content;
  if (BeginPopOut("##places", "Go to a place", ImVec2(width, height), ImVec2(width, height), &open, first, &content, &anchor,
                  nullptr)) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    places_rect_ = Rect{ImGui::GetWindowPos().x, ImGui::GetWindowPos().y, ImGui::GetWindowSize().x, ImGui::GetWindowSize().y};
    // --- the search: it has the keyboard for as long as the window is open ---
    {
      const ImVec2 min(content.x, content.y);
      const ImVec2 max(content.x + inner, content.y + search_h);
      Recessed(list, min, max, px(6), color::kInset);
      FocusRim(list, min, max, px(6));
      DrawIcon(list, Icon::Search, ImVec2(min.x + px(16), min.y + search_h * 0.5f), px(14), color::kTextDim);
      if (places_filter_[0] == 0) {
        const std::string hint = "Search " + std::to_string(count) + " places by name or area";
        list->AddText(fonts_.body, fonts_.body->FontSize,
                      ImVec2(min.x + px(30), min.y + std::round((search_h - fonts_.body->FontSize) * 0.5f)), color::kTextFaint,
                      hint.c_str());
      }
      ImGui::SetCursorScreenPos(ImVec2(min.x + px(22), min.y));
      PushWellStyle(px(8), search_h);
      ImGui::SetNextItemWidth(inner - px(22));
      if (first || (!ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left))) ImGui::SetKeyboardFocusHere();
      ImGui::InputText("##places-search", places_filter_, sizeof(places_filter_));
      PopWellStyle();
    }
    // --- the rows, in a room of their own that scrolls ---
    const float rows_y = content.y + search_h + px(8);
    ImGui::SetCursorScreenPos(ImVec2(content.x, rows_y));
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
      const int index = places_rows_[static_cast<size_t>(row)];
      const Place& place = places_[static_cast<size_t>(index)];
      const ImVec2 min(origin.x, origin.y + static_cast<float>(row) * row_h);
      const ImVec2 max(min.x + inner, min.y + row_h - Pixel());
      ImGui::PushID(index);
      ImGui::SetCursorScreenPos(min);
      const bool row_clicked = ImGui::InvisibleButton("##row", ImVec2(inner, row_h), kRowUnderAStar);
      ImGui::SetItemAllowOverlap();   // its star, at its right end, is a button of its own
      const bool hovered = ImGui::IsItemHovered();
      const bool starred = PlaceStarred(place);
      bool star_clicked = false;
      const bool star_hovered = StarMark(ImVec2(max.x - px(14), min.y + row_h * 0.5f), starred, hovered || starred,
                                         starred ? "Take the star away" : "Star: listed first", &star_clicked);
      if (star_clicked) TogglePlaceStar(index);
      if (row_clicked && !star_hovered) {
        places_index_ = index;
        at = row;
      }
      if (hovered && !star_hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        places_index_ = index;
        at = row;
        go = true;
      }
      if (hovered && !star_hovered) {
        std::string tip = place.name + "\n" + place.area;
        if (!place.category.empty()) tip += "\n" + place.category;
        if (place.flags.find("unconfirmed") != std::string::npos) tip += "\nNot confirmed in the game";
        Tooltip(tip, {});
      }
      ImGui::PopID();
      const bool is_chosen = index == places_index_;
      if (is_chosen) {
        rows->AddRectFilled(min, max, WithAlpha(color::Accent(), 46), px(5));
        rows->AddRectFilled(min, ImVec2(min.x + px(3), max.y), color::Accent(), px(2));
      } else if (hovered) {
        rows->AddRectFilled(min, max, WithAlpha(IM_COL32_WHITE, 14), px(5));
      }
      const float text_y = min.y + std::round((row_h - fonts_.body->FontSize) * 0.5f);
      // The area at the end of the line before the star, a preset's word for what it is; the name has the rest.
      float right = max.x - px(30);
      const std::string& tail = place.preset ? place.area : place.area.empty() ? place.region : place.area;
      if (!tail.empty()) {
        const float w = std::min(TextWidth(fonts_.caption, tail), inner * 0.42f);
        DrawTextFit(rows, fonts_.caption, ImVec2(right - w, min.y + std::round((row_h - fonts_.caption->FontSize) * 0.5f)), w,
                    color::kTextFaint, tail);
        right -= w + px(8);
      }
      // A preset's name is in the accent: the director's own, at the top.
      DrawTextFit(rows, fonts_.body, ImVec2(min.x + px(12), text_y), right - (min.x + px(12)),
                  place.preset ? color::Accent() : is_chosen ? color::kText : color::kTextDim, place.name);
    }
    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + static_cast<float>(shown) * row_h));
    ImGui::Dummy(ImVec2(inner, 0));
    if (at >= 0 && (moved || first || places_index_ != places_in_view_)) {
      const float row_top = static_cast<float>(at) * row_h;
      if (row_top < scroll) {
        ImGui::SetScrollY(row_top);
      } else if (row_top + row_h > scroll + rows_h) {
        ImGui::SetScrollY(row_top + row_h - rows_h);
      }
    }
    places_in_view_ = places_index_;
    ImGui::EndChild();

    // --- how many the search leaves ---
    const float note_y = rows_y + rows_h + px(8);
    const std::string note = shown == 0 ? std::string("No place by that name")
                                        : std::to_string(shown) + (shown == count ? " places" : " of " + std::to_string(count));
    DrawTextFit(list, fonts_.caption, ImVec2(content.x, note_y), inner, color::kTextFaint, note);

    // --- Back and Go, at the foot ---
    const float button_y = content.bottom() - px(32) + px(4);
    const float back = DialogButtonWidth("Back");
    if (DialogButton("Back", ImVec2(content.x, button_y), back, 0)) open = false;
    if (open && DialogButton("Go", ImVec2(content.x + back + px(8), button_y), inner - back - px(8), 1, at >= 0)) go = true;
  }
  EndPopOut();
  if (!open) {
    ClosePlaces();
    return;
  }
  if (go && at >= 0) GoToChosenPlace();
}

// The World page's button that opens it, for a host that has places to go to.
void DirectorUi::DrawGoToPlace() {
  places_button_ = Rect{};
  if (!host_->TravelState().can) return;
  const TravelNow travel = host_->TravelState();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const ImVec2 min(at.x, at.y + px(2));
  const ImVec2 max(at.x + row_width_, at.y + px(30));
  places_button_ = Rect{min.x, min.y, max.x - min.x, max.y - min.y};
  const std::string label = travel.going ? "Going to " + travel.to + "\xE2\x80\xA6" : std::string("Go to a place");
  ImGui::BeginDisabled(travel.going);
  if (TextButton("##go-to-place", label.c_str(), min, max,
                 "Takes the camera to a place of the city, the Military Base and the director's other presets first, "
                 "and puts your character on the ground there")) {
    if (places_open_) {
      ClosePlaces();
    } else {
      OpenPlaces();
    }
  }
  ImGui::EndDisabled();
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(38)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

}  // namespace gta6d::ui
