#pragma once

// An actor turned to what it is to aim at (the Actor page's Aim at), and its weapon held up on another actor without a
// shot (GTA VI, 2026-12-17).
//
// This build has no task that only aims (no TASK_AIM_GUN_AT_ENTITY, as it has no TASK_PLAY_ANIM). The game's fight
// (TASK_COMBAT_PED) raises the weapon on its target, and fires: SET_PED_SHOOT_RATE 0 or 1 did not slow it (76 shots in
// 8 s, blood on the person's actor). With the fighter's shooting reach cut to a centimetre (SET_COMBAT_FLOAT,
// MaxShootingDistance) from the start, it never raised it: it stood at the ready, the weapon at the hip. So the fight is
// told with its usual reach, and the reach is cut 0.35 s of the world later (kAimUpMs), before its first shot (a pistol's
// came 1.6 s after the tell): the weapon is up on the target and stays up while the world stands. While the world runs the game
// lowers it to the ready within seconds, and still never fires. An assault rifle told again right after its aim was taken
// off fired at 0.59 s (2026-12-18): cut at 0.3 to 0.5 s it came up, with no shot; at 0.7 s it fired.

#include <cmath>

namespace gta6d {

// The world's time from the fight's tell to the cut of its reach: long enough for the weapon to be raised, shorter than
// the quickest first shot seen.
inline constexpr double kAimUpMs = 350.0;

// How much of the world's time the fight gets while the film stands, by the way the weapon is held (Item::aim_ready).
// With its reach cut the game lowers the weapon to the ready, the rifle across the body, within two seconds of the
// world: stopped 0.4 to 0.7 s after the tell the rifle stood at the shoulder on the camera (four tries, no shot); run 2 s,
// at the ready (2026-12-18). Until then every aim was the ready.
inline constexpr float kAimRaiseSeconds = 0.4f;
inline constexpr float kReadySeconds = 2.0f;
inline float RaiseSeconds(bool ready) { return ready ? kReadySeconds : kAimRaiseSeconds; }

// Whether the aim told at `told_ms` of the world's clock is to be held from now on.
inline bool AimToBeHeld(double told_ms, double world_ms) { return world_ms - told_ms >= kAimUpMs; }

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
