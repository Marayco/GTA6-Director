#pragma once

// How far a vehicle's origin rests over the ground (metres). A recording has the origin, a drive of the film the ground
// under it. Nothing here knows the game.

#include <cmath>

namespace gta6d {

inline constexpr float kLiftGuess = 0.6f;       // a car's, with nothing known
inline constexpr float kLiftOffFloor = 0.5f;    // a measured one this far from its model's is none: in the air, on a ramp, afloat

// Whether `measured`, from the origin down to what is under it, is how a model rests whose origin is `floor` over its
// lowest point (0: not known). A sports car has 0.3, a coach 1.9.
inline bool LiftFits(float measured, float floor) {
  if (!(measured > 0.0f)) return false;
  if (floor > 0.0f) return std::fabs(measured - floor) <= kLiftOffFloor;
  return measured > 0.15f && measured < 2.5f;
}
// The measured one where it fits, else its model's; 0 with neither.
inline float LiftOf(float measured, float floor) {
  return LiftFits(measured, floor) ? measured : floor > 0.0f ? floor : 0.0f;
}

}  // namespace gta6d
