// What the marks over the picture share: where everybody is in the picture on the screen, the
// ground under a mark, and the names.

#include <algorithm>
#include <cmath>
#include <string>

#include "ui/director_ui.h"

namespace gta6d::ui {
namespace {

constexpr double kLetGo = 0.3;     // seconds: one the pointer let go of is in the picture where it was put by then
constexpr float kArrived = 0.02f;  // metres
constexpr double kSizesAnew = 0.5; // seconds: a vehicle's size is known once the game told it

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
  // One the pointer has is under it at once; let go, it stays there until the picture shows it there too.
  const double now = ImGui::GetTime();
  const bool turns = turning_ || following_;
  const bool dragged = (dragging_ || following_) && drag_moved_ && !(item.perch != 0 && turns) &&
                       std::any_of(drag_from_.begin(), drag_from_.end(), [&](const DragFrom& from) { return from.id == item.id; });
  const auto had = in_hand_.find(item.id);
  if (item.id == carrying_ || dragged) {
    in_hand_[item.id] = now;
  } else if (had == in_hand_.end()) {
    return stands;
  } else if (now - had->second > kLetGo || now < had->second || item.perch != 0 ||
             std::hypot(stands.place[0] - mark.place[0], stands.place[2] - mark.place[2]) < kArrived) {
    in_hand_.erase(had);
    return stands;
  }
  return OnItsMark(item) || item.perch != 0 ? mark : stands;
}

GroundThere DirectorUi::GroundOf(int item, const float place[3], float reach) {
  return mark_ground_.Under(item, place, reach, [this](const float from[3], const float to[3], float* height, bool* met) {
    constexpr double kFreshMs = 1000;
    float hit[3];
    bool known = false;
    *met = host_->GroundSoon(from, to, kFreshMs, hit, &known);
    if (*met) *height = hit[1];
    return known;
  });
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
  constexpr float kRadians = 3.14159265f / 180.0f;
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
