#include "core/take_marks.h"

#include <algorithm>

#include "core/take_gun.h"

namespace gta6d {
namespace {

// Each a shot of a gun; which it is stands where a shot keeps the kind of its explosion.
Gunplay AsShots(const std::vector<int>& frames, size_t from) {
  Gunplay gun;
  for (size_t i = 0; i < frames.size(); ++i) {
    GunShot& shot = gun.shots.emplace_back();
    shot.frame = frames[i];
    shot.landed.blast = static_cast<int>(from + i);
  }
  return gun;
}
std::vector<int> FramesOf(const Gunplay& gun, size_t count) {
  std::vector<int> frames(count, kFrameGone);
  for (const GunShot& shot : gun.shots) frames[static_cast<size_t>(shot.landed.blast)] = shot.frame;
  return frames;
}

}  // namespace

std::vector<int> CarryFrames(const std::vector<int>& frames, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps) {
  Gunplay gun = AsShots(frames, 0);
  CarryGun(&gun, was, now, fps);
  return FramesOf(gun, frames.size());
}

std::vector<int> PlaceFrames(const Item& actor, const std::vector<int>& frames, const Walk& take, const std::vector<int>& taken, int fps,
                             const GaitTable& gaits, const WalkRestart* restart) {
  Item with = actor;
  with.weapon.clear();
  with.gun = AsShots(frames, 0);
  PlaceTake(&with, take, AsShots(taken, frames.size()), fps, gaits, restart);
  return FramesOf(with.gun, frames.size() + taken.size());
}

int RideOf(int frame, const std::vector<Ride>& rides) {
  const auto in = std::find_if(rides.begin(), rides.end(), [&](const Ride& ride) { return ride.from <= frame && (ride.until < 0 || frame < ride.until); });
  return in == rides.end() ? 0 : in->vehicle;
}

DriveMoved RecordedDriveMoved(const std::vector<Drive>& was, const std::vector<Drive>& now) {
  const auto recorded = [](const Drive& drive) { return !drive.take.empty(); };
  const auto had = std::find_if(was.begin(), was.end(), recorded), has = std::find_if(now.begin(), now.end(), recorded);
  if (had == was.end()) return {};
  if (has == now.end()) return {true, 0};
  return {false, has->start - had->start};
}

bool HasWhose(const Shot& shot, int by, int ride) {
  const auto has = [&](int id, ItemKind kind) {
    return id == 0 || std::any_of(shot.items.begin(), shot.items.end(), [&](const Item& item) { return item.id == id && item.kind == kind; });
  };
  return has(by, ItemKind::Actor) && has(ride, ItemKind::Vehicle);
}

}  // namespace gta6d
