// The scene's props in the editor (core/scene_props.h, plugin/scene_props.h): the picker beside the outliner, the
// outliner's list, the Prop page, and the marks in the picture that a prop is moved and turned by.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "core/cast.h"
#include "core/guarded_work.h"
#include "core/screen_video.h"
#include "core/scene_props.h"
#include "core/timecode.h"
#include "core/world_blasts.h"
#include "core/world_effects.h"
#include "imgui_internal.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

constexpr int kRowsShown = 10;              // the picker's rows before they scroll
constexpr int kVideoScreensCategory = -2;   // live-discovered prop models with a video screen render target
constexpr float kFarthest = 400.0f;
constexpr float kLarge = 4.0f;              // a prop longer than this is taken in the picture on the Prop page only
constexpr float kLowGrab = 0.6f;            // taken this near its foot it goes onto what the pointer is over
constexpr float kPi = 3.14159265f;
constexpr char kPlaceGesture[] = "place-prop";
constexpr char kDragGesture[] = "drag-prop";
constexpr char kTurnGesture[] = "turn-prop";

float WithinATurn(float degrees) {
  degrees = std::fmod(degrees, 360.0f);
  return degrees < 0 ? degrees + 360.0f : degrees;
}

std::string TooMany() {
  return "A scene holds " + std::to_string(kMostSceneProps) + " props at most. Remove one first.";
}

float LongestSide(const PropBox& box) {
  return std::max({box.high[0] - box.low[0], box.high[1] - box.low[1], box.high[2] - box.low[2]});
}

}  // namespace

const Item* DirectorUi::PropItem(int item_id) const {
  for (const Item& item : doc_->shot().items) {
    if (item.id == item_id && item.kind == ItemKind::Prop) return &item;
  }
  return nullptr;
}

int DirectorUi::ShownProp() const {
  if (PropItem(props_.shown)) return props_.shown;
  for (const Item& item : doc_->shot().items) {
    if (item.kind == ItemKind::Prop) return item.id;
  }
  return 0;
}

void DirectorUi::TakeProp(int item_id) {
  props_.shown = item_id;
  props_.focus = true;
  vehicle_focus_ = false;   // Delete, R and Ctrl+C are the prop's now
  walk_focus_ = false;
  drive_focus_ = false;
  cue_focus_ = false;
  gait_key_focus_ = false;
  graph_focus_ = false;
  page_ = Page::Prop;
  panels_.right = true;
}

PropBox DirectorUi::BoxOfProp(const Item& item) const {
  PropBox box;
  if (host_->PropBoxOf(item.kit, &box)) return box;
  for (int i = 0; i < 2; ++i) {
    box.low[i] = -0.25f;
    box.high[i] = 0.25f;
  }
  box.low[2] = 0;
  box.high[2] = 0.5f;
  return box;
}

bool DirectorUi::PropOverGround(const float position[3], float* over) const {
  float floor = 0;
  if (!FloorUnder(position, &floor)) return false;
  *over = position[1] - floor;
  if (std::fabs(*over) < 0.02f) *over = 0;
  return true;
}

// --- the picker --------------------------------------------------------------------------------------

void DirectorUi::OpenPropPicker(int swap) {
  if (!host_->CanProp()) {
    Notify("Props cannot be made here.", 2);
    return;
  }
  CameraView view;
  if (!host_->View(&view)) {
    Notify("Turn the free camera on first (" + FreeCamKey() + "): a prop is placed in the picture.", 2);
    return;
  }
  if (swap == 0 && PropsIn(doc_->shot()) >= kMostSceneProps) {
    Notify(TooMany(), 2);
    return;
  }
  if (catalog_open_) CloseCatalog();
  CloseVehiclePicker();
  CloseLightPicker();
  if (placing_) EndPlacing(false);
  EndPlacingVehicle(false);
  EndPlacingProp(false);
  EndVehicleFollowing(true);
  EndPropFollowing(true);
  palette_open_ = false;
  menu_open_ = -1;
  props_.picker_open = true;
  props_.swap = swap;
  props_.picker_age = 0;
  props_.search[0] = 0;
  props_.found_for = "\n";
  props_.scroll_to = true;
}

void DirectorUi::ClosePropPicker() {
  props_.picker_open = false;
  props_.categories_open = false;
  props_.swap = 0;
  props_.picker_rect = Rect{};
}

void DirectorUi::SearchProps(const std::string& text) {
  std::snprintf(props_.search, sizeof(props_.search), "%s", text.c_str());
}

void DirectorUi::FindPropsAgain() {
  const std::vector<std::string> screen_models = host_->VideoScreenModels();
  const std::string wanted =
      std::to_string(props_.category) + "\n" + std::to_string(screen_models.size()) + "\n" + props_.search;
  if (wanted == props_.found_for) return;
  props_.found_for = wanted;
  props_.found.clear();
  props_.chosen = 0;
  props_.scroll_to = true;
  const PropListPtr offered = host_->PropModels();
  if (!offered) return;
  const int min_category = screen_models.empty() ? -1 : kVideoScreensCategory;
  props_.category = std::clamp(props_.category, min_category, static_cast<int>(offered->categories.size()) - 1);
  const bool searching = props_.search[0] != 0;
  if (!searching && props_.category == kVideoScreensCategory) {
    std::set<std::string_view> allowed(screen_models.begin(), screen_models.end());
    std::set<std::string_view> seen;
    for (size_t i = 0; i < offered->props.size(); ++i) {
      const std::string& model = offered->props[i].model;
      if (allowed.count(model) && seen.insert(model).second) props_.found.push_back(static_cast<int>(i));
    }
    return;
  }
  props_.found = FindProps(*offered, props_.search, searching ? -1 : props_.category);
  // What is typed can be a model the list does not have.
  std::string model, error;
  if (!searching || !PropModelFromText(props_.search, &model, &error)) return;
  const bool whole = model.find('_') != std::string::npos || model.compare(0, 2, "0x") == 0;
  const bool listed = std::any_of(props_.found.begin(), props_.found.end(),
                                  [&](int index) { return offered->props[static_cast<size_t>(index)].model == model; });
  if (!listed && (whole || props_.found.empty())) props_.found.push_back(-1);
}

void DirectorUi::DrawPropPicker() {
  if (!props_.picker_open) return;
  const PropListPtr offered = host_->PropModels();
  // A film that plays has the camera: the picker gives way.
  if (doc_->playing() || !offered || (props_.swap != 0 && !PropItem(props_.swap))) {
    ClosePropPicker();
    return;
  }
  const bool first = props_.picker_age == 0;
  props_.picker_age += std::max(in_->dt, 1e-4f);
  FindPropsAgain();
  const bool searching = props_.search[0] != 0;
  const int count = static_cast<int>(props_.found.size());
  const auto model_at = [&](int row) -> std::string {
    if (row < 0 || row >= count) return {};
    const int index = props_.found[static_cast<size_t>(row)];
    if (index >= 0) return offered->props[static_cast<size_t>(index)].model;
    std::string model, error;
    return PropModelFromText(props_.search, &model, &error) ? model : std::string();
  };
  const auto choose = [&](int row) {
    props_.chosen = std::clamp(row, 0, std::max(0, count - 1));
    props_.scroll_to = true;
  };

  // The search has the keyboard, but for these.
  bool place = false;
  if (!props_.categories_open) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
      ClosePropPicker();
      return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) place = true;
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true)) choose(props_.chosen + 1);
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true)) choose(props_.chosen - 1);
    if (ImGui::IsKeyPressed(ImGuiKey_PageDown, true)) choose(props_.chosen + kRowsShown);
    if (ImGui::IsKeyPressed(ImGuiKey_PageUp, true)) choose(props_.chosen - kRowsShown);
  }

  const float width = px(400);
  const float inner = width - px(28);
  const float search_h = px(30), filter_h = px(28), row_h = px(28), buttons_h = px(32);
  const float rows_h = row_h * static_cast<float>(kRowsShown);
  const float caption_h = fonts_.caption->FontSize;
  const float content_h = search_h + px(8) + filter_h + px(8) + rows_h + px(10) + caption_h + px(12) + buttons_h;
  const float height = px(46) + px(10) + content_h + px(14);
  const ImVec2 anchor((layout_.left.w > 0 ? layout_.left.right() : 0.0f) + px(10) + width, layout_.picture.y + px(10));
  bool open = true;
  Rect content;
  if (BeginPopOut("##props", props_.swap ? "Change the prop's model" : "Place a prop", ImVec2(width, height),
                  ImVec2(width, height), &open, first, &content, &anchor, nullptr)) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 window = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    props_.picker_rect = Rect{window.x, window.y, size.x, size.y};
    const auto centred = [](float top, float room, const ImFont* font) {
      return top + std::round((room - font->FontSize) * 0.5f);
    };

    // --- the search ---
    {
      const ImVec2 min(content.x, content.y), max(content.x + inner, content.y + search_h);
      Recessed(list, min, max, px(6), color::kInset);
      FocusRim(list, min, max, px(6));
      DrawIcon(list, Icon::Search, ImVec2(min.x + px(16), min.y + search_h * 0.5f), px(14), color::kTextDim);
      if (!searching) {
        const std::string hint = "Search " + std::to_string(offered->props.size()) + " objects, or type a model's name";
        list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(min.x + px(30), centred(min.y, search_h, fonts_.body)),
                      color::kTextFaint, hint.c_str());
      }
      ImGui::SetCursorScreenPos(ImVec2(min.x + px(22), min.y));
      PushWellStyle(px(8), search_h);
      ImGui::SetNextItemWidth(inner - px(22));
      if (first || (!props_.categories_open && !ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left))) {
        ImGui::SetKeyboardFocusHere();
      }
      ImGui::InputText("##prop-search", props_.search, sizeof(props_.search));
      PopWellStyle();
      if (record_boxes_) boxes_["prop:search"] = Rect{min.x, min.y, inner, search_h};
    }

    // --- one of the categories; a search goes through all of them ---
    {
      const std::vector<std::string> screen_models = host_->VideoScreenModels();
      const ImVec2 min(content.x, content.y + search_h + px(8)), max(content.x + inner, min.y + filter_h);
      ImGui::SetCursorScreenPos(min);
      const bool clicked = ImGui::InvisibleButton("##prop-category", ImVec2(inner, filter_h)) && !searching;
      const bool hovered = !searching && ImGui::IsItemHovered();
      const bool lit = hovered || props_.categories_open;
      if (record_boxes_) boxes_["prop:category"] = Rect{min.x, min.y, inner, filter_h};
      Recessed(list, min, max, px(5), lit ? color::kInsetHover : color::kInset);
      const std::string label = searching                                  ? "Every object with that name"
                                : props_.category == kVideoScreensCategory ? "Video screens"
                                : props_.category < 0                      ? "All objects"
                                                                           : offered->categories[static_cast<size_t>(props_.category)];
      const std::string number = std::to_string(count);
      const float number_w = TextWidth(fonts_.caption, number);
      list->AddText(fonts_.caption, caption_h, ImVec2(min.x + px(10), centred(min.y, filter_h, fonts_.caption)),
                    color::kTextFaint, "Show");
      const float label_x = min.x + px(18) + TextWidth(fonts_.caption, "Show");
      DrawTextFit(list, fonts_.body, ImVec2(label_x, centred(min.y, filter_h, fonts_.body)),
                  max.x - px(38) - number_w - label_x, searching ? color::kTextDim : color::kText, label);
      list->AddText(fonts_.caption, caption_h, ImVec2(max.x - px(26) - number_w, centred(min.y, filter_h, fonts_.caption)),
                    color::kTextFaint, number.c_str());
      if (!searching) {
        const ImVec2 tip(max.x - px(13), min.y + filter_h * 0.5f);
        list->AddTriangleFilled(ImVec2(tip.x - px(4), tip.y - px(2)), ImVec2(tip.x + px(4), tip.y - px(2)),
                                ImVec2(tip.x, tip.y + px(3)), lit ? color::kText : color::kTextDim);
      }
      if (hovered && !props_.categories_open) Tooltip("Show the objects of one category", {});
      if (clicked) ImGui::OpenPopup("##prop-categories");
      ImGui::SetNextWindowPos(ImVec2(min.x, max.y + px(4)));
      ImGui::SetNextWindowSizeConstraints(ImVec2(inner, 0), ImVec2(inner, px(420)));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
      ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
      props_.categories_open = ImGui::BeginPopup("##prop-categories");
      ImGui::PopStyleVar(2);
      if (props_.categories_open) {
        std::vector<int> numbers(offered->categories.size());
        for (const PropModel& prop : offered->props) ++numbers[static_cast<size_t>(prop.category)];
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
        ImGui::PushFont(fonts_.body);
        const auto add_row = [&](int id, const std::string& name, const std::string& many) {
          ImGui::PushID(id);
          if (MenuRow(name.c_str(), many.empty() ? nullptr : many.c_str(), props_.category == id)) props_.category = id;
          const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
          if (record_boxes_) boxes_["prop:category:" + name] = Rect{a.x, a.y, b.x - a.x, b.y - a.y};
          ImGui::PopID();
        };
        add_row(-1, "All objects", {});
        if (!screen_models.empty()) add_row(kVideoScreensCategory, "Video screens", std::to_string(screen_models.size()));
        for (int i = 0; i < static_cast<int>(numbers.size()); ++i) {
          add_row(i, offered->categories[static_cast<size_t>(i)], std::to_string(numbers[static_cast<size_t>(i)]));
        }
        ImGui::PopFont();
        ImGui::PopStyleVar();
        ImGui::EndPopup();
      }
    }

    // --- the objects: a click chooses one, a double click places it ---
    const float rows_y = content.y + search_h + px(8) + filter_h + px(8);
    const bool scrolls = count > kRowsShown;
    ImGui::SetCursorScreenPos(ImVec2(content.x, rows_y));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, px(kListScrollBar));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::BeginChild("##prop-models", ImVec2(inner, rows_h), false,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse |
                          (scrolls ? 0 : ImGuiWindowFlags_NoScrollbar));
    SmoothScrolling();
    {
      ImDrawList* rows = ImGui::GetWindowDrawList();
      const float row_w = inner - (scrolls ? px(kListScrollBar + 4) : 0.0f);
      ImGuiListClipper clipper;
      clipper.Begin(count, row_h);
      while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
          const int index = props_.found[static_cast<size_t>(i)];
          const PropModel* prop = index >= 0 ? &offered->props[static_cast<size_t>(index)] : nullptr;
          const ImVec2 at = ImGui::GetCursorScreenPos();
          ImGui::PushID(i);
          if (ImGui::InvisibleButton("##prop-model", ImVec2(row_w, row_h))) props_.chosen = i;
          const bool hovered = ImGui::IsItemHovered();
          if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            props_.chosen = i;
            place = true;
          }
          ImGui::PopID();
          const bool current = i == props_.chosen;
          RowPlate(rows, ImVec2(at.x, at.y + px(1)), ImVec2(at.x + row_w, at.y + row_h - px(1)), current, hovered);
          DrawIcon(rows, Icon::Prop, ImVec2(at.x + px(15), at.y + row_h * 0.5f), px(15),
                   current ? color::Accent() : color::kTextDim);
          const std::string title = prop ? prop->title : "Use the model \"" + model_at(i) + "\"";
          const float room = row_w - px(38);
          const float title_w = std::min(TextWidth(fonts_.body, title), room);
          DrawTextFit(rows, fonts_.body, ImVec2(at.x + px(30), centred(at.y, row_h, fonts_.body)), room,
                      current ? color::kText : Hex(0xD0D0D0), title);
          // The model's name, as far as there is room beside the title.
          const float aside_room = std::min(px(170), room - title_w - px(12));
          if (prop && aside_room > px(50)) {
            const float aside_w = std::min(aside_room, TextWidth(fonts_.caption, prop->model));
            const ImVec2 aside(at.x + row_w - px(8) - aside_w, centred(at.y, row_h, fonts_.caption));
            DrawTextFit(rows, fonts_.caption, aside, aside_room, color::kTextFaint, prop->model);
          }
          if (hovered && prop) {
            const std::string& category = offered->categories[static_cast<size_t>(prop->category)];
            Tooltip(searching ? prop->model + ", " + category : prop->model, {});
          }
        }
      }
      if (count == 0) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const std::string none = std::string("No object has \"") + props_.search + "\" in its name.";
        Note(fonts_.caption, at.x + px(4), at.y + px(6), inner - px(8), none.c_str());
      }
      if (props_.scroll_to && scrolls) {
        const float top = static_cast<float>(props_.chosen) * row_h;
        if (top < ImGui::GetScrollY()) ImGui::SetScrollY(top);
        else if (top + row_h > ImGui::GetScrollY() + rows_h) ImGui::SetScrollY(top + row_h - rows_h);
      }
      props_.scroll_to = false;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);

    // --- the chosen one's size, then Back and Place ---
    const std::string chosen = model_at(props_.chosen);
    PropBox box;
    const std::string about = chosen.empty() ? std::string() : host_->PropBoxOf(chosen, &box) ? PropSizeText(box) : "Size not known";
    DrawTextFit(list, fonts_.caption, ImVec2(content.x, rows_y + rows_h + px(10)), inner, color::kTextFaint, about);
    const float button_y = rows_y + rows_h + px(10) + caption_h + px(12);
    const float back = DialogButtonWidth("Back");
    if (DialogButton("Back", ImVec2(content.x, button_y), back, 0)) open = false;
    if (DialogButton(props_.swap ? "Use this" : "Place", ImVec2(content.x + back + px(8), button_y), inner - back - px(8), 1,
                     !chosen.empty())) {
      place = true;
    }
    const std::string taken = model_at(props_.chosen);
    if (open && place && !taken.empty()) {
      const int swap = props_.swap;
      EndPopOut();
      ClosePropPicker();
      if (swap == 0) {
        PlaceProp(taken);
      } else if (Item* item = doc_->EditItem(swap, "Change the prop's model")) {
        // A name of one's own stays.
        const std::string title = PropTitle(taken), before = PropTitle(item->kit);
        if (title != before && IsGivenPropName(item->name, before)) item->name = FreePropName(doc_->shot(), title);
        // One that still stands as its model has to stands as the new one has to.
        const PropStand had = PropStandOf(item->kit), stand = PropStandOf(taken);
        if (item->tilt[0] == had.tilt && item->tilt[1] == had.lean) {
          item->tilt[0] = stand.tilt;
          item->tilt[1] = stand.lean;
          item->heading = WithinATurn(item->heading + stand.turn - had.turn);
        }
        item->kit = taken;
      }
      return;
    }
  }
  EndPopOut();
  if (!open) ClosePropPicker();
}

// --- placing and edits -------------------------------------------------------------------------------

void DirectorUi::PlaceProp(const std::string& model) {
  CameraView view;
  if (monitor_.w <= 0 || monitor_.h <= 0 || !host_->View(&view)) {
    Notify("The free camera is off: there is no picture to place a prop in.", 2);
    return;
  }
  if (PropsIn(doc_->shot()) >= kMostSceneProps) {
    Notify(TooMany(), 2);
    return;
  }
  EndPropFollowing(true);
  EndVehicleFollowing(true);
  EndPlacingProp(false);
  if (drive_vehicle_ != 0) EndDriveTool(true);
  StopPlayback();
  // On the ground a little under the middle of the picture, its front to the camera, until the pointer moves it.
  float place[3];
  bool grounded = false;
  if (!PlaceAt(view, monitor_.w / monitor_.h, 0.5f, 0.62f, GuessedGround(view), place, &grounded)) {
    place[0] = view.position[0] - std::sin(view.yaw) * 5.0f;
    place[1] = GuessedGround(view);
    place[2] = view.position[2] - std::cos(view.yaw) * 5.0f;
    float floor = 0;
    if (FloorUnder(place, &floor)) place[1] = floor;
  }
  const std::string name = FreePropName(doc_->shot(), PropTitle(model));
  const int id = doc_->AddItem(ItemKind::Prop, name, kPlaceGesture, false);
  if (Item* item = doc_->EditItem(id, "Add prop", kPlaceGesture)) {
    item->kit = model;
    for (int i = 0; i < 3; ++i) item->position[i] = place[i];
    item->heading = WithinATurn(view.yaw * 180.0f / kPi + 180.0f);
    StandNewProp(item);
    item->marked = true;
  }
  props_.placing = id;
  props_.list_open = true;
  TakeProp(id);
  Notify(name + " is being made. Point where it is to stand and click; Esc gives up.");
}

void DirectorUi::EndPlacingProp(bool keep) {
  if (!props_.placing) return;
  const int id = props_.placing;
  props_.placing = 0;
  if (keep) {
    doc_->EndGesture();
    const Item* item = PropItem(id);
    if (!item) return;
    TakeProp(id);
    Notify(item->name + " is placed. Drag it in the picture to move it, R turns it.", 1);
    return;
  }
  doc_->AbandonGesture(kPlaceGesture);
  // Another edit in between has made its adding a step of its own.
  if (PropItem(id)) {
    Shot* shot = doc_->EditShot("Remove prop");
    shot->items.erase(
        std::remove_if(shot->items.begin(), shot->items.end(), [&](const Item& item) { return item.id == id; }),
        shot->items.end());
  }
  props_.focus = false;
  Notify("No new prop.");
}

void DirectorUi::MoveProp(int item_id, const float position[3], const char* label, const char* gesture) {
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(position[i])) return;
  }
  const Item* now = PropItem(item_id);
  if (!now || (now->position[0] == position[0] && now->position[1] == position[1] && now->position[2] == position[2])) return;
  if (Item* item = doc_->EditItem(item_id, label, gesture)) {
    for (int i = 0; i < 3; ++i) item->position[i] = position[i];
  }
}

void DirectorUi::TurnProp(int item_id, float degrees, const char* label, const char* gesture) {
  if (!std::isfinite(degrees)) return;
  if (Item* item = doc_->EditItem(item_id, label, gesture)) item->heading = WithinATurn(degrees);
}

void DirectorUi::RemoveProp(int item_id) {
  if (item_id == props_.placing) {
    EndPlacingProp(false);
    return;
  }
  const Item* item = PropItem(item_id);
  if (!item) return;
  const std::string name = item->name;
  EndPropFollowing(true);
  Shot* shot = doc_->EditShot("Remove prop");
  shot->items.erase(
      std::remove_if(shot->items.begin(), shot->items.end(), [&](const Item& one) { return one.id == item_id; }),
      shot->items.end());
  props_.focus = false;
  Notify("Removed " + name + ". Ctrl+Z brings it back.", 1);
}

void DirectorUi::DuplicateProp() {
  const Item* source = PropItem(ShownProp());
  if (!source) {
    Notify("No prop to duplicate.");
    return;
  }
  if (PropsIn(doc_->shot()) >= kMostSceneProps) {
    Notify(TooMany(), 2);
    return;
  }
  EndPlacingProp(true);
  EndPropFollowing(true);
  source = PropItem(ShownProp());
  // Beside it, along its own width, as high over the ground there as it is over its own.
  const PropBox box = BoxOfProp(*source);
  const float apart = box.high[0] - box.low[0] + 0.1f;
  const float h = source->heading * kPi / 180.0f;
  const float offset[3] = {std::cos(h) * apart, 0, -std::sin(h) * apart};
  Item copy = CopyOfProp(*source, offset);
  host_->PropInHand(source->id);
  float over = 0, floor = 0;
  if (PropOverGround(source->position, &over)) {
    const float foot[3] = {copy.position[0], copy.position[1] - over, copy.position[2]};
    if (FloorUnder(foot, &floor)) copy.position[1] = floor + over;
  }
  const std::string name = source->name;
  copy.name = FreePropName(doc_->shot(), PropTitle(source->kit));
  const std::string copied = copy.name;
  TakeProp(doc_->AddCopy(std::move(copy), "Duplicate prop", {}, false));
  Notify(copied + " is a copy of " + name + ", beside it.", 1);
}

void DirectorUi::CopyProp() {
  const Item* item = PropItem(ShownProp());
  if (!item) {
    Notify("No prop to copy.");
    return;
  }
  props_.copied.assign(1, *item);
  props_.copied_last = true;
  overlays_.copied_last = false;
  Notify(item->name + " is copied. Ctrl+V puts a copy in the middle of the picture.", 1);
}

void DirectorUi::PasteProp() {
  if (props_.copied.empty()) {
    Notify("No prop is copied.");
    return;
  }
  CameraView view;
  if (monitor_.w <= 0 || monitor_.h <= 0 || !host_->View(&view)) {
    Notify("The free camera is off: there is no picture to put it in.", 2);
    return;
  }
  if (PropsIn(doc_->shot()) >= kMostSceneProps) {
    Notify(TooMany(), 2);
    return;
  }
  float place[3];
  bool grounded = false;
  if (!PlaceAt(view, monitor_.w / monitor_.h, 0.5f, 0.62f, GuessedGround(view), place, &grounded)) {
    Notify("There is no ground in the middle of the picture to put it on.", 2);
    return;
  }
  const Item& source = props_.copied.front();
  const float offset[3] = {place[0] - source.position[0], place[1] - source.position[1], place[2] - source.position[2]};
  Item copy = CopyOfProp(source, offset);
  copy.name = FreePropName(doc_->shot(), PropTitle(source.kit));
  const std::string name = copy.name;
  TakeProp(doc_->AddCopy(std::move(copy), "Paste prop", {}, false));
  Notify(name + " is pasted in the middle of the picture.", 1);
}

bool DirectorUi::PutPropOnTheGround(int item_id) {
  const Item* item = PropItem(item_id);
  if (!item) {
    Notify("No prop to put on the ground.");
    return false;
  }
  host_->PropInHand(item_id);   // its own top is no ground
  float floor = 0;
  if (!FloorUnder(item->position, &floor)) {
    Notify("There is no ground under " + item->name + ".", 2);
    return false;
  }
  const float place[3] = {item->position[0], floor, item->position[2]};
  MoveProp(item_id, place, "Put prop on the ground", "");
  doc_->EndGesture();
  return true;
}

void DirectorUi::TogglePropTurning() {
  const Item* item = PropItem(ShownProp());
  if (!item) return;
  if (!settings_.turn_follows_mouse) {
    turning_ = !turning_;
    Notify(turning_ ? "Turning: drag " + item->name + " sideways to turn it. R moves it again."
                    : "Moving: drag " + item->name + " to move it.");
    return;
  }
  if (props_.following) {
    EndPropFollowing(true);
    return;
  }
  if (props_.placing) {
    Notify("Click to put " + item->name + " down first; then R turns it.");
    return;
  }
  props_.following = item->id;
  props_.moved = false;
  props_.dragged = 0;
  props_.drag_degrees = item->heading;
  props_.drag_x = props_.follow_last_x = ImGui::GetIO().MousePos.x;
}

void DirectorUi::EndPropFollowing(bool keep) {
  if (!props_.following) return;
  const int id = props_.following;
  props_.following = 0;
  if (!props_.moved) return;
  props_.moved = false;
  if (keep) {
    doc_->EndGesture();
    return;
  }
  doc_->AbandonGesture(kTurnGesture);
  // Another edit in between has kept a part of the turn: that is turned back too.
  const Item* item = PropItem(id);
  if (item && std::fabs(std::remainder(item->heading - props_.drag_degrees, 360.0f)) > 0.001f) {
    TurnProp(id, props_.drag_degrees, "Turn prop", "");
    doc_->EndGesture();
  }
}

// --- the outliner and the page -----------------------------------------------------------------------

void DirectorUi::DrawPropList(ImDrawList* list, float width) {
  props_.rows.clear();
  const Shot& shot = doc_->shot();
  const int props = PropsIn(shot);
  const int placed_blasts = static_cast<int>(std::count_if(shot.blasts.begin(), shot.blasts.end(), PlacedBlast));
  const int fx_count = static_cast<int>(shot.effects.size()) + placed_blasts;
  if (!host_->CanProp() && !host_->CanBlowUp() && props == 0 && fx_count == 0) return;
  ImGui::Dummy(ImVec2(width, px(8)));
  {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    EtchH(list, at.x + px(14), at.x + width - px(14), at.y);
  }
  std::string count;
  if (props == 0 && fx_count == 0) count = "None";
  else if (props > 0 && fx_count == 0) count = props == 1 ? "1 prop" : std::to_string(props) + " props";
  else if (props == 0 && fx_count > 0) count = std::to_string(fx_count) + " FX";
  else count = std::to_string(props) + "p, " + std::to_string(fx_count) + " FX";
  if (FoldHeader("Props & FX", &props_.list_open, count, host_->CanProp(),
                 props_.picker_open ? "Close the prop picker" : "Add a prop: any object of the game")) {
    if (props_.picker_open) ClosePropPicker();
    else OpenPropPicker();
  }
  if (!props_.list_open) return;
  int remove = 0, framed = 0;
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Prop) continue;
    const FilmPropNow now = host_->FilmProp(item.id);
    const bool missing = !item.hidden && !now.there && !now.making && !now.why.empty();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float height = px(42);
    props_.rows[item.id] = Rect{at.x, at.y, width, height};
    if (record_boxes_) boxes_["prop-row:" + std::to_string(item.id)] = props_.rows[item.id];
    ImGui::PushID(item.id);
    if (ImGui::InvisibleButton("##prop", ImVec2(width, height))) TakeProp(item.id);
    ImGui::SetItemAllowOverlap();
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) framed = item.id;
    const bool hovered = ImGui::IsMouseHoveringRect(at, ImVec2(at.x + width, at.y + height));
    const bool current = page_ == Page::Prop && item.id == ShownProp();
    RowPlate(list, ImVec2(at.x + px(6), at.y + px(1)), ImVec2(at.x + width - px(6), at.y + height - px(1)), current, hovered);
    TapeStrip(list, ImVec2(at.x + px(14), at.y + px(10)), ImVec2(at.x + px(19), at.y + height - px(10)), Tape(item.tape),
              px(1.5f));
    DrawIcon(list, Icon::Prop, ImVec2(at.x + px(36), at.y + height * 0.5f), px(17),
             item.hidden || missing ? color::kTextFaint : current ? color::Accent() : color::kTextDim);
    const float text_x = at.x + px(54);
    const float room = width - (text_x - at.x) - (hovered ? px(64) : px(14));
    DrawTextFit(list, fonts_.body, ImVec2(text_x, at.y + px(5)), room,
                item.hidden || missing ? color::kTextFaint : current ? color::kText : Hex(0xD0D0D0), item.name);
    const std::string caption = item.hidden ? "Hidden" : missing ? "Not made" : now.making ? "Being made" : item.kit;
    DrawTextFit(list, fonts_.caption, ImVec2(text_x, at.y + px(7) + fonts_.body->FontSize), room, color::kTextFaint, caption);
    if (hovered) {
      const float top = at.y + std::round((height - px(24)) * 0.5f);
      if (IconButton("hide", item.hidden ? Icon::EyeOff : Icon::Eye, ImVec2(at.x + width - px(62), top), px(24),
                     (item.hidden ? "Show " : "Hide ") + item.name, {})) {
        const std::string label = item.hidden ? "Show prop" : "Hide prop";
        const bool hide = !item.hidden;
        const int id = item.id;
        if (Item* edit = doc_->EditItem(id, label)) edit->hidden = hide;
        ImGui::PopID();
        ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
        ImGui::Dummy(ImVec2(width, 0));
        break;   // the rows are drawn from the film as it was
      }
      const bool over_eye = ImGui::IsItemHovered();
      if (IconButton("remove", Icon::Close, ImVec2(at.x + width - px(36), top), px(24),
                     "Remove " + item.name + " from the film", {})) {
        remove = item.id;
      }
      if (!over_eye && !ImGui::IsItemHovered()) {
        Tooltip(item.name + ": click to show it, double-click to bring the camera to it", {});
      }
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
    ImGui::Dummy(ImVec2(width, 0));
  }

  // Placed Effects, Fireworks, Explosions & Lightning in the same Props & FX left sidebar list.
  const int fps = std::max(1, doc_->film().fps);
  int remove_fx_id = 0;
  int remove_blast_idx = -1;
  float frame_fx_pos[3] = {};
  bool frame_fx = false;
  for (const WorldEffect& fx : shot.effects) {
    const EffectPreset* p = FindEffectPreset(fx.preset);
    const std::string title = p ? std::string(p->title) : fx.preset;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float height = px(42);
    ImGui::PushID(200000 + fx.id);
    if (ImGui::InvisibleButton("##fx", ImVec2(width, height))) {
      StopPlayback();
      doc_->SetPlayhead(fx.frame);
      world_effect_selected_ = fx.id;
      world_blast_picked_ = -1;
      world_cue_focus_ = true;
      page_ = Page::World;
      panels_.right = true;
    }
    ImGui::SetItemAllowOverlap();
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && fx.attach_item == 0) {
      for (int c = 0; c < 3; ++c) frame_fx_pos[c] = fx.at[c];
      frame_fx = true;
    }
    const bool hovered = ImGui::IsMouseHoveringRect(at, ImVec2(at.x + width, at.y + height));
    const bool current = world_effect_selected_ == fx.id;
    RowPlate(list, ImVec2(at.x + px(6), at.y + px(1)), ImVec2(at.x + width - px(6), at.y + height - px(1)), current, hovered);
    const uint32_t rgb = EffectCategoryColor(p ? p->category : EffectCategory::Fireworks);
    TapeStrip(list, ImVec2(at.x + px(14), at.y + px(10)), ImVec2(at.x + px(19), at.y + height - px(10)), Hex(rgb), px(1.5f));
    DrawIcon(list, Icon::Star, ImVec2(at.x + px(36), at.y + height * 0.5f), px(15), current ? color::Accent() : Hex(rgb));
    const float text_x = at.x + px(54);
    const float room = width - (text_x - at.x) - (hovered ? px(40) : px(14));
    DrawTextFit(list, fonts_.body, ImVec2(text_x, at.y + px(5)), room, current ? color::kText : Hex(0xD0D0D0), title);
    const std::string caption = "FX  " + FormatTimecode(fx.frame, fps);
    DrawTextFit(list, fonts_.caption, ImVec2(text_x, at.y + px(7) + fonts_.body->FontSize), room, color::kTextFaint, caption);
    if (hovered) {
      const float top = at.y + std::round((height - px(24)) * 0.5f);
      if (IconButton("remove", Icon::Close, ImVec2(at.x + width - px(36), top), px(24), "Remove " + title, {})) {
        remove_fx_id = fx.id;
      }
      if (!ImGui::IsItemHovered()) {
        Tooltip(title + ": click to select & drag in 3D, double-click to frame camera on it", {});
      }
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
    ImGui::Dummy(ImVec2(width, 0));
  }
  for (size_t i = 0; i < shot.blasts.size(); ++i) {
    const WorldBlast& one = shot.blasts[i];
    if (!PlacedBlast(one)) continue;
    const std::string title = one.kind == kLightningBlast ? "Lightning" : one.kind == 53 ? "Flashbang" : "Explosion";
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float height = px(42);
    ImGui::PushID(300000 + static_cast<int>(i));
    if (ImGui::InvisibleButton("##blast", ImVec2(width, height))) {
      StopPlayback();
      doc_->SetPlayhead(one.frame);
      world_blast_picked_ = static_cast<int>(i);
      world_effect_selected_ = 0;
      world_cue_focus_ = true;
      page_ = Page::World;
      panels_.right = true;
    }
    ImGui::SetItemAllowOverlap();
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
      for (int c = 0; c < 3; ++c) frame_fx_pos[c] = one.at[c];
      frame_fx = true;
    }
    const bool hovered = ImGui::IsMouseHoveringRect(at, ImVec2(at.x + width, at.y + height));
    const bool current = world_blast_picked_ == static_cast<int>(i);
    RowPlate(list, ImVec2(at.x + px(6), at.y + px(1)), ImVec2(at.x + width - px(6), at.y + height - px(1)), current, hovered);
    const ImU32 tint = one.kind == kLightningBlast ? Hex(0x9CD2FF) : Hex(0xF28C28);
    TapeStrip(list, ImVec2(at.x + px(14), at.y + px(10)), ImVec2(at.x + px(19), at.y + height - px(10)), tint, px(1.5f));
    DrawIcon(list, Icon::Star, ImVec2(at.x + px(36), at.y + height * 0.5f), px(15), current ? color::Accent() : tint);
    const float text_x = at.x + px(54);
    const float room = width - (text_x - at.x) - (hovered ? px(40) : px(14));
    DrawTextFit(list, fonts_.body, ImVec2(text_x, at.y + px(5)), room, current ? color::kText : Hex(0xD0D0D0), title);
    const std::string caption = "FX  " + FormatTimecode(one.frame, fps);
    DrawTextFit(list, fonts_.caption, ImVec2(text_x, at.y + px(7) + fonts_.body->FontSize), room, color::kTextFaint, caption);
    if (hovered) {
      const float top = at.y + std::round((height - px(24)) * 0.5f);
      if (IconButton("remove", Icon::Close, ImVec2(at.x + width - px(36), top), px(24), "Remove " + title, {})) {
        remove_blast_idx = static_cast<int>(i);
      }
      if (!ImGui::IsItemHovered()) {
        Tooltip(title + ": click to select & drag in 3D, double-click to frame camera on it", {});
      }
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
    ImGui::Dummy(ImVec2(width, 0));
  }

  if (props == 0 && fx_count == 0) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, at.x + px(14), at.y + px(2), width - px(28),
         "No props or FX yet. Click + to add a prop, or add effects in World.");
    ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y));
  }
  if (const Item* item = PropItem(framed)) {
    const PropBox box = BoxOfProp(*item);
    const float middle[3] = {item->position[0], item->position[1] + (box.high[2] - box.low[2]) * 0.5f, item->position[2]};
    if (!host_->FramePoint(middle, std::clamp(LongestSide(box) * 2.5f, 2.0f, 60.0f))) {
      Notify("The camera cannot be brought to " + item->name + " now.", 2);
    }
  }
  if (frame_fx) host_->FramePoint(frame_fx_pos, 6.0f);
  if (remove) RemoveProp(remove);
  if (remove_fx_id > 0) {
    std::vector<WorldEffect> now = doc_->shot().effects;
    if (RemoveEffect(&now, remove_fx_id)) {
      doc_->EditShot("Remove effect")->effects = std::move(now);
      doc_->EndGesture();
      if (world_effect_selected_ == remove_fx_id) world_effect_selected_ = 0;
    }
  }
  if (remove_blast_idx >= 0 && remove_blast_idx < static_cast<int>(doc_->shot().blasts.size())) {
    std::vector<WorldBlast> now = doc_->shot().blasts;
    now.erase(now.begin() + static_cast<std::ptrdiff_t>(remove_blast_idx));
    doc_->EditShot("Remove explosion")->blasts = std::move(now);
    doc_->EndGesture();
    if (world_blast_picked_ == remove_blast_idx) world_blast_picked_ = -1;
  }
}

bool DirectorUi::PropField(const char* id, const char* name, ImU32 colour, float* value, float step, const char* format,
                           ImVec2 min, float width, const char* tip, bool* done) {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float height = px(28);
  Recessed(list, min, ImVec2(min.x + width, min.y + height), px(5), color::kInset);
  PushWellField();
  ImGui::SetCursorScreenPos(min);
  ImGui::SetNextItemWidth(width);
  // Its name at the left and its value at the right, so that they do not meet in a narrow panel.
  const bool typing = ImGui::GetActiveID() == ImGui::GetID(id) && ImGui::GetIO().WantTextInput;
  if (!typing) ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));
  const bool changed = ImGui::DragFloat(id, value, step, 0.0f, 0.0f, format);
  if (!typing) ImGui::PopStyleColor();
  if (ImGui::IsItemDeactivatedAfterEdit()) *done = true;
  if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) Tooltip(tip, {});
  if (!typing) {
    const std::string shown = Format(format, *value);
    list->AddText(fonts_.caption, fonts_.caption->FontSize,
                  ImVec2(min.x + px(7), min.y + std::round((height - fonts_.caption->FontSize) * 0.5f)), colour, name);
    list->AddText(fonts_.body, fonts_.body->FontSize,
                  ImVec2(min.x + width - px(7) - TextWidth(fonts_.body, shown),
                         min.y + std::round((height - fonts_.body->FontSize) * 0.5f)),
                  color::kText, shown.c_str());
  }
  PopWellField();
  if (record_boxes_) boxes_[std::string("prop:") + name] = Rect{min.x, min.y, width, height};
  return changed;
}

void DirectorUi::DrawPropPage() {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float gap = px(6);
  const auto button = [&](const char* id, const char* label, ImVec2 min, float width, const char* tip) {
    if (record_boxes_) boxes_[std::string("prop:") + label] = Rect{min.x, min.y, width, px(30)};
    return TextButton(id, label, min, ImVec2(min.x + width, min.y + px(30)), tip);
  };
  const Item* chosen = PropItem(ShownProp());
  if (!chosen) {
    if (host_->CanProp()) {
      Note(fonts_.caption, at.x, at.y, row_width_,
           "Add props or effects and drag them directly in the 3D viewport like objects.");
      const ImVec2 min(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y + px(8));
      if (button("##add-prop", props_.picker_open ? "Close prop picker" : "Add a prop", min, row_width_,
                 "An object of the game, put where you click")) {
        if (props_.picker_open) ClosePropPicker();
        else OpenPropPicker();
      }
      ImGui::SetCursorScreenPos(ImVec2(min.x, min.y + px(38)));
      ImGui::Dummy(ImVec2(row_width_, 0));
    }
    return;
  }
  const Item item = *chosen;   // the edits below change the film it lies in
  const FilmPropNow now = host_->FilmProp(item.id);

  TapeStrip(list, ImVec2(at.x, at.y + px(4)), ImVec2(at.x + px(5), at.y + px(46)), Tape(item.tape), px(1.5f));
  {
    ImGui::PushFont(fonts_.title);
    std::string typed = item.name;
    if (TitleField("##prop-name", &typed, ImVec2(at.x + px(12), at.y + px(1)), row_width_ - px(12), px(30), px(6), px(5)) &&
        !typed.empty()) {
      if (Item* edit = doc_->EditItem(item.id, "Rename " + item.name, "name")) edit->name = typed;
    }
    if (ImGui::IsItemDeactivated()) doc_->EndGesture();
    ImGui::PopFont();
  }
  std::string caption = item.kit;
  if (item.hidden) caption += ", hidden";
  else if (now.making) caption += ", being made";
  else if (!now.there && !now.why.empty()) caption += ", not made";
  DrawTextFit(list, fonts_.caption, ImVec2(at.x + px(18), at.y + px(32)), row_width_ - px(18), color::kTextFaint, caption);
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(52)));
  ImGui::Dummy(ImVec2(row_width_, 0));

  bool visible = !item.hidden;
  if (ToggleField("Visible", &visible)) {
    if (Item* edit = doc_->EditItem(item.id, visible ? "Show prop" : "Hide prop")) edit->hidden = !visible;
  }
  if (record_boxes_) boxes_["prop:visible"] = field_box_;
  bool solid = item.solid;
  if (ToggleField("Collision", &solid)) {
    if (Item* edit = doc_->EditItem(item.id, solid ? "Collision on" : "Collision off")) edit->solid = solid;
  }
  if (record_boxes_) boxes_["prop:collision"] = field_box_;
  if (ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y), ImVec2(field_box_.right(), field_box_.bottom()))) {
    Tooltip("On: people and vehicles stand on it and run into it. Off: they go through it", {});
  }

  // Not made: why, and once more.
  if (!item.hidden && !now.there && !now.making && !now.why.empty()) {
    const ImVec2 note_at = ImGui::GetCursorScreenPos();
    const std::string why = "The game did not make it: " + now.why + ".";
    Note(fonts_.caption, note_at.x, note_at.y + px(4), row_width_, why.c_str(), Hex(0xE39065));
    const ImVec2 min(note_at.x, ImGui::GetCursorScreenPos().y + px(6));
    if (button("##again", "Try again", min, row_width_, "Ask the game for it once more")) {
      host_->AskForPropAgain(item.id);
    }
    ImGui::SetCursorScreenPos(ImVec2(min.x, min.y + px(36)));
    ImGui::Dummy(ImVec2(row_width_, 0));
  }

  Section("Place", false);
  const bool has_tkeys = !item.transform_keys.empty();
  {
    const ImVec2 note_at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, note_at.x, note_at.y, row_width_,
         has_tkeys ? "Click any diamond to key or unkey an axis at the playhead (right-click for options)."
                   : "Drag it in the picture to move it; R turns it with the mouse. Click a diamond to key an axis.");
    ImGui::Dummy(ImVec2(row_width_, px(6)));
  }
  const std::string gesture = "prop-" + std::to_string(item.id);
  const ImVec2 fields = ImGui::GetCursorScreenPos();
  DrawTransformFields(item, true, false, gesture.c_str());
  const float tilt = item.tilt[0], lean = item.tilt[1];

  const float half = std::floor((row_width_ - gap) / 2);
  const float buttons = ImGui::GetCursorScreenPos().y + px(4);
  const float right = fields.x + half + gap;
  if (button("##ground", "On the ground", ImVec2(fields.x, buttons), half, "Stand it on what is under it")) {
    PutPropOnTheGround(item.id);
  }
  // An LED wall that lies as the game has it stands with a tilt.
  const PropStand stand = PropStandOf(item.kit);
  if (button("##level", "Upright", ImVec2(right, buttons), half, "Take its tilt and its lean away") && (tilt != stand.tilt || lean != stand.lean)) {
    if (Item* edit = doc_->EditItem(item.id, "Stand prop upright")) {
      edit->tilt[0] = stand.tilt;
      edit->tilt[1] = stand.lean;
    }
  }
  if (button("##duplicate", "Duplicate", ImVec2(fields.x, buttons + px(36)), half, "A copy of it, beside it (Ctrl+D)")) {
    DuplicateProp();
  }
  if (button("##model", "Change model", ImVec2(right, buttons + px(36)), half, "Another object in its place")) {
    OpenPropPicker(item.id);
  }
  ImGui::SetCursorScreenPos(ImVec2(fields.x, buttons + px(74)));
  ImGui::Dummy(ImVec2(row_width_, 0));

  if (now.has_screen || !item.screen_movie.empty() || std::fabs(item.screen_brightness - 1.0f) > 1e-3f) DrawPropScreen(item, now);
}

// The video on a prop's screen and how bright it is: only on the page of a prop with a screen, or with one of them set.
void DirectorUi::DrawPropScreen(const Item& item, const FilmPropNow& now) {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float gap = px(6), field_h = px(28);
  Section("Screen video", false);

  // The folder is looked at as the list is opened, and made then, so that it is there to put files in.
  ImGui::PushID("prop-movie");
  const bool open = ImGui::IsPopupOpen("##dropdown-list");   // DropdownField's
  ImGui::PopID();
  if (open && !props_.movies_open) {
    props_.custom_movies.clear();
    props_.movie_cache_valid = false;
    const std::string own = host_->OwnFolder();
    RunWork([&] {
      std::error_code ignored;
      if (!own.empty()) std::filesystem::create_directories(std::filesystem::u8path(own) / kScreensFolder, ignored);
    });
    for (const std::string& name : ScreenVideosIn(own)) {
      std::string normalized;
      if (ScreenMovieFromText("file:" + name, &normalized)) props_.custom_movies.push_back(normalized);
    }
  }
  props_.movies_open = open;

  if (!props_.movie_cache_valid) {
    const auto& presets = ScreenMoviePresets();
    props_.movie_keys_cache.clear();
    props_.movie_options_cache.clear();
    props_.movie_keys_cache.reserve(1 + props_.custom_movies.size() + presets.size());
    props_.movie_options_cache.reserve(2 + props_.custom_movies.size() + presets.size());
    props_.movie_keys_cache.emplace_back("");
    props_.movie_options_cache.push_back({0, "Off", ""});
    const auto add = [&](const std::string& key, const std::string& title, const char* detail) {
      const int index = static_cast<int>(props_.movie_keys_cache.size());
      props_.movie_keys_cache.push_back(key);
      props_.movie_options_cache.push_back({index, title, detail});
    };
    for (const std::string& key : props_.custom_movies) add(key, ScreenMovieTitle(key), "Your file");
    for (const ScreenMoviePreset& preset : presets) add(preset.key, preset.title, preset.detail);
    props_.movie_cache_valid = true;
    props_.movie_cache_unknown.clear();
  }
  int current = item.screen_movie.empty() ? 0 : -1;
  if (current < 0) {
    for (size_t i = 1; i < props_.movie_keys_cache.size(); ++i) {
      if (props_.movie_keys_cache[i] == item.screen_movie) {
        current = static_cast<int>(i);
        break;
      }
    }
  }
  const size_t base_count = props_.movie_keys_cache.size();
  if (current == -1) {
    if (props_.movie_options_cache.size() == base_count) {
      props_.movie_options_cache.push_back({-1, ScreenMovieTitle(item.screen_movie), ""});
      props_.movie_cache_unknown = item.screen_movie;
    } else if (props_.movie_cache_unknown != item.screen_movie) {
      props_.movie_options_cache.back().label = ScreenMovieTitle(item.screen_movie);
      props_.movie_cache_unknown = item.screen_movie;
    }
  } else if (props_.movie_options_cache.size() > base_count) {
    props_.movie_options_cache.resize(base_count);
    props_.movie_cache_unknown.clear();
  }
  int picked = current;
  if (DropdownField("prop-movie", "Video", props_.movie_options_cache, current,
                    "One of the game's videos, or a .bk2 file from Documents\\GTA6 Director\\Screens", &picked) &&
      picked != current && picked >= 0 && static_cast<size_t>(picked) < props_.movie_keys_cache.size()) {
    const std::string& key = props_.movie_keys_cache[static_cast<size_t>(picked)];
    if (Item* edit = doc_->EditItem(item.id, key.empty() ? "Screen video off" : "Screen video")) edit->screen_movie = key;
  }
  if (record_boxes_) boxes_["prop:video"] = field_box_;

  // One that is not in the list, by its name.
  const ImGuiID field_id = ImGui::GetID("##prop-movie-custom");
  if (ImGui::GetActiveID() != field_id && (props_.movie_for_item != item.id || props_.movie_for_value != item.screen_movie)) {
    props_.movie_for_item = item.id;
    props_.movie_for_value = item.screen_movie;
    const std::string shown = IsCustomScreenMovie(item.screen_movie) ? CustomScreenMovieFile(item.screen_movie) : item.screen_movie;
    std::snprintf(props_.movie_text, sizeof(props_.movie_text), "%s", shown.c_str());
  }
  const ImVec2 row_at = ImGui::GetCursorScreenPos();
  const float field_w = row_width_ - px(52) - gap;
  Recessed(list, row_at, ImVec2(row_at.x + field_w, row_at.y + field_h), px(5), color::kInset);
  FocusRim(list, row_at, ImVec2(row_at.x + field_w, row_at.y + field_h), px(5));
  if (props_.movie_text[0] == 0) {
    list->AddText(fonts_.caption, fonts_.caption->FontSize,
                  ImVec2(row_at.x + px(8), row_at.y + std::round((field_h - fonts_.caption->FontSize) * 0.5f)),
                  color::kTextFaint, "Or type its name");
  }
  ImGui::SetCursorScreenPos(row_at);
  PushWellStyle(px(8), field_h);
  ImGui::SetNextItemWidth(field_w);
  const bool submitted = ImGui::InputText("##prop-movie-custom", props_.movie_text, sizeof(props_.movie_text),
                                          ImGuiInputTextFlags_EnterReturnsTrue);
  PopWellStyle();
  if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) {
    Tooltip("The name of a .bk2 file in the Screens folder, or the game's name of a video", {});
  }
  const bool clicked_set = TextButton("##prop-movie-set", "Set", ImVec2(row_at.x + field_w + gap, row_at.y),
                                      ImVec2(row_at.x + row_width_, row_at.y + field_h), "Play it. Without a name the video is off");
  if (submitted || clicked_set) {
    const std::string typed = props_.movie_text;
    std::string normalized, error;
    const bool off = typed.find_first_not_of(" \t") == std::string::npos || typed == "off";
    if (!off && !ScreenMovieFromText(typed, &normalized, &error)) {
      Notify(error, 2);
    } else if (normalized == item.screen_movie) {
      if (!off) host_->AskForPropAgain(item.id);
    } else if (Item* edit = doc_->EditItem(item.id, off ? "Screen video off" : "Screen video")) {
      edit->screen_movie = normalized;
    }
  }
  ImGui::SetCursorScreenPos(ImVec2(row_at.x, row_at.y + field_h + px(6)));
  ImGui::Dummy(ImVec2(row_width_, 0));

  const ImVec2 bright_at = ImGui::GetCursorScreenPos();
  float brightness = ClampScreenBrightness(item.screen_brightness);
  bool done = false;
  const float bright_w = std::floor((row_width_ - gap * 2) / 3) * 2 + gap;
  if (PropField("##prop-brightness", "Brightness", color::kTextFaint, &brightness, 0.25f, "%.1fx", bright_at, bright_w,
                "How bright the video is, on every screen of this model. Turn it up in daylight. Drag sideways, or "
                "double-click to type",
                &done)) {
    if (Item* edit = doc_->EditItem(item.id, "Screen brightness", "prop-" + std::to_string(item.id))) {
      edit->screen_brightness = ClampScreenBrightness(brightness);
    }
  }
  if (TextButton("##prop-brightness-reset", "1x", ImVec2(bright_at.x + bright_w + gap, bright_at.y),
                 ImVec2(bright_at.x + row_width_, bright_at.y + field_h), "Back to normal") &&
      std::fabs(brightness - 1.0f) > 1e-3f) {
    if (Item* edit = doc_->EditItem(item.id, "Reset screen brightness")) edit->screen_brightness = 1.0f;
  }
  if (done) doc_->EndGesture();
  ImGui::SetCursorScreenPos(ImVec2(bright_at.x, bright_at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));

  if (!now.there || item.screen_movie.empty()) return;
  const ImVec2 note_at = ImGui::GetCursorScreenPos();
  if (now.movie_why.empty()) {
    Note(fonts_.caption, note_at.x, note_at.y, row_width_, now.movie_playing ? "Playing" : "Loading the video", color::kTextFaint);
    return;
  }
  Note(fonts_.caption, note_at.x, note_at.y, row_width_, now.movie_why.c_str(), Hex(0xE39065));
  if (!now.has_screen) return;
  const ImVec2 min(note_at.x, ImGui::GetCursorScreenPos().y + px(6));
  if (record_boxes_) boxes_["prop:video-again"] = Rect{min.x, min.y, row_width_, px(30)};
  if (TextButton("##video-again", "Try again", min, ImVec2(min.x + row_width_, min.y + px(30)), "Load the video once more")) {
    host_->AskForPropAgain(item.id);
  }
  ImGui::SetCursorScreenPos(ImVec2(min.x, min.y + px(36)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

// --- the picture ---------------------------------------------------------------------------------------

void DirectorUi::MarkProp(ImDrawList* list, const CameraView& view, int item, const PictureStand& stand,
                          const float corners[8][3], bool lit) {
  constexpr float kLong = 1.2f, kHangs = 0.15f;   // metres
  // The ground it covers in its own axes, however it is tipped, under its lowest corner.
  const float h = stand.heading, s = std::sin(h), c = std::cos(h);
  float low[2] = {1e9f, 1e9f}, high[2] = {-1e9f, -1e9f}, foot = 1e9f;
  for (int i = 0; i < 8; ++i) {
    const float x = corners[i][0] - stand.place[0], z = corners[i][2] - stand.place[2];
    const float at[2] = {c * x - s * z, -s * x - c * z};
    for (int k = 0; k < 2; ++k) {
      low[k] = std::min(low[k], at[k]);
      high[k] = std::max(high[k], at[k]);
    }
    foot = std::min(foot, corners[i][1]);
  }
  const float x = (low[0] + high[0]) / 2, y = (low[1] + high[1]) / 2, wide = high[0] - low[0], deep = high[1] - low[1];
  const float middle[3] = {stand.place[0] + c * x - s * y, foot, stand.place[2] - s * x - c * y};
  GroundMark* mark = LayMark(item, BoxMark(middle, wide, deep, h), lit ? MarkState::Picked : MarkState::Quiet);
  mark->open = std::max(wide, deep) > kLong;
  mark->arrow = lit;
  const GroundThere ground = LayOnGround(item, mark, true);
  if (!lit || !ground.known || ground.found) return;
  // In the air: a thin line down to where it is over the ground. Looked for from under it.
  constexpr float kUnderFoot = 0.65f;
  const float below[3] = {middle[0], foot - kUnderFoot, middle[2]};
  GroundMark spot = RingMark(below, std::clamp(std::min(wide, deep) * 0.3f, 0.06f, 0.3f), h);
  spot.arrow = false;
  if (!LayOnGround(-item, &spot).found || foot - spot.middle[1] < kHangs) return;
  LayMark(0, spot, MarkState::Hovered);
  float uv[4];
  if (!PictureSegment(view, monitor_.w / monitor_.h, middle, spot.middle, uv)) return;
  list->AddLine(ImVec2(monitor_.x + uv[0] * monitor_.w, monitor_.y + uv[1] * monitor_.h),
                ImVec2(monitor_.x + uv[2] * monitor_.w, monitor_.y + uv[3] * monitor_.h), WithAlpha(color::Accent(), 130), 1.25f * s_);
}

DirectorUi::PropPointed DirectorUi::PropUnder(const CameraView& view, float aspect, float u, float v) {
  float origin[3], direction[3];
  RayThrough(view, aspect, u, v, origin, direction);
  const bool on_page = page_ == Page::Prop && panels_.right;
  PropPointed under;
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Prop || item.hidden || item.id == props_.placing) continue;
    const PropBox box = BoxOfProp(item);
    const bool large = LongestSide(box) > kLarge;
    if (large && !on_page) continue;
    const PictureStand stand = ThingInPicture(item, item.id == props_.dragged || item.id == props_.following);
    const float away = std::hypot(stand.place[0] - origin[0], stand.place[1] - origin[1], stand.place[2] - origin[2]);
    // Zero: the camera is inside it, and every click would take it.
    const float hit = PropHit(box, stand.place, stand.heading * 180.0f / kPi, stand.tilt, origin, direction,
                              std::max(0.03f, away * 0.008f));
    if (hit > 0 && (under.id == 0 || hit < under.along)) under = {item.id, hit, large};
  }
  return under;
}

bool DirectorUi::PropsInPicture(ImDrawList* list, const CameraView& view, float aspect, float u, float v, bool hovered,
                                bool flying, bool blocked, const PropPointed& pointed) {
  const int under = pointed.id;
  // One that an undo took out of the film is no longer carried, dragged or turned.
  if (props_.placing && !PropItem(props_.placing)) {
    props_.placing = 0;
    doc_->AbandonGesture(kPlaceGesture);
  }
  if (props_.dragged && !PropItem(props_.dragged)) {
    props_.dragged = 0;
    doc_->AbandonGesture(kDragGesture);
  }
  if (props_.following && (!PropItem(props_.following) || ShownProp() != props_.following)) EndPropFollowing(true);
  host_->PropInHand(props_.placing ? props_.placing : props_.dragged ? props_.dragged : props_.following);

  const auto at = [&](const float world[3], ImVec2* out) {
    float pu = 0, pv = 0;
    if (!PictureOf(view, aspect, world, &pu, &pv)) return false;
    *out = ImVec2(monitor_.x + pu * monitor_.w, monitor_.y + pv * monitor_.h);
    return true;
  };
  float origin[3], direction[3];
  RayThrough(view, aspect, u, v, origin, direction);
  const bool on_page = page_ == Page::Prop && panels_.right;
  const int shown = on_page ? ShownProp() : 0;
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Prop || item.hidden) continue;
    const PropBox box = BoxOfProp(item);
    float corners[8][3];
    // Where it is in the picture on the screen; one the pointer has, where that puts it.
    const PictureStand stand = ThingInPicture(item, item.id == props_.placing || item.id == props_.dragged || item.id == props_.following);
    const float degrees = stand.heading * 180.0f / kPi;
    PropCorners(box, stand.place, degrees, stand.tilt, corners);
    const bool lit = item.id == shown || item.id == props_.placing || item.id == props_.dragged;
    MarkProp(list, view, item.id, stand, corners, lit);
    float middle[3] = {}, top[3] = {};
    for (int axis = 0; axis < 3; ++axis) {
      for (int i = 0; i < 4; ++i) {
        middle[axis] += corners[i][axis] / 8 + corners[i + 4][axis] / 8;
        top[axis] += corners[i + 4][axis] / 4;
      }
    }
    if (record_boxes_) {
      if (ImVec2 point; at(middle, &point)) {
        boxes_["prop:" + std::to_string(item.id)] = Rect{point.x - px(3), point.y - px(3), px(6), px(6)};
      }
    }
    if (lit) {
      if (ImVec2 point; at(top, &point)) NameChip(list, item.id, ImVec2(point.x, point.y - px(8)), item.name);
    }
  }

  if (under && !blocked && !props_.placing && !props_.following && mark_under_ == 0) mark_under_ = under;

  const auto chip = [&](const std::string& text) {
    const float width = TextWidth(fonts_.caption, text) + px(14);
    const ImVec2 min(monitor_.x + px(10), monitor_.y + monitor_.h - fonts_.caption->FontSize - px(18));
    Glass(list, min, ImVec2(min.x + width, min.y + fonts_.caption->FontSize + px(8)), px(4), 200);
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(min.x + px(7), min.y + px(4)), color::Accent(), text.c_str());
  };

  if (props_.placing) {
    const std::string name = PropItem(props_.placing)->name;
    float place[3];
    bool grounded = false;
    const bool on = !blocked && hovered && !flying && PlaceAt(view, aspect, u, v, GuessedGround(view), place, &grounded);
    if (on) {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      MoveProp(props_.placing, place, "Add prop", kPlaceGesture);
      if (ImGui::IsItemActivated()) EndPlacingProp(true);
    }
    if (props_.placing) {
      chip(name + (on || !hovered ? ": click to put it down (Esc gives up)" : ": point at the ground (Esc gives up)"));
    }
    return true;
  }

  const ImGuiIO& io = ImGui::GetIO();
  if (props_.following) {
    if (flying) {
      props_.drag_x += io.MousePos.x - props_.follow_last_x;   // flying turns the camera, not it
    } else if (io.MousePos.x != props_.drag_x || props_.moved) {
      TurnProp(props_.following, props_.drag_degrees - (io.MousePos.x - props_.drag_x) / s_ * 0.5f, "Turn prop", kTurnGesture);
      props_.moved = true;
    }
    props_.follow_last_x = io.MousePos.x;
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    chip("Turning with the mouse (R or a click keeps it, Esc puts it back)");
    if (hovered && !flying && ImGui::IsItemActivated()) {
      EndPropFollowing(true);
      return true;
    }
    return false;
  }

  bool took = false;
  // Taken near its foot, a prop goes onto whatever the pointer is over; taken higher up, it goes along the floor under the
  // pointer's place on it.
  const auto ground_at = [&](float out[3]) {
    if (props_.drag_low) {
      bool grounded = false;
      if (PlaceAt(view, aspect, u, v, props_.drag_height, out, &grounded)) return true;
    }
    return GroundAt(view, aspect, u, v, props_.drag_height, kFarthest, out);
  };
  if (ImGui::IsItemActivated() && !flying && !blocked && under) {
    const Item* item = PropItem(under);
    TakeProp(under);
    if (!io.KeyCtrl) picks_.clear();
    took = true;
    host_->PropInHand(under);
    props_.dragged = under;
    props_.moved = false;
    props_.drag_x = io.MousePos.x;
    props_.drag_degrees = item->heading;
    for (int i = 0; i < 3; ++i) props_.drag_from[i] = item->position[i];
    props_.drag_over = 0;
    props_.drag_floor = PropOverGround(item->position, &props_.drag_over);
    const float height = origin[1] + direction[1] * pointed.along;
    props_.drag_low = height - item->position[1] < kLowGrab;
    props_.drag_height = props_.drag_low ? item->position[1] - props_.drag_over : height;
    if (!ground_at(props_.drag_origin)) {
      for (int i = 0; i < 3; ++i) props_.drag_origin[i] = item->position[i];
    }
  }
  if (props_.dragged) {
    took = true;
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, px(3))) {
      if (turning_) {
        TurnProp(props_.dragged, props_.drag_degrees - (io.MousePos.x - props_.drag_x) / s_ * 0.5f, "Turn prop", kDragGesture);
        props_.moved = true;
      } else if (float now[3]; ground_at(now)) {
        const Item* item = PropItem(props_.dragged);
        float to[3] = {props_.drag_from[0] + now[0] - props_.drag_origin[0], item->position[1],
                       props_.drag_from[2] + now[2] - props_.drag_origin[2]};
        if (props_.drag_floor) {
          // As high over the floor there as it was over its own.
          const float foot[3] = {to[0], props_.drag_low ? now[1] : item->position[1] - props_.drag_over, to[2]};
          float floor = 0;
          if (FloorUnder(foot, &floor)) to[1] = floor + props_.drag_over;
        }
        MoveProp(props_.dragged, to, "Move prop", kDragGesture);
        props_.moved = true;
      }
    }
    if (!ImGui::IsItemActive()) {
      if (props_.moved) doc_->EndGesture();
      props_.dragged = 0;
      props_.moved = false;
    }
    ImGui::SetMouseCursor(turning_ ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeAll);
  } else if (under && !blocked && !dragging_ && (mark_under_ == 0 || mark_under_ == under)) {
    ImGui::SetMouseCursor(turning_ ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
    Tooltip(PropItem(under)->name + (turning_ ? ": drag sideways to turn it" : ": drag to move it, R turns it"), {});
  }
  return took;
}

}  // namespace gta6d::ui
