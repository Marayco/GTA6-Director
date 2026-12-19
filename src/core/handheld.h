#pragma once

// A camera held by hand. Each camera has its own amount (Item::shake, 0 for none, 1 strong) and pace
// (Item::shake_pace, 1 as a person breathes and steadies the camera; 2 twice as restless). The camera's pose at a
// moment of the film is moved by a sway of a few tenths of a degree that wanders slowly, the small corrections of
// someone keeping a subject framed, and a little bob of the hands: smooth noise of the film's time, the same at the
// same moment every time, so a paused frame, a scrub, a preview and a video all show the same shake.

#include <cmath>
#include <cstdint>

#include "core/fly_camera.h"

namespace gta6d {

struct HandheldMove {
  float yaw = 0;       // radians
  float pitch = 0;
  float roll = 0;
  float position[3] = {};   // metres, in the camera's own right, up and back
};

namespace handheld_detail {

// A value from -1 to 1 for an integer point of a stream: the same for the same point and stream.
inline float Lattice(int64_t point, uint32_t stream) {
  uint64_t x = static_cast<uint64_t>(point) * 0x9E3779B97F4A7C15ull ^ (static_cast<uint64_t>(stream) * 0xD1B54A32D192ED03ull);
  x ^= x >> 31;
  x *= 0x7FB5D329728EA185ull;
  x ^= x >> 27;
  x *= 0x81DADEF4BC2DD44Dull;
  x ^= x >> 33;
  return static_cast<float>(static_cast<double>(x >> 11) / static_cast<double>(1ull << 53)) * 2.0f - 1.0f;
}

// Smooth noise along time: lattice values eased into each other (no corners, no jumps), about -1 to 1.
inline float Smooth(double t, uint32_t stream) {
  const double floor_t = std::floor(t);
  const int64_t at = static_cast<int64_t>(floor_t);
  const float f = static_cast<float>(t - floor_t);
  const float ease = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
  const float a = Lattice(at, stream);
  const float b = Lattice(at + 1, stream);
  return a + (b - a) * ease;
}

// Two octaves: a slow wander and the quicker corrections over it.
inline float Wander(double seconds, float hz, uint32_t stream) {
  return 0.75f * Smooth(seconds * hz, stream) + 0.25f * Smooth(seconds * hz * 3.1, stream + 101);
}

}  // namespace handheld_detail

inline constexpr float kShakeMost = 2.0f;
inline constexpr float kShakePaceLeast = 0.25f;
inline constexpr float kShakePaceMost = 4.0f;

// How far a camera of `amount` and `pace` is moved at `seconds` into the film; `seed` keeps two cameras' shakes
// apart (the camera's item id). Zero for an amount of 0.
inline HandheldMove HandheldAt(float amount, float pace, double seconds, uint32_t seed) {
  HandheldMove move;
  if (!(amount > 0) || !std::isfinite(amount) || !std::isfinite(seconds)) return move;
  if (amount > kShakeMost) amount = kShakeMost;
  // Keep the strength response linear across playback and export.
  amount *= 1.6f;
  if (!(pace >= kShakePaceLeast)) pace = kShakePaceLeast;
  if (pace > kShakePaceMost) pace = kShakePaceMost;
  using handheld_detail::Wander;
  constexpr float kDegree = 0.01745329252f;
  const uint32_t s = seed * 7919u;
  // At 100%: up to about 1.92 degrees of turn and 1.44 of nod, 2.4 of tilt; 4.8 cm of the hands' bob.
  move.yaw = amount * 1.2f * kDegree * Wander(seconds, 0.35f * pace, s + 1);
  move.pitch = amount * 0.9f * kDegree * Wander(seconds, 0.42f * pace, s + 2);
  move.roll = amount * 1.5f * kDegree * Wander(seconds, 0.28f * pace, s + 3);
  move.position[0] = amount * 0.03f * Wander(seconds, 0.3f * pace, s + 4);
  move.position[1] = amount * 0.03f * Wander(seconds, 0.5f * pace, s + 5);
  move.position[2] = amount * 0.015f * Wander(seconds, 0.25f * pace, s + 6);
  return move;
}

// The pose moved by the hands: turned, nodded and tilted, and moved along its own right, up and back.
inline FlyPose WithHandheld(FlyPose pose, const HandheldMove& move) {
  const float cy = std::cos(pose.yaw), sy = std::sin(pose.yaw);
  // The fly camera's right and back on the ground (core/fly_camera.h): yaw 0 looks along -z.
  const float right[3] = {cy, 0.0f, -sy};
  const float back[3] = {sy, 0.0f, cy};
  for (int i = 0; i < 3; ++i) {
    pose.position[i] += right[i] * move.position[0] + back[i] * move.position[2];
  }
  pose.position[1] += move.position[1];
  pose.yaw += move.yaw;
  pose.pitch += move.pitch;
  pose.roll += move.roll;
  return pose;
}

// What the hands added to a pose, in the world's own axes: the shaken pose less the steady one.
struct HandheldShift {
  float position[3] = {};
  float yaw = 0, pitch = 0, roll = 0;
};

inline HandheldShift ShiftOf(const FlyPose& steady, const FlyPose& shaken) {
  HandheldShift shift;
  for (int i = 0; i < 3; ++i) shift.position[i] = shaken.position[i] - steady.position[i];
  shift.yaw = shaken.yaw - steady.yaw;
  shift.pitch = shaken.pitch - steady.pitch;
  shift.roll = shaken.roll - steady.roll;
  return shift;
}

// A view as it is keyed: without the shake the film last put into the camera, and with whatever the person moved
// it since. A key holding the shake of its moment would be shaken again as it plays (and a camera looking through
// its own key would never be "on" it).
inline FlyPose WithoutShift(FlyPose pose, const HandheldShift& shift) {
  for (int i = 0; i < 3; ++i) pose.position[i] -= shift.position[i];
  pose.yaw -= shift.yaw;
  pose.pitch -= shift.pitch;
  pose.roll -= shift.roll;
  return pose;
}

}  // namespace gta6d
