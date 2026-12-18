#pragma once

// An actor turned to what it is to aim at (the Actor page's Aim at). What it does with a weapon in hand is a weapon move
// on its track (core/weapon_moves.h): the game's fight (TASK_COMBAT_PED) the Aim at used to tell until 2026-12-18 kicked,
// shot and walked off the mark as the game decided.

#include <cmath>

namespace gta6d {

// The heading (radians, the game's: 0 looks to -z) from `from` to `to`, in steps of 5 degrees: a camera flown round an
// actor that faces it turns it a step at a time, not a put every frame. False when they are within half a metre of each
// other along the ground.
inline bool FacingStep(const float from[3], const float to[3], float* heading) {
  const float x = to[0] - from[0];
  const float z = to[2] - from[2];
  if (x * x + z * z <= 0.25f) return false;
  constexpr float kStep = 3.14159265f / 36.0f;
  *heading = std::round(std::atan2(-x, -z) / kStep) * kStep;
  return true;
}

}  // namespace gta6d
