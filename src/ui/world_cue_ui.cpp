// Explosions and lightning on cue, anywhere in the world (core/world_blasts.h): the World page's section, which puts one where
// the camera looks at the playhead, and a mark for each in the timeline's ruler. The plugin sets them off as the film plays
// through their frames (director.cpp KeepWorldBlasts), in the window and in a video.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/timecode.h"
#include "core/world_blasts.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {

namespace {

constexpr ImU32 kBurst = IM_COL32(0xF2, 0x8C, 0x28, 0xFF);
constexpr ImU32 kBolt = IM_COL32(0x9C, 0xD2, 0xFF, 0xFF);
constexpr float kSightReach = 1500.0f;   // metres from the camera to what it looks at

// The game's numbers of those offered, named for what is seen of them (tried on a road, 2026-12-31).
const std::vector<DropdownOption>& BlastKinds() {
  static const std::vector<DropdownOption> kinds = {{5, "Fireball", ""}, {15, "Large fireball", ""}, {7, "Black smoke", ""}, {1, "Small", ""}, {56, "Sparks", ""}};
  return kinds;
}

void DrawBolt(ImDrawList* list, ImVec2 middle, float size, ImU32 colour) {
  const float h = size * 0.5f, w = size * 0.28f;
  const ImVec2 upper[3] = {{middle.x + w * 0.5f, middle.y - h}, {middle.x - w, middle.y + h * 0.16f}, {middle.x + w * 0.3f, middle.y + h * 0.16f}};
  const ImVec2 lower[3] = {{middle.x - w * 0.5f, middle.y + h}, {middle.x + w, middle.y - h * 0.16f}, {middle.x - w * 0.3f, middle.y - h * 0.16f}};
  list->AddTriangleFilled(upper[0], upper[1], upper[2], colour);
  list->AddTriangleFilled(lower[0], lower[1], lower[2], colour);
}

void DrawCueIcon(ImDrawList* list, int kind, ImVec2 middle, float size, bool lit) {
  if (kind == kLightningBlast) DrawBolt(list, middle, size, lit ? Hex(0xFFFFFF) : kBolt);
  else DrawIcon(list, Icon::Star, middle, size, lit ? Hex(0xFFD08A) : kBurst);
}

const char* NameOf(int kind) { return kind == kLightningBlast ? "Lightning" : "Explosion"; }

}  // namespace

bool DirectorUi::WhereTheCameraLooks(float at[3]) {
  CameraView view;
  if (!host_->View(&view)) return false;
  const float flat = std::cos(view.pitch);
  const float ahead[3] = {-std::sin(view.yaw) * flat, std::sin(view.pitch), -std::cos(view.yaw) * flat};
  float to[3];
  for (int i = 0; i < 3; ++i) to[i] = view.position[i] + ahead[i] * kSightReach;
  return host_->Ground(view.position, to, at);
}

void DirectorUi::AddWorldCue(int kind) {
  WorldBlast one;
  if (!WhereTheCameraLooks(one.at)) {
    Notify("Point the middle of the picture at the ground or a building first.");
    return;
  }
  one.frame = doc_->playhead();
  one.kind = kind;
  one.size = kind == kLightningBlast ? 1.0f : world_blast_size_;
  std::vector<WorldBlast> blasts = doc_->shot().blasts;
  if (PlaceBlast(&blasts, one) < 0) {
    Notify("This scene has as many explosions as it can take.");
    return;
  }
  doc_->EditShot(kind == kLightningBlast ? "Add lightning" : "Add an explosion")->blasts = std::move(blasts);
  doc_->EndGesture();
  Notify(std::string(NameOf(kind)) + " at " + FormatTimecode(one.frame, std::max(1, doc_->film().fps)) + ". Play through it to see it.", 1);
}

void DirectorUi::DrawWorldCueSection() {
  if (!host_->CanBlowUp()) return;
  const int fps = std::max(1, doc_->film().fps), playhead = doc_->playhead();
  const std::vector<WorldBlast> blasts = doc_->shot().blasts;   // a copy: the edits below change the document it lies in
  Section("Explosions and lightning", false);
  ImDrawList* const list = ImGui::GetWindowDrawList();
  ImVec2 at = ImGui::GetCursorScreenPos();
  const float right = at.x + row_width_, half = std::floor((row_width_ - px(6)) * 0.5f);
  if (std::none_of(blasts.begin(), blasts.end(), PlacedBlast)) {
    Note(fonts_.caption, at.x, at.y, row_width_, "Set off at the playhead, where the middle of the picture points.");
    at.y += px(34);
  }
  ImGui::PushID("world-cues");
  if (TextButton("##add-blast", "Explosion here", ImVec2(at.x, at.y + px(2)), ImVec2(at.x + half, at.y + px(30)),
                 "An explosion at " + FormatTimecode(playhead, fps) + ", where the middle of the picture points")) {
    AddWorldCue(world_blast_kind_);
  }
  NoteBox("world-cue:blast");
  if (TextButton("##add-bolt", "Lightning here", ImVec2(right - half, at.y + px(2)), ImVec2(right, at.y + px(30)),
                 "Lightning strikes at " + FormatTimecode(playhead, fps) + ", where the middle of the picture points. It can set fire to the ground")) {
    AddWorldCue(kLightningBlast);
  }
  NoteBox("world-cue:lightning");
  at.y += px(38);
  ImGui::SetCursorScreenPos(at);

  // The type and size: of the explosion at the playhead, else of the next one.
  const auto change = [&](const char* label, const char* gesture, const auto& edit) {
    std::vector<WorldBlast> now = doc_->shot().blasts;
    bool any = false;
    for (WorldBlast& one : now) {
      if (!PlacedBlast(one) || one.frame != playhead || one.kind == kLightningBlast) continue;
      edit(&one);
      any = true;
    }
    if (any) doc_->EditShot(label, gesture)->blasts = std::move(now);
  };
  int kind = world_blast_kind_;
  float size = world_blast_size_;
  for (const WorldBlast& one : blasts) {
    if (!PlacedBlast(one) || one.frame != playhead || one.kind == kLightningBlast) continue;
    kind = one.kind;
    size = one.size;
  }
  int picked = 0;
  if (DropdownField("blast-kind", "Type", BlastKinds(), kind, "What blows up", &picked)) {
    world_blast_kind_ = picked;
    change("Change an explosion", "", [&](WorldBlast* one) { one->kind = picked; });
    doc_->EndGesture();
  }
  float percent = size * 100.0f;
  if (SliderField("Size", &percent, 25.0f, 300.0f, std::to_string(static_cast<int>(std::lround(percent))) + "%")) {
    world_blast_size_ = std::clamp(percent * 0.01f, 0.25f, 3.0f);
    change("Size of an explosion", "world-blast-size", [&](WorldBlast* one) { one->size = world_blast_size_; });
  }
  if (ImGui::IsItemDeactivatedAfterEdit()) doc_->EndGesture();

  at = ImGui::GetCursorScreenPos();
  const float row = px(28), button = px(24);
  const float here_w = std::ceil(TextWidth(fonts_.body, "Here") + px(18)), aim_w = std::ceil(TextWidth(fonts_.body, "Aim") + px(18));
  for (size_t i = 0; i < blasts.size(); ++i) {
    const WorldBlast& one = blasts[i];
    if (!PlacedBlast(one)) continue;
    ImGui::PushID(static_cast<int>(i));
    const float buttons = button + here_w + aim_w + px(8);
    ImGui::SetCursorScreenPos(at);
    const bool clicked = ImGui::InvisibleButton("##row", ImVec2(std::max(1.0f, row_width_ - buttons - px(6)), row - px(2)));
    const bool hovered = ImGui::IsItemHovered();
    if (hovered) Tooltip("Click to go to it", {});
    if (clicked) {
      StopPlayback();
      doc_->SetPlayhead(one.frame);
    }
    RowPlate(list, at, ImVec2(right, at.y + row - px(2)), one.frame == playhead, hovered);
    const float middle = at.y + (row - px(2)) * 0.5f;
    DrawCueIcon(list, one.kind, ImVec2(at.x + px(14), middle), px(12), false);
    DrawTextFit(list, fonts_.body, ImVec2(at.x + px(28), std::round(middle - fonts_.body->FontSize * 0.5f)), row_width_ - px(32) - buttons,
                hovered ? color::kText : Hex(0xC8C8C8), (std::string(NameOf(one.kind)) + " " + FormatTimecode(one.frame, fps)).c_str());
    const float top = at.y + std::round((row - px(2) - button) * 0.5f);
    float x = right - button;
    const bool remove = IconButton("##remove", Icon::Close, ImVec2(x, top), button, "Remove it", {});
    NoteBox("world-cue-remove:" + std::to_string(i));
    x -= px(4) + here_w;
    const bool here = TextButton("##here", "Here", ImVec2(x, top), ImVec2(x + here_w, top + button), "Move it to the playhead");
    NoteBox("world-cue-here:" + std::to_string(i));
    x -= px(4) + aim_w;
    const bool aim = TextButton("##aim", "Aim", ImVec2(x, top), ImVec2(x + aim_w, top + button), "Move it to where the middle of the picture points");
    NoteBox("world-cue-aim:" + std::to_string(i));
    ImGui::PopID();
    at.y += row;
    if (!remove && !here && !aim) continue;
    std::vector<WorldBlast> now = blasts;
    if (remove) {
      now.erase(now.begin() + static_cast<std::ptrdiff_t>(i));
    } else {
      WorldBlast moved = one;
      if (here) moved.frame = playhead;
      if (aim && !WhereTheCameraLooks(moved.at)) {
        Notify("Point the middle of the picture at the ground or a building first.");
        break;
      }
      if (PlaceBlast(&now, moved, static_cast<int>(i)) < 0) break;
    }
    doc_->EditShot(remove ? "Remove an explosion" : "Move an explosion")->blasts = std::move(now);
    doc_->EndGesture();
    break;
  }
  ImGui::PopID();
  ImGui::SetCursorScreenPos(at);
  ImGui::Dummy(ImVec2(row_width_, px(6)));
}

// `near`: the frame of the one under the pointer, left as it is with none.
void DirectorUi::DrawWorldCueMarks(ImDrawList* list, float top, float height, float lane_x, float lane_w, float span, int* near) {
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const float middle = std::round(top + height - px(7));
  float closest = px(7);
  int lit = -1;
  const std::vector<WorldBlast>& blasts = doc_->shot().blasts;
  const auto x_of = [&](const WorldBlast& one) { return std::round(lane_x + lane_w * static_cast<float>(one.frame) / span); };
  for (size_t i = 0; i < blasts.size(); ++i) {
    const float away = std::fabs(mouse.x - x_of(blasts[i]));
    if (!PlacedBlast(blasts[i]) || mouse.y < top || mouse.y > top + height || away > closest) continue;
    closest = away;
    lit = static_cast<int>(i);
  }
  for (size_t i = 0; i < blasts.size(); ++i) {
    if (PlacedBlast(blasts[i])) DrawCueIcon(list, blasts[i].kind, ImVec2(x_of(blasts[i]), middle), px(12), lit == static_cast<int>(i));
  }
  if (lit >= 0) *near = blasts[static_cast<size_t>(lit)].frame;
}

}  // namespace gta6d::ui
