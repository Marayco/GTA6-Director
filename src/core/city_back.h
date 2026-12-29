#pragma once

// When one of the city's own that was hidden (plugin/population.cpp) is there again. Hidden, it is met by nothing: a film's
// vehicle or somebody's feet can be where it stands by now, and solid again inside them it would throw both apart. So it
// waits until its place is free. Once the camera is off nobody waits for good: after a while it is put down close by.
//
// Nothing here asks the game.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "core/left_behind.h"
#include "core/vehicle_kinds.h"

namespace gta6d {

// What one that was hidden whole is told as it is there again (`how`: LeftHidden's). A script's vehicle is as the script had it: held
// where it was held, and nothing is said of whether it can be hurt, for the game does not say what that was.
struct ThereAgain {
  bool solid = true, held = false;
  bool can_be_hurt = true;   // this is told; else it is left as it is, as it was when it was hidden
};
inline ThereAgain HowItIsBack(uint32_t how) {
  const bool scripts = (how & LeftHidden::kScripts) != 0;
  return {(how & LeftHidden::kNotSolid) == 0, scripts && (how & LeftHidden::kFixed) != 0, !scripts};
}

// What is solid, as a box on the ground. A person is a small one.
struct SolidBox {
  float ground[3] = {};   // under its middle
  float heading = 0;      // radians
  VehicleSize size;
  float clearance = 0;    // what is to be between it and another, metres; below 0 as far as they may stand in each other
};
inline constexpr float kPersonAcross = 0.5f;
// Two that are further apart in height than this are on two floors of a car park.
inline constexpr float kOneFloor = 2.2f;

inline bool StandInEachOther(const SolidBox& mine, const SolidBox& other) {
  return std::fabs(mine.ground[1] - other.ground[1]) < kOneFloor &&
         VehiclesOverlap(mine.ground, mine.heading, mine.size, other.ground, other.heading, other.size, other.clearance);
}
inline bool PlaceIsFree(const SolidBox& mine, const std::vector<SolidBox>& others) {
  return std::none_of(others.begin(), others.end(), [&](const SolidBox& other) { return StandInEachOther(mine, other); });
}

// With the editor open one that stood in a film's vehicle is out of its way for as long as that has its mark there, also
// while it is away on its drive. Clear of the mark is a little more than not touching, or it would come and go for ever.
inline constexpr float kClearOfAMark = 0.3f;
inline bool InTheWayOf(const SolidBox& mine, const std::vector<SolidBox>& marks) {
  return std::any_of(marks.begin(), marks.end(), [&](const SolidBox& mark) {
    return VehiclesOverlap(mine.ground, mine.heading, mine.size, mark.ground, mark.heading, mark.size, kClearOfAMark);
  });
}

enum class CityBack {
  kWaits,    // it stays hidden
  kHere,     // it is there again where it is
  kNearby,   // ... on a free place close by; none found, it waits on, but for the last of it (LastOfTheWait)
};
struct CityWait {
  bool due = false;       // nothing hides it any more
  bool free = false;      // nothing solid is where it stands
  bool camera = false;    // the director's camera is on
  bool leaving = false;   // the plugin goes: there is no later
  double waited = 0;      // seconds since it was due with the camera off
};
inline constexpr double kWaitsForItsPlace = 20, kWaitsAtMost = 60;

inline CityBack WhenBack(const CityWait& wait) {
  if (!wait.due) return CityBack::kWaits;
  if (wait.free) return CityBack::kHere;
  if (wait.leaving) return CityBack::kNearby;
  return wait.camera || wait.waited < kWaitsForItsPlace ? CityBack::kWaits : CityBack::kNearby;
}
// No free place was found close by either: it is there again where it is, at rest.
inline bool LastOfTheWait(const CityWait& wait) { return wait.due && (wait.leaving || (!wait.camera && wait.waited >= kWaitsAtMost)); }

// Somebody was at its wheel as it was hidden, and nobody is now: at the speed it had it would roll off by itself.
inline bool LeftByItsDriver(bool driven, bool driver) { return driven && !driver; }

// The places close by it is tried on, the nearest first: along the way it stands, and beside it.
inline std::vector<SolidBox> PlacesNearby(const SolidBox& from) {
  constexpr int kAlong = 6, kBeside = 3;
  constexpr float kApart = 1.0f;
  std::vector<SolidBox> places;
  const float forward[2] = {-std::sin(from.heading), -std::cos(from.heading)}, right[2] = {std::cos(from.heading), -std::sin(from.heading)};
  for (int along = -kAlong; along <= kAlong; ++along) {
    for (int beside = -kBeside; beside <= kBeside; ++beside) {
      if (along == 0 && beside == 0) continue;
      const float by = static_cast<float>(along) * (from.size.length + kApart), side = static_cast<float>(beside) * (from.size.width + kApart);
      SolidBox place = from;
      place.ground[0] += forward[0] * by + right[0] * side;
      place.ground[2] += forward[1] * by + right[1] * side;
      places.push_back(place);
    }
  }
  const auto away = [&](const SolidBox& place) { return std::hypot(place.ground[0] - from.ground[0], place.ground[2] - from.ground[2]); };
  std::stable_sort(places.begin(), places.end(), [&](const SolidBox& a, const SolidBox& b) { return away(a) < away(b); });
  return places;
}

}  // namespace gta6d
