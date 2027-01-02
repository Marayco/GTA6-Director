// A vehicle's Explode cues (core/vehicle_cue.h):
// the Vehicle page's Explosion section (a button that puts one at the playhead, and a row for each) and a
// burst on the vehicle's lane at each cue's frame.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "core/drive_plan.h"
#include "core/performance.h"
#include "core/vehicle_engine.h"
#include "core/timecode.h"
#include "core/timeline_snap.h"
#include "core/vehicle_cue.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {

namespace {

const Item* VehicleItemOf(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id && item.kind == ItemKind::Vehicle) return &item;
  }
  return nullptr;
}

constexpr ImU32 kBurst = IM_COL32(0xF2, 0x8C, 0x28, 0xFF);

}  // namespace

void DirectorUi::DrawCueSection(int item_id) {
  if (!host_->CanBlowUp()) return;
  const Item* found = VehicleItemOf(*doc_, item_id);
  if (!found) return;
  const Item vehicle = *found;   // a copy: the edits below change the document it lies in
  const int fps = std::max(1, doc_->film().fps);
  const int playhead = doc_->playhead();
  Section("Explosion", false);
  boxes_["vehicle:explosion"] = Rect{ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y, row_width_, 1.0f};
  ImDrawList* list = ImGui::GetWindowDrawList();
  ImVec2 at = ImGui::GetCursorScreenPos();
  if (vehicle.cues.empty()) {
    Note(fonts_.caption, at.x, at.y, row_width_,
         "Blows it up at the playhead, as the game does. Before that frame it is whole again.");
    at.y += px(34);
    ImGui::SetCursorScreenPos(at);
  }
  const bool already = std::any_of(vehicle.cues.begin(), vehicle.cues.end(), [&](const VehicleCue& cue) { return cue.frame == playhead; });
  ImGui::PushID("cue-add");
  const bool explode = TextButton("##cue-explode", "Explode here", ImVec2(at.x, at.y + px(4)), ImVec2(at.x + row_width_, at.y + px(34)),
                                  already ? std::string("It already explodes at this frame")
                                          : "It blows up at " + FormatTimecode(playhead, fps) + " and stays a wreck after it");
  NoteBox("cue-explode");
  if (explode && !already) {
    Item* edit = doc_->EditItem(item_id, "Add an explosion");
    edit->cues.push_back(VehicleCue{playhead, VehicleCueKind::Explode});
    SettleVehicleCues(&edit->cues);
    doc_->EndGesture();
  }
  ImGui::PopID();
  at.y += px(42);
  if (TurnsRotors(vehicle.kit)) {
    ImGui::SetCursorScreenPos(at);
    if (!vehicle.drives.empty() || vehicle.spin_out >= 0) {
      const int frame = playhead;
      const auto blocks = DriveBlocks(vehicle, fps);
      const bool within = !blocks.empty() && frame >= blocks.front().start && frame < DrivesEnd(blocks);
      const bool remove = vehicle.spin_out == frame || (!within && vehicle.spin_out >= 0);
      const ImVec2 spin_pos = ImGui::GetCursorScreenPos();
      const std::string text = remove ? "Remove spin out" : vehicle.spin_out >= 0 ? "Move spin out here" : "Spin out here";
      if (TextButton("##spin-out", text.c_str(), spin_pos, ImVec2(spin_pos.x + row_width_, spin_pos.y + px(30)),
                     remove ? "Restore the original flight" : "Spiral down from the playhead and explode on impact.")) {
        if (within || remove) {
          if (Item* edit = doc_->EditItem(vehicle.id, text)) edit->spin_out = remove ? -1 : frame;
          doc_->EndGesture();
        } else Notify("Move the playhead onto the helicopter flight first.");
      }
      NoteBox("spin-out");
      ImGui::SetCursorScreenPos(ImVec2(spin_pos.x, spin_pos.y + px(35)));
      if (vehicle.spin_out >= 0 && !remove) {
        const std::string label = "Remove spin out at frame " + std::to_string(vehicle.spin_out);
        if (TextButton("##remove-spin", label.c_str(), ImVec2(spin_pos.x, spin_pos.y + px(35)),
                       ImVec2(spin_pos.x + row_width_, spin_pos.y + px(63)), "Restore the original flight")) {
          if (Item* edit = doc_->EditItem(vehicle.id, "Remove spin out")) edit->spin_out = -1;
          doc_->EndGesture();
        }
        ImGui::SetCursorScreenPos(ImVec2(spin_pos.x, spin_pos.y + px(68)));
      }
    }
    at = ImGui::GetCursorScreenPos();
  }
  const float row = px(28);
  const float button = px(24);
  const float here_w = std::ceil(TextWidth(fonts_.body, "Here") + px(18));
  int pending_action = 0;  // 1 = here, 2 = remove (deferred after loop to avoid 1-frame layout flicker)
  int pending_frame = -1;
  for (size_t i = 0; i < vehicle.cues.size(); ++i) {
    const VehicleCue& cue = vehicle.cues[i];
    ImGui::PushID(static_cast<int>(i));
    const float right = at.x + row_width_;
    const ImVec2 row_min(at.x, at.y), row_max(right, at.y + row - px(2));
    ImGui::SetCursorScreenPos(row_min);
    // A click on the row takes the playhead there.
    const bool clicked = ImGui::InvisibleButton("##cue-row", ImVec2(std::max(1.0f, row_width_ - button - here_w - px(10)), row - px(2)));
    const bool hovered = ImGui::IsItemHovered();
    if (hovered) Tooltip("Click to go to this explosion", {});
    if (clicked) {
      StopPlayback();
      doc_->SetPlayhead(cue.frame);
    }
    RowPlate(list, row_min, row_max, false, hovered);
    DrawIcon(list, Icon::Star, ImVec2(at.x + px(14), at.y + (row - px(2)) * 0.5f), px(12), kBurst);
    char text[64];
    std::snprintf(text, sizeof(text), "Explodes at %s", FormatTimecode(cue.frame, fps).c_str());
    DrawTextFit(list, fonts_.body, ImVec2(at.x + px(28), at.y + std::round((row - px(2) - fonts_.body->FontSize) * 0.5f)),
                row_width_ - px(28) - button - here_w - px(14), hovered ? color::kText : Hex(0xC8C8C8), text);
    const float top = at.y + std::round((row - px(2) - button) * 0.5f);
    // Here: this cue moved to the playhead.
    const ImVec2 here_min(right - button - here_w - px(4), top), here_max(right - button - px(4), top + button);
    const bool here = TextButton("##cue-here", "Here", here_min, here_max, "Move this explosion to the playhead");
    NoteBox("cue-here:" + std::to_string(i));
    if (here && cue.frame != playhead && pending_action == 0) {
      pending_action = 1;
      pending_frame = cue.frame;
    }
    const bool remove = IconButton("##cue-remove", Icon::Close, ImVec2(right - button, top), button, "Remove this explosion", {});
    NoteBox("cue-remove:" + std::to_string(i));
    if (remove && pending_action == 0) {
      pending_action = 2;
      pending_frame = cue.frame;
    }
    ImGui::PopID();
    at.y += row;
  }
  if (pending_action == 1) {
    if (Item* edit = doc_->EditItem(item_id, "Move an explosion")) {
      for (VehicleCue& one : edit->cues) {
        if (one.frame == pending_frame) one.frame = playhead;
      }
      SettleVehicleCues(&edit->cues);
      doc_->EndGesture();
    }
  } else if (pending_action == 2) {
    if (Item* edit = doc_->EditItem(item_id, "Remove an explosion")) {
      edit->cues.erase(std::remove_if(edit->cues.begin(), edit->cues.end(),
                                      [&](const VehicleCue& one) { return one.frame == pending_frame; }),
                       edit->cues.end());
      doc_->EndGesture();
    }
  }
  ImGui::SetCursorScreenPos(at);
  ImGui::Dummy(ImVec2(row_width_, px(6)));
}

void DirectorUi::RemovePickedCue() {
  if (cue_item_ == 0 || cue_index_ < 0) return;
  const Item* found = VehicleItemOf(*doc_, cue_item_);
  if (!found || cue_index_ >= static_cast<int>(found->cues.size())) {
    cue_item_ = 0;
    cue_index_ = -1;
    cue_focus_ = false;
    return;
  }
  const int frame = found->cues[static_cast<size_t>(cue_index_)].frame;
  if (Item* edit = doc_->EditItem(cue_item_, "Remove an explosion")) {
    edit->cues.erase(std::remove_if(edit->cues.begin(), edit->cues.end(),
                                    [&](const VehicleCue& one) { return one.frame == frame; }),
                     edit->cues.end());
    doc_->EndGesture();
  }
  cue_item_ = 0;
  cue_index_ = -1;
  cue_focus_ = false;
}

bool DirectorUi::CueMarkInput(const Item& item, float lane_x, float lane_w, float span, bool hovered, bool activated, bool active,
                              bool deactivated) {
  if (item.cues.empty() && cue_drag_item_ != item.id) return false;
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const int fps = std::max(1, doc_->film().fps);
  const auto x_of = [&](int frame) { return std::round(lane_x + lane_w * static_cast<float>(frame) / span); };
  const auto frame_of = [&](float x) { return static_cast<int>(std::round((x - lane_x) / lane_w * span)); };
  if (activated) {
    int under = -1;
    float nearest = px(8);
    for (size_t i = 0; i < item.cues.size(); ++i) {
      const float distance = std::fabs(mouse.x - x_of(item.cues[i].frame));
      if (distance > nearest) continue;
      nearest = distance;
      under = static_cast<int>(i);
    }
    if (under >= 0) {
      const VehicleCue& cue = item.cues[static_cast<size_t>(under)];
      StopPlayback();
      cue_item_ = item.id;
      cue_index_ = under;
      cue_focus_ = true;
      cue_drag_item_ = item.id;
      cue_drag_frame_ = cue.frame;
      cue_drag_grab_ = frame_of(mouse.x) - cue.frame;
      cue_dragged_ = false;
      gait_key_focus_ = false;
      drive_focus_ = false;
      walk_focus_ = false;
      clip_focus_ = false;
      actor_focus_ = false;
      key_focus_ = false;
      vehicle_focus_ = false;
      vehicle_ = item.id;
      page_ = Page::Vehicle;
      panels_.right = true;
    }
  }
  const bool owns_lane = cue_drag_item_ == item.id;
  if (cue_drag_item_ == item.id && active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, px(3))) {
    cue_dragged_ = true;
    const bool snap = !ImGui::GetIO().KeyAlt;
    const double reach = static_cast<double>(px(8)) * span / std::max(1.0f, lane_w);
    int wanted = frame_of(mouse.x) - cue_drag_grab_;
    if (snap) {
      const std::vector<int> edges = SnapEdges(doc_->shot(), doc_->playhead(), fps, item.id, -1, -1, -1, ActorPlansNow());
      wanted = SnapFrame(wanted, edges, reach, &snap_line_);
    }
    wanted = std::clamp(wanted, 0, std::max(0, doc_->shot().length));
    const bool taken = std::any_of(item.cues.begin(), item.cues.end(), [&](const VehicleCue& cue) {
      return cue.frame == wanted && cue.frame != cue_drag_frame_;
    });
    if (wanted != cue_drag_frame_ && !taken) {
      Item* edit = doc_->EditItem(item.id, "Move an explosion", "drag-cue");
      for (VehicleCue& cue : edit->cues) {
        if (cue.frame == cue_drag_frame_) cue.frame = wanted;
      }
      SettleVehicleCues(&edit->cues);
      cue_drag_frame_ = wanted;
      for (size_t i = 0; i < edit->cues.size(); ++i) {
        if (edit->cues[i].frame == wanted) cue_index_ = static_cast<int>(i);
      }
    }
  }
  if (cue_drag_item_ == item.id && active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
  if (owns_lane && (deactivated || !active)) {
    if (deactivated && !cue_dragged_ && hovered) doc_->SetPlayhead(cue_drag_frame_);
    doc_->EndGesture();
    cue_drag_item_ = 0;
  }
  if (hovered && cue_drag_item_ == 0) {
    for (const VehicleCue& cue : item.cues) {
      if (std::fabs(mouse.x - x_of(cue.frame)) <= px(8)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        break;
      }
    }
  }
  return owns_lane;
}

void DirectorUi::DrawCueMarks(ImDrawList* rows, const Item& item, float top, float row, float lane_x, float lane_w, float span,
                              bool hovered) {
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const float middle = std::round(top + row * 0.5f);
  for (size_t i = 0; i < item.cues.size(); ++i) {
    const float x = std::round(lane_x + lane_w * static_cast<float>(item.cues[i].frame) / span);
    const float reach = px(8);
    boxes_["cue:" + std::to_string(item.id) + ":" + std::to_string(i)] =
        Rect{x - reach, middle - reach, 2 * reach, 2 * reach};
    const bool lit = hovered && std::fabs(mouse.x - x) <= reach;
    const bool picked = cue_focus_ && cue_item_ == item.id && cue_index_ == static_cast<int>(i);
    // Match the explosion icon in the vehicle panel, centred on the event.
    const float size = lit || picked ? px(16) : px(14);
    DrawIcon(rows, Icon::Star, ImVec2(x, middle), size + 3 * Pixel(), picked ? color::kText : Hex(0x24160C));
    DrawIcon(rows, Icon::Star, ImVec2(x, middle), size, lit ? Hex(0xFFD08A) : kBurst);
    if (lit && !cue_drag_item_) Tooltip("Explosion at " + FormatTimecode(item.cues[i].frame, doc_->film().fps),
                                       "Click to seek, drag to retime");
  }
}

}  // namespace gta6d::ui
