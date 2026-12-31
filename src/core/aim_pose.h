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

// Whether a recorded body aims a gun from its left shoulder: the gun is still at the right weapon bone in the game's list then,
// while that bone hangs about 0.31 m beside the right hand and the left one lies in the left hand. By how far (metres) the two
// bones are from their hands alone it is not told from a gun that is thrown, whose bone flies 9 m through the room to whoever
// catches it, nor from one that is let go of for a moment as they jump over something: so only of who aims, and where it was
// so a while before and is so a while after (`steady`).
inline constexpr float kLeftShoulderFrom = 0.14f;     // of the right bone from its hand
inline constexpr float kLeftShoulderTo = 0.45f;
inline constexpr float kLeftShoulderHeld = 0.11f;     // of the left one from its own, at the most
inline constexpr double kLeftShoulderSteady = 0.25;   // seconds before and after
inline bool GunBonesAtTheLeftShoulder(float right_off, float left_off) {
  return right_off > kLeftShoulderFrom && right_off < kLeftShoulderTo && left_off < kLeftShoulderHeld;
}
inline bool GunIsAtTheLeftShoulder(float right_off, float left_off, bool aims, bool steady) {
  return aims && steady && GunBonesAtTheLeftShoulder(right_off, left_off);
}

}  // namespace gta6d
