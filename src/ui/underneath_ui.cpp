// What an actor does under their clips (core/underneath.h): its lane below the actor's track, with the performance or the pose
// on a vehicle that goes on for the whole film, and the ways to put one there.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "core/anim_names.h"
#include "core/car_perch.h"
#include "core/performance.h"
#include "core/surroundings.h"
#include "core/underneath.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

const Item* ActorOf(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id && item.kind == ItemKind::Actor) return &item;
  }
  return nullptr;
}

constexpr char kUnderMenu[] = "##under-menu";

}  // namespace

void DirectorUi::PutUnder(int item_id, const std::string& path) {
  const Item* actor = ActorOf(*doc_, item_id);
  if (!actor) {
    Notify("Add an actor first: it goes under the actor's track.", 2);
    return;
  }
  if (!IsPerformancePath(path)) {
    Notify("Only a clip of Performances can go under a track.", 2);
    return;
  }
  const std::string name = actor->name;
  if (!PutUnderneath(doc_, item_id, path)) {
    Notify(TitleOf(path) + " is under " + name + "'s track already.");
    return;
  }
  NoteRecentClip(path);
  panels_.timeline = true;
  Notify(name + " does it for the whole film. What is on the track plays on the upper body over it.", 1);
}

// The performance on an actor's track taken off it and put underneath, in one step.
void DirectorUi::MoveClipUnder(int item_id, int index) {
  const Item* actor = ActorOf(*doc_, item_id);
  if (!actor || index < 0 || index >= static_cast<int>(actor->clips.size())) return;
  const std::string path = actor->clips[static_cast<size_t>(index)].label;
  if (Item* edit = doc_->EditItem(item_id, "Put it under " + actor->name + "'s track")) {
    edit->clips.erase(edit->clips.begin() + index);
    edit->under = path;
    LayGesturesOver(edit);
    clip_item_ = 0;
    clip_index_ = clip_last_ = -1;
    Notify(edit->name + " does it for the whole film. What is on the track plays on the upper body over it.", 1);
  }
}

// Why the clip `label` found no room on an actor's track at `frame`, and what to do about it.
std::string DirectorUi::NoRoomFor(const Item& actor, const std::string& label, int frame) {
  const int at = ClipAt(actor.clips, static_cast<double>(frame));
  std::string text = at >= 0 ? TitleOf(actor.clips[static_cast<size_t>(at)].label) + " is on " + actor.name + "'s track there. "
                             : "There is no room on " + actor.name + "'s track there. ";
  // No scene or cue goes underneath; but a car's own spot does what a lean on one would.
  const bool goes_under = IsPerformancePath(label);
  if (!goes_under && !(IsScenePath(label) && (SceneUseOf(label).kinds & SurroundBit(SurroundKind::Vehicle)))) {
    return text + "Go to a gap, or make the film longer.";
  }
  text += goes_under ? "Go to a gap, or drag it onto Underneath to play both at once." : "Go to a gap.";
  if (host_->CanPerch() && actor.perch == 0) {
    const std::vector<Item>& items = doc_->shot().items;
    if (std::any_of(items.begin(), items.end(), [](const Item& item) { return item.kind == ItemKind::Vehicle; })) {
      text += " To lean on a car under it: On a vehicle, on the Actor page.";
    }
  }
  return text;
}

void DirectorUi::UnderneathRow(ImDrawList* rows, int item_id, float left, float header, float width, float row, float lane_x, float lane_w,
                               float span) {
  const Item* actor = ActorOf(*doc_, item_id);
  if (!actor) return;
  const std::string what = UnderneathOf(doc_->shot(), *actor);
  // While a clip of the browser is on its way to the timeline, the browser's actor has the lane to drop it on.
  const ImGuiPayload* carried = ImGui::GetDragDropPayload();
  size_t index = 0;
  bool offered = false;
  if (carried && carried->IsDataType(kClipPayload) && carried->DataSize == static_cast<int>(sizeof(size_t))) {
    std::memcpy(&index, carried->Data, sizeof(index));
    offered = index < anims_.shown.size() && IsPerformancePath(anims_.shown[index].name);
  }
  const Item* for_whom = offered ? BrowserActor(nullptr) : nullptr;
  if (what.empty() && !(for_whom && for_whom->id == item_id)) return;

  const std::string tail = std::to_string(item_id);
  const std::string name = actor->name;
  const bool own = !actor->under.empty();
  const float height = std::round(row * 0.8f);
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float cy = std::round(at.y + height * 0.5f);
  std::string dropped;
  ImGui::PushID("under");
  ImGui::PushID(item_id);
  const bool head = ImGui::InvisibleButton("##head", ImVec2(header, height));
  const bool head_hovered = ImGui::IsItemHovered();
  const bool head_menu = ImGui::IsItemClicked(ImGuiMouseButton_Right);
  ImGui::SameLine(0, 0);
  const bool lane = ImGui::InvisibleButton("##lane", ImVec2(std::max(1.0f, width - header), height));
  const bool lane_hovered = ImGui::IsItemHovered();
  const bool lane_menu = ImGui::IsItemClicked(ImGuiMouseButton_Right);
  if (offered && ImGui::BeginDragDropTarget()) {
    if (ImGui::AcceptDragDropPayload(kClipPayload)) dropped = anims_.shown[index].name;
    ImGui::EndDragDropTarget();
  }
  if (head || lane) PickActor(item_id, false);
  const bool hovered = head_hovered || lane_hovered;

  const ImVec2 lane_min(left + header + Pixel(), at.y);
  const ImVec2 lane_max(left + width, at.y + height);
  rows->AddRectFilled(lane_min, lane_max, Hex(0x141414));
  HLine(rows, lane_min.x, lane_max.x, at.y + height - Pixel(), Hex(0x0B0B0B));
  DrawTextFit(rows, fonts_.caption, ImVec2(left + px(50), std::round(cy - fonts_.caption->FontSize * 0.5f)), header - px(60),
              hovered ? color::kText : color::kTextDim, "Underneath");
  boxes_["under-row:" + tail] = Rect{left, at.y, width, height};
  rows->PushClipRect(lane_min, lane_max, true);
  if (what.empty()) {
    rows->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(lane_min.x + px(16), std::round(cy - fonts_.caption->FontSize * 0.5f)),
                  color::kTextFaint, "Drop it here to play it under the track, for the whole film");
  } else {
    const ImVec2 min(std::round(lane_x), at.y + px(3));
    const ImVec2 max(std::round(lane_x + lane_w * static_cast<float>(doc_->shot().length) / std::max(1.0f, span)), at.y + height - px(4));
    const ImU32 tape = Tape(actor->tape);
    rows->AddRectFilled(min, max, Blend(Hex(0x1E1E1E), tape, hovered ? 0.36f : 0.24f), px(4));
    rows->AddRect(min, max, Hex(0x080808), px(4), 0, Pixel());
    boxes_["under:" + tail] = Rect{min.x, min.y, max.x - min.x, max.y - min.y};
    std::string said = own ? TitleOf(what) : what;
    if (!own) {
      if (const Item* vehicle = VehiclePerchedOn(doc_->shot(), *actor)) said += ", " + vehicle->name;
    }
    DrawTextFit(rows, fonts_.caption, ImVec2(min.x + px(7), std::round(cy - fonts_.caption->FontSize * 0.5f)), max.x - min.x - px(14),
                hovered ? color::kText : Hex(0xC8C8C8), said);
    if (hovered && !ImGui::IsPopupOpen(kUnderMenu)) {
      Tooltip(name + " does this for the whole film, under what is on the track. Right-click to take it away.", {});
    }
  }
  rows->PopClipRect();

  if ((head_menu || lane_menu) && !what.empty()) ImGui::OpenPopup(kUnderMenu);
  bool take_away = false;
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  const bool open = ImGui::BeginPopup(kUnderMenu);
  ImGui::PopStyleVar(2);
  if (open) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
    ImGui::PushFont(fonts_.body);
    take_away = MenuRow(own ? "Take it away" : "Off the vehicle");
    NoteBox("under-menu:off");
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::EndPopup();
  }
  ImGui::PopID();
  ImGui::PopID();

  // After the row is drawn: these change the document it lies in.
  if (!dropped.empty()) {
    PutUnder(item_id, dropped);
  } else if (take_away) {
    if (own ? PutUnderneath(doc_, item_id, std::string()) : PerchActor(doc_, item_id, 0, std::string())) {
      Notify(own ? "Nothing under " + name + "'s track now. Ctrl+Z brings it back."
                 : name + " is off the vehicle, on its mark. Ctrl+Z puts it back.", 1);
    }
  }
}

}  // namespace gta6d::ui
