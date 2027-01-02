// The marks over the picture (core/ground_marks.h): where everybody is in the picture on the screen, the ground under a
// mark, how they are drawn, and the names.

#include <algorithm>
#include <cmath>
#include <string>

#include "core/cast.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

constexpr double kLetGo = 0.3;     // seconds: one the pointer let go of is in the picture where it was put by then
constexpr float kArrived = 0.02f, kTurnedThere = 0.01f;   // metres, radians
constexpr double kSizesAnew = 0.5; // seconds: a vehicle's size is known once the game told it
constexpr float kRadians = 3.14159265f / 180.0f;

ImVec2 Min(const Rect& r) { return ImVec2(r.x, r.y); }
ImVec2 Max(const Rect& r) { return ImVec2(r.right(), r.bottom()); }

}  // namespace

void DirectorUi::ReadPicture() {
  if (!host_->FilmInPicture(&seen_film_)) {
    seen_film_.time = doc_->scene_time();
    seen_film_.stands.clear();
  }
  mark_ground_.Next(ImGui::GetTime());
}

DirectorUi::PictureStand DirectorUi::StandInPicture(const Item& item) {
  PictureStand mark;
  mark.there = ActorFeet(item, mark.place);
  if (!mark.there) return mark;
  mark.faces = ActorHeading(item, &mark.heading);
  PictureStand stands = mark;
  const SeenStand* seen = seen_film_.Find(item.id);
  if (seen && seen->marked) {
    std::copy(seen->place, seen->place + 3, stands.place);
    stands.heading = seen->heading;
    stands.taken = true;
  } else {
    stands.taken = host_->StandsAt(item.id, stands.place, &stands.heading);
  }
  if (!stands.taken) return mark;
  stands.faces = true;
  const bool turns = turning_ || following_;
  const bool taken = (dragging_ || following_) && !(item.perch != 0 && turns) &&
                     std::any_of(drag_from_.begin(), drag_from_.end(), [&](const DragFrom& from) { return from.id == item.id; });
  const bool held = item.id == carrying_ || (taken && drag_moved_);
  if (!held && item.perch != 0) in_hand_.erase(item.id);
  const bool on_mark = InHand(item, held, stands, mark) && (OnItsMark(item) || item.perch != 0);
  if (taken && !held) HaveInHand(item);   // the pointer's first step comes later in this frame
  return on_mark ? mark : stands;
}

DirectorUi::PictureStand DirectorUi::ThingInPicture(const Item& item, bool held) {
  PictureStand mark;
  mark.there = mark.faces = true;
  if (item.kind == ItemKind::Prop && !item.transform_keys.empty()) {
    TransformSample base, sample;
    for (int i = 0; i < 3; ++i) base.position[i] = item.position[i];
    base.heading = item.heading;
    base.pitch = item.tilt[0];
    base.roll = item.tilt[1];
    SampleTransformTrack(item.transform_keys, held ? doc_->scene_time() : seen_film_.time, &sample, &base);
    std::copy(sample.position, sample.position + 3, mark.place);
    mark.tilt[0] = sample.pitch;
    mark.tilt[1] = sample.roll;
    mark.heading = sample.heading * kRadians;
  } else {
    std::copy(item.position, item.position + 3, mark.place);
    std::copy(item.tilt, item.tilt + 2, mark.tilt);
    mark.heading = item.heading * kRadians;
  }
  PictureStand stands = mark;
  if (const SeenStand* seen = seen_film_.Find(item.id)) {
    std::copy(seen->place, seen->place + 3, stands.place);
    std::copy(seen->tilt, seen->tilt + 2, stands.tilt);
    stands.heading = seen->heading;
    stands.taken = true;
  }
  return InHand(item, held, stands, mark) ? mark : stands;
}

// One the pointer has is under it at once; let go, it stays there until the picture shows it there too.
bool DirectorUi::InHand(const Item& item, bool held, const PictureStand& stands, const PictureStand& mark) {
  if (held) {
    HaveInHand(item);
    return true;
  }
  const double now = ImGui::GetTime();
  const auto had = in_hand_.find(item.id);
  if (had == in_hand_.end()) return false;
  const bool arrived = std::hypot(stands.place[0] - mark.place[0], stands.place[2] - mark.place[2]) < kArrived &&
                       (!mark.faces || std::fabs(std::remainder(stands.heading - mark.heading, 360 * kRadians)) < kTurnedThere);
  if (!arrived && now >= had->second.at && now - had->second.at <= kLetGo) return true;
  in_hand_.erase(had);
  return false;
}

void DirectorUi::HaveInHand(const Item& item) {
  Held& hand = in_hand_[item.id];
  hand.at = ImGui::GetTime();
  std::copy(item.position, item.position + 3, hand.from);
}

// What the pointer moved after its mark was laid in this frame: the mark goes with it at once.
void DirectorUi::CarryMarks() {
  const double now = ImGui::GetTime();
  for (const Item& item : doc_->shot().items) {
    const auto held = in_hand_.find(item.id);
    if (held == in_hand_.end() || held->second.at != now) continue;
    const float* from = held->second.from;
    for (GroundMark& mark : marks_.marks) {
      if (mark.item != item.id) continue;
      // One somewhere else than its mark in the film (a vehicle on its drive) is not what is moved.
      if (item.kind != ItemKind::Prop && std::hypot(mark.middle[0] - from[0], mark.middle[2] - from[2]) > kArrived) continue;
      for (int i = 0; i < 3; ++i) mark.middle[i] += item.position[i] - from[i];
    }
  }
}

GroundThere DirectorUi::LayOnGround(int key, GroundMark* mark, bool own) {
  const auto ask = [this](const float from[3], const float to[3], float* height, bool* met) {
    constexpr double kFreshMs = 1000;
    float hit[3];
    bool known = false;
    *met = host_->GroundSoon(from, to, kFreshMs, hit, &known);
    if (*met) *height = hit[1];
    return known;
  };
  constexpr float kBeside = 0.05f;   // metres: what the mark goes around does not reach there
  const GroundThere ground = mark_ground_.Under(key, mark->middle, mark->heading, mark->half[0] + kBeside, mark->half[1] + kBeside, ask, own);
  mark->middle[1] = ground.height;
  std::copy(ground.slope, ground.slope + 2, mark->slope);
  std::copy(ground.bend, ground.bend + 2, mark->bend);
  return ground;
}

const DirectorUi::VehicleGround& DirectorUi::GroundsOfVehicles() {
  const double now = ImGui::GetTime();
  if (vehicle_ground_.serial == doc_->serial() && vehicle_ground_.revision == doc_->revision() &&
      vehicle_ground_.shot == doc_->shot_index() && now >= vehicle_ground_.read && now - vehicle_ground_.read < kSizesAnew) {
    return vehicle_ground_;
  }
  vehicle_ground_.serial = doc_->serial();
  vehicle_ground_.revision = doc_->revision();
  vehicle_ground_.shot = doc_->shot_index();
  vehicle_ground_.read = now;
  vehicle_ground_.sizes.clear();
  vehicle_ground_.inside.clear();
  std::vector<const Item*> shown;
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Vehicle || item.hidden) continue;
    shown.push_back(&item);
    vehicle_ground_.sizes[item.id] = VehicleSizeOf(item.kit);
  }
  for (size_t i = 0; i < shown.size(); ++i) {
    for (size_t j = i + 1; j < shown.size(); ++j) {
      const Item &a = *shown[i], &b = *shown[j];
      if (!VehiclesOverlap(a.position, a.heading * kRadians, vehicle_ground_.sizes[a.id], b.position, b.heading * kRadians,
                           vehicle_ground_.sizes[b.id])) continue;
      vehicle_ground_.inside.insert(a.id);
      vehicle_ground_.inside.insert(b.id);
    }
  }
  return vehicle_ground_;
}

void DirectorUi::BeginMarks(ImDrawList* list) {
  marks_.marks.clear();
  mark_under_ = 0;
  marks_split_.Split(list, 2);
  marks_split_.SetCurrentChannel(list, 1);
}

GroundMark* DirectorUi::LayMark(int item, GroundMark mark, MarkState state) {
  mark.item = item;
  mark.state = state;
  marks_.marks.push_back(mark);
  return &marks_.marks.back();
}

void DirectorUi::DrawMarks(ImDrawList* list) {
  marks_split_.SetCurrentChannel(list, 0);
  if (!marks_.marks.empty()) {
    marks_.picture[0] = monitor_.x;
    marks_.picture[1] = monitor_.y;
    marks_.picture[2] = monitor_.w;
    marks_.picture[3] = monitor_.h;
    const ImU32 accent = color::Accent();
    marks_.accent = (accent >> IM_COL32_R_SHIFT & 255u) << 16 | (accent >> IM_COL32_G_SHIFT & 255u) << 8 | (accent >> IM_COL32_B_SHIFT & 255u);
    marks_.point = s_;
    CarryMarks();
    for (GroundMark& mark : marks_.marks) {
      if (mark.item == mark_under_ && mark.state == MarkState::Quiet) mark.state = MarkState::Hovered;
    }
    // The ones that matter most over the others.
    const auto weight = [](const GroundMark& mark) {
      return mark.state == MarkState::Picked ? 4 : mark.state == MarkState::Faint ? 0 : mark.red ? 3 : mark.state == MarkState::Hovered ? 2 : 1;
    };
    std::stable_sort(marks_.marks.begin(), marks_.marks.end(), [&](const GroundMark& a, const GroundMark& b) { return weight(a) < weight(b); });
    // Not over a picture that was kept from another moment.
    marks_.depth = seek_preview_ < 0 && !(in_->retain_picture && *in_->retain_picture);
    list->PushClipRect(Min(monitor_), Max(monitor_), true);
    if (in_->marks_pass) {
      list->AddCallback(in_->marks_pass, &marks_);
      list->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
    } else {
      const MarkCamera camera(marks_.view, monitor_.w, monitor_.h);
      for (const GroundMark& mark : marks_.marks) {
        mark_mesh_.Clear();
        AddMark(camera, mark, LookOfMark(mark, marks_.accent, marks_.point), &mark_mesh_);
        PutMarkMesh(list, Min(monitor_));
      }
    }
    list->PopClipRect();
  }
  marks_split_.Merge(list);
}

void DirectorUi::PutMarkMesh(ImDrawList* list, ImVec2 from) {
  if (mark_mesh_.indices.empty()) return;
  list->PrimReserve(static_cast<int>(mark_mesh_.indices.size()), static_cast<int>(mark_mesh_.vertices.size()));
  const uint32_t first = list->_VtxCurrentIdx;
  for (const uint32_t index : mark_mesh_.indices) list->PrimWriteIdx(static_cast<ImDrawIdx>(first + index));
  const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
  for (const MarkVertex& vertex : mark_mesh_.vertices) list->PrimWriteVtx(ImVec2(from.x + vertex.x, from.y + vertex.y), white, vertex.rgba);
}

void DirectorUi::RoundMark(ImDrawList* list, ImVec2 at, float radius, MarkState state, bool red) {
  static constexpr float kNowhere[3] = {0, 0, 0};
  GroundMark ring = RingMark(kNowhere, kActorRing, 0);
  ring.state = state;
  ring.red = red;
  const ImU32 accent = color::Accent();
  const uint32_t rgb = (accent >> IM_COL32_R_SHIFT & 255u) << 16 | (accent >> IM_COL32_G_SHIFT & 255u) << 8 | (accent >> IM_COL32_B_SHIFT & 255u);
  mark_mesh_.Clear();
  AddRoundMark(at.x, at.y, radius, LookOfMark(ring, rgb, s_), &mark_mesh_);
  PutMarkMesh(list, ImVec2(0, 0));
}

void DirectorUi::MarkDot(ImDrawList* list, ImVec2 at, float radius, ImU32 colour) {
  for (const float more : {3.0f, 2.0f, 1.0f}) list->AddCircleFilled(at, radius + more * s_, IM_COL32(0, 0, 0, 34), 20);
  list->AddCircleFilled(at, radius, colour, 20);
}

void DirectorUi::DrawFigure(ImDrawList* list, const CameraView& view, float aspect, const float feet[3]) {
  Figure figure;
  if (!FigureInPicture(view, aspect, feet, &figure) || figure.body.size() < 6) return;
  std::vector<ImVec2> body;
  body.reserve(figure.body.size() / 2);
  const auto point = [&](float u, float v) { return ImVec2(monitor_.x + u * monitor_.w, monitor_.y + v * monitor_.h); };
  for (size_t i = 0; i + 1 < figure.body.size(); i += 2) body.push_back(point(figure.body[i], figure.body[i + 1]));
  const ImVec2 head = point(figure.head[0], figure.head[1]);
  const float radius = std::max(2.0f * s_, figure.head_radius * monitor_.h);
  // A soft edge under an even line, as the marks have.
  static constexpr float kLines[][2] = {{7.0f, 14}, {4.0f, 26}, {1.6f, 200}};
  for (const auto& line : kLines) {
    const ImU32 colour = WithAlpha(color::Accent(), static_cast<uint32_t>(line[1]));
    list->AddPolyline(body.data(), static_cast<int>(body.size()), colour, ImDrawFlags_Closed, line[0] * s_);
    list->AddCircle(head, radius, colour, 32, line[0] * s_);
  }
}

Rect DirectorUi::NameChip(ImDrawList* list, int item, ImVec2 over, const std::string& name) {
  const float width = TextWidth(fonts_.caption, name) + px(14), height = fonts_.caption->FontSize + px(8);
  const ImVec2 at(over.x - width * 0.5f, over.y - height);
  // Standing still it is on whole points, where its text is sharp. Going with somebody it is where it belongs between
  // them: from point to point it trembled.
  constexpr float kStill = 0.15f;   // points a frame; and the seconds it takes to come to the whole ones
  ChipPlace& chip = name_chips_[item];
  const double now = ImGui::GetTime();
  const bool fresh = now < chip.drawn || now - chip.drawn > 0.5;
  if (fresh) chip.still = kStill;
  else if (std::hypot(at.x - chip.at.x, at.y - chip.at.y) > kStill) chip.still = 0;
  else chip.still += static_cast<float>(now - chip.drawn);
  if (fresh || std::fabs(at.x - chip.whole.x) > 0.8f || std::fabs(at.y - chip.whole.y) > 0.8f) {
    chip.whole = ImVec2(std::round(at.x), std::round(at.y));
  }
  chip.at = at;
  chip.drawn = now;
  const float share = std::min(1.0f, chip.still / kStill);
  const ImVec2 min(at.x + (chip.whole.x - at.x) * share, at.y + (chip.whole.y - at.y) * share);
  Glass(list, min, ImVec2(min.x + width, min.y + height), px(4), 200);
  // Text is put on whole points whatever it is given: moved by the rest once it is laid out.
  const ImVec2 text(min.x + px(7), min.y + px(4)), whole(std::floor(text.x), std::floor(text.y));
  const int first = list->VtxBuffer.Size;
  list->AddText(fonts_.caption, fonts_.caption->FontSize, whole, color::kText, name.c_str());
  Shift(list, first, ImVec2(text.x - whole.x, text.y - whole.y));
  return {min.x, min.y, width, height};
}

}  // namespace gta6d::ui
