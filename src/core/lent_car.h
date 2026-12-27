#pragma once

// One of the film's vehicles in the person's own game, the director's camera off (plugin/vehicles.cpp). It is held on its mark,
// its engine off, so whoever got in at its wheel sat in a car that would not go. It is lent to them: let go, theirs to drive
// wherever they like, and once the film has its things again it is back where the film has it.

#include <cmath>

#include "core/vehicle_kinds.h"

namespace gta6d {

struct LentCar {
  bool persons_game = false;   // the director's camera is off, and no take is recorded
  bool the_films = false;      // in the film, there and whole, and not out of the scene
  bool at_its_wheel = false;   // the person's character
  bool held = false;           // where the film has it; else it is somebody's to drive already
};
inline bool LendIt(const LentCar& car) { return car.persons_game && car.the_films && car.at_its_wheel && car.held; }

// Where its driver goes as it goes back. Near its mark they keep their seat, as somebody who never drove off: a take begun
// from there has them at the wheel. The film's camera begins where they drove to, and the game loads nothing for a camera
// far from its character: from farther off they stay behind, on the ground the vehicle leaves.
enum class DriverGoes { WithIt, StaysBehind };
inline constexpr float kGoesBackWithIt = 150.0f;   // metres
inline DriverGoes WhereItsDriverGoes(const float at[3], const float mark[3]) {
  const float away = std::hypot(at[0] - mark[0], at[1] - mark[1], at[2] - mark[2]);
  return away <= kGoesBackWithIt ? DriverGoes::WithIt : DriverGoes::StaysBehind;   // a place that is no number: behind
}

// Somebody on foot at `at` would be inside it once it stands on its mark.
inline bool InItsPlace(const float at[3], const float mark[3], float heading, VehicleSize size) {
  constexpr float kABody = 0.4f, kUnder = 1.0f, kOver = 3.0f;   // metres
  return at[1] > mark[1] - kUnder && at[1] < mark[1] + kOver && OnVehicleFootprint(at, mark, heading, size, kABody);
}

}  // namespace gta6d
