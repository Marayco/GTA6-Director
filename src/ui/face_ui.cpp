// The Actor page's Face: the face an actor has from the playhead on, one of the game's own (core/face_track.h), keyed
// over the film, and those keys under the actor's track. Only for a game that shows them (Host::Faces).

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/face_track.h"
#include "core/game_performances.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

std::string TitleOfFace(const std::string& path) {
  const size_t cut = path.rfind('/');
  return cut == std::string::npos ? path : path.substr(cut + 1);
}

}  // namespace

void DirectorUi::DrawFace(int item_id, const std::string& name) {
  const std::vector<GamePerformance>* list = host_->Faces();
  if (!list || list->empty()) return;
  const Item* actor = nullptr;
  for (const Item& one : doc_->shot().items) {
    if (one.id == item_id && one.kind == ItemKind::Actor) actor = &one;
  }
  if (!actor) return;
  const int playhead = doc_->playhead();
  const FaceKey* now = FaceAt(actor->faces, playhead);
  const std::string face = now ? now->face : std::string();
  const int began = now ? now->frame : -1;
  const int into = now ? now->in : 0;
  const bool keyed = std::any_of(actor->faces.begin(), actor->faces.end(), [&](const FaceKey& key) { return key.frame == playhead; });
  const GamePerformance* clip = nullptr;
  for (const GamePerformance& one : *list) {
    if (one.path == face) clip = &one;
  }

  const ImVec2 at = ImGui::GetCursorScreenPos();
  const bool mark = KeyMark("##face-key-mark", "face:key", keyed ? 2 : actor->faces.empty() ? 0 : 1,
                            keyed ? "A key is here: click to take it away"
                                  : "Choose a face to key it at the playhead");
  RowLabel("Face");
  label_indent_ = 0;
  const ImVec2 box_min = ImGui::GetCursorScreenPos();
  const ImVec2 box_max(at.x + row_width_, box_min.y + px(28));
  ImGui::PushID("face");
  const bool clicked = ImGui::InvisibleButton("##box", ImVec2(std::max(1.0f, box_max.x - box_min.x), px(28)));
  const bool hovered = ImGui::IsItemHovered();
  NoteBox("face");
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const bool open = ImGui::IsPopupOpen("##face-list");
  Recessed(draw, box_min, box_max, px(5), hovered || open ? color::kInsetHover : color::kInset);
  DrawTextFit(draw, fonts_.body, ImVec2(box_min.x + px(8), box_min.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)),
              std::max(0.0f, box_max.x - box_min.x - px(30)), face.empty() ? color::kTextDim : color::kText,
              face.empty() ? std::string("The game's own") : TitleOfFace(face));
  const ImVec2 tip(box_max.x - px(13), box_min.y + px(14));
  draw->AddTriangleFilled(ImVec2(tip.x - px(4), tip.y - px(2)), ImVec2(tip.x + px(4), tip.y - px(2)), ImVec2(tip.x, tip.y + px(3)),
                          hovered || open ? color::kText : color::kTextDim);
  if (hovered && !open) {
    Tooltip("What " + name + "'s face does from the playhead on, whatever the body does: rapping, talking, a mood", {});
  }
  if (clicked || (mark && !keyed)) ImGui::OpenPopup("##face-list");
  bool chose = false;
  std::string chosen;
  const float below = ImGui::GetIO().DisplaySize.y - box_max.y;
  const bool above = below < px(340) && box_min.y > below;
  ImGui::SetNextWindowPos(ImVec2(box_max.x, above ? box_min.y - px(4) : box_max.y + px(4)), ImGuiCond_Always,
                          ImVec2(1.0f, above ? 1.0f : 0.0f));
  ImGui::SetNextWindowSizeConstraints(ImVec2(box_max.x - box_min.x, 0), ImVec2(px(420), px(420)));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  if (ImGui::BeginPopup("##face-list")) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
    ImGui::PushFont(fonts_.body);
    if (MenuRow("The game's own", nullptr, face.empty())) chose = true;
    NoteBox("face:none");
    ImGui::Separator();
    // The list has a folder's faces together.
    for (size_t i = 0; i < list->size();) {
      size_t end = i;
      while (end < list->size() && (*list)[end].folder == (*list)[i].folder) ++end;
      const std::string& folder = (*list)[i].folder;
      ImGui::PushID(static_cast<int>(i));
      if (BeginMenuRow((folder + (clip && clip->folder == folder ? "  (" + clip->title + ")" : "")).c_str())) {
        for (size_t k = i; k < end; ++k) {
          const GamePerformance& one = (*list)[k];
          ImGui::PushID(static_cast<int>(k));
          if (MenuRow(one.title.c_str(), Format("%.1f s", static_cast<double>(one.seconds)).c_str(), one.path == face)) {
            chose = true;
            chosen = one.path;
          }
          NoteBox("face-item:" + std::to_string(k));
          ImGui::PopID();
        }
        ImGui::EndMenu();
      }
      NoteBox("face-group:" + folder);
      ImGui::PopID();
      i = end;
    }
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::EndPopup();
  }
  ImGui::PopStyleVar(2);
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));

  if (mark && keyed) {
    RemoveFace(doc_, item_id, playhead);
    return;
  }
  if (chose) {
    // The face it has already goes on from where it is: a key and no jump.
    const int in = now && chosen == face ? into + static_cast<int>(std::lround((playhead - began) * 60.0 / std::max(1, doc_->film().fps))) : 0;
    if (SetFace(doc_, item_id, playhead, chosen, in)) {
      Notify(chosen.empty() ? name + "'s face is the game's own from here." : name + "'s face: " + TitleOfFace(chosen) + ".");
    }
    return;
  }
  // Which part of a long one it shows: a song's verse, a look that comes late.
  if (clip && clip->seconds >= 2.0f) {
    // A loop cut out of a longer film may be some rounds in.
    float from = static_cast<float>(into) / 60.0f;
    if (clip->loops && from > clip->seconds + 1.0f / 60.0f) from = std::fmod(from, clip->seconds);
    from = std::min(from, clip->seconds);
    if (SliderField("Starts at", &from, 0.0f, clip->seconds, Format("%.1f s", static_cast<double>(from)))) {
      SetFace(doc_, item_id, began, face, static_cast<int>(std::lround(from * 60.0f)), "face-start");
    }
    boxes_["face:start"] = field_box_;
    if (ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y), ImVec2(field_box_.right(), field_box_.y + field_box_.h)) &&
        !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      Tooltip("How far into it the face is at its key", {});
    }
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) doc_->EndGesture();
  }
}

void DirectorUi::FaceKeyRow(ImDrawList* rows, int item_id, float left, float header, float width, float row, float lane_x, float lane_w,
                            float span) {
  std::vector<int> frames;
  std::string name;
  for (const Item& item : doc_->shot().items) {
    if (item.id != item_id) continue;
    name = item.name;
    for (const FaceKey& key : item.faces) frames.push_back(key.frame);
  }
  if (frames.empty()) return;
  const std::string tail = std::to_string(item_id);
  const KeyRowDid did = ValueKeyRow(rows, FaceKeyList(item_id), "face-keys:" + tail, "face-key:" + tail, "Face", frames, {}, left, header,
                                    width, row, lane_x, lane_w, span);
  if (did.head) PickActor(item_id, false);
  if (did.to >= 0 && std::find(frames.begin(), frames.end(), did.to) == frames.end()) {
    if (Item* edit = doc_->EditItem(item_id, "Move " + name + "'s face key", "drag-value-key")) {
      for (FaceKey& key : edit->faces) {
        if (key.frame == did.from) key.frame = did.to;
      }
      std::sort(edit->faces.begin(), edit->faces.end(), [](const FaceKey& a, const FaceKey& b) { return a.frame < b.frame; });
    }
  }
  if (did.ended) doc_->EndGesture();
  if (did.removed >= 0 && RemoveFace(doc_, item_id, did.removed)) Notify("Key removed. Ctrl+Z brings it back.", 1);
}

}  // namespace gta6d::ui
