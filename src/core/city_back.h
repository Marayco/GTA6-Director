#pragma once

// When one of the city's own that was hidden (plugin/population.cpp) is there again. Hidden, it is met by nothing: a film's
// vehicle or somebody's feet can be where it stands by now, and solid again inside them it would throw both apart. So it
// waits until its place is free. Once the camera is off nobody waits for good: after a while it is put down close by.
//
// Nothing here asks the game.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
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

// How the director has one of the film's vehicles, and whether what of the city's stands in it goes.
struct FilmsVehicleNow {
  bool there = false;
  bool out = false;       // out of the scene, or on its way out of the game
  bool stands = false;    // held on its mark, or let go there; not while the person drags it along a street
  bool driven = false;    // it is off its mark: on its drive, or the person's to drive
  bool told = false;      // ... and the film says where it is, also while its drive has it stand and the film plays
  bool wrecked = false;
};
inline bool CanBeStoodIn(const FilmsVehicleNow& now) {
  if (!now.there || now.out) return false;
  return now.driven || now.wrecked ? now.driven && now.told : now.stands;
}
struct FilmsFooting {
  SolidBox box;         // where the film has it now
  float off = 0;        // so far its drive has it from its mark, metres
};
// Whether one of the city's stands in it, by both boxes: that the two touch the game does not say of one it parked where the film's is
// held (2026-12-29: a city car 0.37 m from the middle of a film's). Two may be parked so close that their boxes meet a little, and
// what is run into is pushed ahead: only what is deeper in than that is. By how far it came and not by whether it goes now, or what it
// ran into would go as the film is paused or its drive ends. `driven`: the city's is of the traffic.
inline constexpr float kParkedCloser = 0.3f, kRammedAtMost = 0.8f;         // metres
inline constexpr float kStandsAsHigh = 1.5f, kPassesOver = 1.0f;           // metres in height: on another floor, or over it in a jump
inline constexpr float kWidestOnARoad = 4.0f;   // wider is a box around wings or rotors: what stands under them stays
inline bool StandsInAFilms(const SolidBox& citys, const FilmsFooting& films, bool driven) {
  const VehicleSize &a = citys.size, &b = films.box.size;
  if (a.length <= 0 || a.width <= 0 || b.length <= 0 || b.width <= 0 || std::max(a.width, b.width) > kWidestOnARoad) return false;
  const float x = citys.ground[0] - films.box.ground[0], z = citys.ground[2] - films.box.ground[2], reach = (a.length + a.width + b.length + b.width) / 2;
  const float closer = driven ? kRammedAtMost : std::min(kParkedCloser + films.off, kRammedAtMost);
  const bool pushes = closer >= kRammedAtMost;
  return x * x + z * z < reach * reach && std::fabs(citys.ground[1] - films.box.ground[1]) < (pushes ? kPassesOver : kStandsAsHigh) &&
         VehiclesOverlap(citys.ground, citys.heading, a, films.box.ground, films.box.heading, b, -closer);
}

// One of the film's as something of the city's stood in it: that stays hidden for as long as the film has it so.
struct FilmsStay {
  uint64_t tag = 0;       // its item
  float mark[3] = {};
  bool known = false;     // whether it has a drive: not of one that is still to be made, or to come to rest
  std::shared_ptr<const void> drive;   // the drive it is on, the same for as long as nobody changes it; none: it stands on its mark
};
inline bool IsTheSameStay(const FilmsStay& was, const FilmsStay& now) {
  constexpr float kSameMark = 0.5f;   // metres
  return was.tag == now.tag && std::hypot(was.mark[0] - now.mark[0], was.mark[1] - now.mark[1], was.mark[2] - now.mark[2]) < kSameMark &&
         (!was.drive || !now.known || was.drive == now.drive);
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
