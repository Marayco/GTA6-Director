// The Actor page's Pose: an actor's joints turned by hand over whatever clip it plays (core/pose_track.h), keyed over the
// film, its joints as dots in the picture to take hold of, and those keys under the actor's track. Only for a game whose
// people can be posed (Host::Poses).

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/own_light.h"
#include "core/pose_track.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

constexpr float kSliderTurn = 180.0f;   // degrees either way
constexpr float kSliderMove = 2.0f;     // metres either way

const Item* ActorOf(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id && item.kind == ItemKind::Actor) return &item;
  }
  return nullptr;
}

bool Finger(int joint) {
  const std::vector<PoseJointKind>& kinds = PoseJoints();
  const int above = kinds[static_cast<size_t>(joint)].parent;
  if (above < 0) return false;
  const std::string_view key = kinds[static_cast<size_t>(above)].key;
  return key == "l-hand" || key == "r-hand";
}

}  // namespace

void DirectorUi::DrawPose(int item_id, const std::string& name) {
  if (!host_->Poses()) return;
  const Item* actor = ActorOf(*doc_, item_id);
  if (!actor) return;
  const std::vector<PoseJointKind>& kinds = PoseJoints();
  pose_joint_ = std::clamp(pose_joint_, 0, static_cast<int>(kinds.size()) - 1);
  const int playhead = doc_->playhead();
  Section("Pose", false);
  ToggleField("In the picture", &pose_dots_);
  boxes_["pose:dots"] = field_box_;
  if (ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y), ImVec2(field_box_.right(), field_box_.bottom()))) {
    Tooltip("Shows " + name + "'s joints in the picture: drag a hand, a foot, the head or any other", {});
  }

  std::vector<DropdownOption> options;
  for (size_t i = 0; i < kinds.size(); ++i) options.push_back({static_cast<int>(i), kinds[i].label, TrackOf(*actor, kinds[i].key) ? "Turned" : ""});
  DropdownField("pose-joint", "Joint", options, pose_joint_, "The joint the values below turn. A click on its dot in the picture chooses it too",
                &pose_joint_);

  const PoseJointKind& kind = kinds[static_cast<size_t>(pose_joint_)];
  const PoseTrack* track = TrackOf(*actor, kind.key);
  JointTurn now;
  now.joint = kind.key;
  if (track) PoseAt(*track, playhead, now.turn, now.move);
  const bool keyed = track && std::any_of(track->keys.begin(), track->keys.end(), [&](const PoseKey& key) { return key.frame == playhead; });
  const std::vector<int> frames = PoseFrames(actor->pose);
  const bool moves = frames.size() > 1;
  const std::string tip = keyed ? "A key is here: click to take it away"
                          : track ? "Click to key this joint at the playhead"
                                  : "Not turned yet: change a value to turn it";
  static const char* const turns[3] = {"Twist", "Side", "Bend"};
  static const char* const places[3] = {"Move X", "Move Y", "Move Z"};
  bool changed = false;
  int marked = 0;
  const auto row = [&](const char* label, float* value, float reach, const std::string& text) {
    ImGui::PushID(label);
    if (KeyMark("##pose-key", std::string("pose:key:") + label, keyed ? 2 : track ? 1 : 0, tip)) ++marked;
    const float was = *value;
    bool turned = SliderField(label, value, -reach, reach, text);
    label_indent_ = 0;
    boxes_[std::string("pose:") + label] = field_box_;
    // A double click puts it back to nothing, for as long as its second press is held: the slider would take it on again.
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 from = io.MouseClickedPos[0];
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && io.MouseClickedLastCount[0] == 2 && from.x >= field_box_.x && from.x < field_box_.right() &&
        from.y >= field_box_.y && from.y < field_box_.bottom()) {
      *value = 0;
      turned = was != 0;
    }
    changed = changed || turned;
    ImGui::PopID();
  };
  for (int i = 0; i < 3; ++i) row(turns[i], &now.turn[i], kSliderTurn, Format("%.0f\xC2\xB0", static_cast<double>(now.turn[i])));
  if (pose_joint_ == 0) {
    for (int i = 0; i < 3; ++i) row(places[i], &now.move[i], kSliderMove, Format("%.2f m", static_cast<double>(now.move[i])));
  }
  if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) doc_->EndGesture();
  if (!changed && marked > 0 && track) {
    if (keyed) {
      RemovePoseKey(doc_, item_id, kind.key, playhead);
    } else {
      SetPose(doc_, item_id, kind.key, playhead, now.turn, now.move);
    }
    return;
  }

  // The whole pose: its key, and what can be done with all of it.
  const bool any = !actor->pose.empty();
  const bool all_here = std::find(frames.begin(), frames.end(), playhead) != frames.end();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const bool all = KeyMark("##pose-all", "pose:key", all_here ? 2 : any ? 1 : 0,
                           all_here ? "The pose has a key here: click to take it away"
                           : any    ? "Click to key every turned joint at the playhead"
                                    : "Turn a joint first");
  RowLabel("Whole pose");
  label_indent_ = 0;
  const float left = ImGui::GetCursorScreenPos().x, gap = px(4);
  const float width = (at.x + row_width_ - left - gap) * 0.5f;
  const auto button = [&](const char* id, const char* label, int column, int line, const std::string& about) {
    const ImVec2 min(left + (width + gap) * static_cast<float>(column), at.y + px(32) * static_cast<float>(line));
    const bool hit = TextButton(id, label, min, ImVec2(min.x + width, min.y + px(28)), about);
    NoteBox(std::string("pose:") + (id + 2));
    return hit;
  };
  const bool copy = button("##copy", "Copy", 0, 0, "Copies the pose at the playhead");
  const bool paste = button("##paste", "Paste", 1, 0, "Puts the copied pose on " + name + " at the playhead");
  const bool mirror = button("##mirror", "Mirror", 0, 1, "Swaps the left and right side of the pose at the playhead");
  const bool reset = button("##reset", "Reset", 1, 1, "Takes the whole pose and its keys off: the clip as it is");
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(70)));
  ImGui::Dummy(ImVec2(row_width_, 0));
  const std::string note = !any  ? "Turn a joint here, or drag one in the picture. It lies over the clip " + name + " plays."
                           : moves ? "The pose moves between its keys: a change is a key at the playhead."
                                   : "One pose over the whole film. Key it at another frame to make it move.";
  Note(fonts_.caption, at.x, at.y + px(70), row_width_, note.c_str());
  ImGui::Dummy(ImVec2(row_width_, px(6)));

  if (changed) {   // told once the page is drawn whole, so that nothing of it moves under a drag
    TurnJoints(doc_, item_id, playhead, {now}, "pose-turn");
  } else if (all && any) {
    if (all_here) {
      RemovePoseKeysAt(doc_, item_id, playhead);
    } else {
      KeyPose(doc_, item_id, playhead);
    }
  } else if (copy) {
    copied_pose_ = PoseNow(actor->pose, playhead);
    Notify(copied_pose_.empty() ? name + " has no pose to copy." : "Pose copied.");
  } else if (paste) {
    if (copied_pose_.empty()) {
      Notify("No pose is copied yet.", 2);
      return;
    }
    // What the copied pose does not turn is as the clip has it.
    std::vector<JointTurn> put = copied_pose_;
    for (const PoseTrack& one : actor->pose) {
      if (std::any_of(put.begin(), put.end(), [&](const JointTurn& turn) { return turn.joint == one.joint; })) continue;
      JointTurn rest;
      rest.joint = one.joint;
      put.push_back(rest);
    }
    TurnJoints(doc_, item_id, playhead, put);
  } else if (mirror) {
    MirrorPose(doc_, item_id, playhead);
  } else if (reset && ClearPose(doc_, item_id)) {
    Notify(name + "'s pose is off. Ctrl+Z brings it back.", 1);
  }
}

bool DirectorUi::PoseInPicture(ImDrawList* list, const CameraView& view, float aspect, bool hovered, bool flying) {
  const Item* actor = ActorOf(*doc_, actor_);
  const bool shown = pose_dots_ && actor && page_ == Page::Actor && panels_.right && host_->Poses() && walk_actor_ == 0 && drive_vehicle_ == 0;
  const std::vector<PoseJointKind>& kinds = PoseJoints();
  const ImGuiIO& io = ImGui::GetIO();
  if (pose_drag_ >= 0) {
    if (!shown || actor_ != pose_drag_actor_ || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      doc_->EndGesture();
      pose_drag_ = -1;
    } else {
      const float u = (io.MousePos.x - monitor_.x) / monitor_.w - pose_drag_du_, v = (io.MousePos.y - monitor_.y) / monitor_.h - pose_drag_dv_;
      const bool far_enough = std::hypot(io.MousePos.x - pose_drag_from_.x, io.MousePos.y - pose_drag_from_.y) > px(3);
      float to[3];
      pose_drag_moved_ = pose_drag_moved_ || far_enough;
      if (pose_drag_moved_ && DragLight(view, aspect, u, v, pose_drag_body_.joints[static_cast<size_t>(pose_drag_)].at, to)) {
        TurnJoints(doc_, actor_, doc_->playhead(), DragJoint(pose_drag_body_, pose_drag_pose_, doc_->playhead(), pose_drag_, to), "pose-drag");
        actor = ActorOf(*doc_, actor_);
      }
    }
  }
  if (!shown) return false;
  PosedBody body;
  if (!host_->Joints(actor_, &body) || body.joints.size() != kinds.size()) return pose_drag_ >= 0;
  std::vector<ImVec2> dots(kinds.size());
  std::vector<bool> seen(kinds.size(), false);
  for (size_t j = 0; j < kinds.size(); ++j) {
    float u = 0, v = 0;
    if (!body.joints[j].there || !PictureOf(view, aspect, body.joints[j].at, &u, &v)) continue;
    if (u < -0.05f || u > 1.05f || v < -0.05f || v > 1.05f) continue;
    dots[j] = ImVec2(monitor_.x + u * monitor_.w, monitor_.y + v * monitor_.h);
    seen[j] = true;
  }
  // Fingers only from near enough to tell them apart.
  for (size_t j = 0; j < kinds.size(); ++j) {
    const size_t above = static_cast<size_t>(std::max(0, kinds[j].parent));
    if (Finger(static_cast<int>(j)) && (!seen[above] || std::hypot(dots[j].x - dots[above].x, dots[j].y - dots[above].y) < px(26))) seen[j] = false;
  }
  for (size_t j = 0; j < kinds.size(); ++j) {
    const int above = kinds[j].parent;
    if (above < 0 || !seen[j] || !seen[static_cast<size_t>(above)]) continue;
    list->AddLine(dots[static_cast<size_t>(above)], dots[j], IM_COL32(0, 0, 0, 120), px(3));
    list->AddLine(dots[static_cast<size_t>(above)], dots[j], IM_COL32(235, 235, 235, 150), px(1.2f));
  }
  int under = -1;
  float best = px(12);
  for (size_t j = 0; j < kinds.size(); ++j) {
    if (!seen[j]) continue;
    const bool chosen = static_cast<int>(j) == pose_joint_;
    const float r = px(chosen ? 6.0f : Finger(static_cast<int>(j)) ? 3.0f : 4.5f);
    list->AddCircleFilled(dots[j], r + px(1.5f), IM_COL32(0, 0, 0, 160), 20);
    list->AddCircleFilled(dots[j], r, chosen ? color::Accent() : TrackOf(*actor, kinds[j].key) ? color::kText : Hex(0xA8A8A8), 20);
    boxes_[std::string("pose-dot:") + kinds[j].key] = Rect{dots[j].x - r, dots[j].y - r, r * 2, r * 2};
    const float d = std::hypot(dots[j].x - io.MousePos.x, dots[j].y - io.MousePos.y);
    if (hovered && !flying && pose_drag_ < 0 && d < best) {
      best = d;
      under = static_cast<int>(j);
    }
  }
  if (pose_drag_ >= 0) {
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    return true;
  }
  if (under < 0) return false;
  ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  if (ImGui::IsItemActivated()) {
    pose_joint_ = under;
    pose_drag_ = under;
    pose_drag_actor_ = actor_;
    pose_drag_body_ = body;
    pose_drag_pose_ = actor->pose;
    pose_drag_from_ = io.MousePos;
    pose_drag_du_ = (io.MousePos.x - dots[static_cast<size_t>(under)].x) / monitor_.w;
    pose_drag_dv_ = (io.MousePos.y - dots[static_cast<size_t>(under)].y) / monitor_.h;
    pose_drag_moved_ = false;
  } else {
    Tooltip(std::string(kinds[static_cast<size_t>(under)].label) + ": drag to pose it", {});
  }
  return true;
}

void DirectorUi::PoseKeyRow(ImDrawList* rows, int item_id, float left, float header, float width, float row, float lane_x, float lane_w,
                            float span) {
  const Item* actor = ActorOf(*doc_, item_id);
  if (!actor || actor->pose.empty()) return;
  const std::vector<int> frames = PoseFrames(actor->pose);
  const std::string tail = std::to_string(item_id);
  const KeyRowDid did = ValueKeyRow(rows, PoseKeyList(item_id), "pose-keys:" + tail, "pose-key:" + tail, "Pose", frames, {}, left, header,
                                    width, row, lane_x, lane_w, span);
  if (did.head) PickActor(item_id, false);
  if (did.to >= 0) MovePoseKeys(doc_, item_id, did.from, did.to, "drag-value-key");
  if (did.ended) doc_->EndGesture();
  if (did.removed >= 0 && RemovePoseKeysAt(doc_, item_id, did.removed)) Notify("Key removed. Ctrl+Z brings it back.", 1);
}

}  // namespace gta6d::ui
