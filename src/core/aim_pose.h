#pragma once

// An actor turned to what it is to aim at (the Actor page's Aim at). What it does with a weapon in hand is a weapon move
// on its track (core/weapon_moves.h): the game's fight (TASK_COMBAT_PED) the Aim at used to tell until 2026-12-18 kicked,
// shot and walked off the mark as the game decided.

#include <algorithm>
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
// while wh_l_hand sits at the active trigger-hand grip (~0.075..0.095 m from skel_l_hand for both rifles and pistols) and
// wh_r_hand shifts outward (~0.31..0.33 m on rifles, ~0.13..0.18 m on two-handed pistols).
// Critically:
//   - Require left_off >= kLeftShoulderHeldMin (0.035 m) so an unposed rest wh_l_hand at [0,0,0] on right-shoulder pistols
//     never falsely triggers left-shoulder alignment and pulls the pistol into the empty wrist origin.
//   - Gate and blend by grip margin (right_off - left_off) so both rifles (gap ~0.24 m) and pistols (gap ~0.07-0.08 m)
//     reach blend = 1.0 cleanly instead of stalling mid-way between palms and clipping hands through the pistol slide.
inline constexpr float kLeftShoulderHeldMin = 0.035f;   // rejects unposed [0,0,0] / ~0.014 m wh_l_hand on right-shoulder pistols
inline constexpr float kLeftShoulderHeld = 0.115f;      // active trigger-hand grip distance in skel_l_hand local space
inline constexpr float kLeftShoulderFrom = 0.12f;       // catches smaller rigs (Lucia) holding two-handed pistols left-shoulder
inline constexpr float kLeftShoulderTo = 0.45f;
inline constexpr float kLeftShoulderGapMin = 0.035f;    // right_off - left_off required to confirm left-hand grip
inline constexpr float kLeftShoulderGapFull = 0.070f;   // gap at which blend reaches 1.0 (pistols ~0.073-0.083 m, rifles ~0.24 m)
inline constexpr double kLeftShoulderSteady = 0.10;     // seconds before and after (0.20 s window catches ~0.40 s peeks cleanly)

inline bool GunBonesAtTheLeftShoulder(float right_off, float left_off) {
  return left_off >= kLeftShoulderHeldMin && left_off <= kLeftShoulderHeld &&
         right_off > kLeftShoulderFrom && right_off < kLeftShoulderTo &&
         (right_off - left_off) > kLeftShoulderGapMin;
}
inline float LeftShoulderWeaponBlend(float right_off, float left_off) {
  if (!GunBonesAtTheLeftShoulder(right_off, left_off)) return 0.0f;
  const float gap = right_off - left_off;
  return std::clamp((gap - kLeftShoulderGapMin) / (kLeftShoulderGapFull - kLeftShoulderGapMin), 0.0f, 1.0f);
}
inline bool GunIsAtTheLeftShoulder(float right_off, float left_off, bool aims, bool steady) {
  return aims && steady && GunBonesAtTheLeftShoulder(right_off, left_off);
}

}  // namespace gta6d
