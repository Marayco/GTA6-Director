#pragma once

// A camera held by hand. Each camera has its own amount (Item::shake, 0 for none, 1 strong) and pace
// (Item::shake_pace, 1 as a person breathes and steadies the camera; 2 twice as restless). The camera's pose at a
// moment of the film is moved by a sway of a few tenths of a degree that wanders slowly, the small corrections of
// someone keeping a subject framed, and a little bob of the hands: smooth noise of the film's time, the same at the
// same moment every time, so a paused frame, a scrub, a preview and a video all show the same shake.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

#include "core/camera_path.h"
#include "core/fly_camera.h"

namespace gta6d {

// Magnification is a ratio of focal lengths at constant sensor size.
inline float PhoneZoom(float fov) {
  constexpr float rad = 3.14159265f / 360.0f;
  return std::tan(55.0f * rad) / std::tan(std::fmax(1.0f, fov) * rad);
}
inline float PhoneFov(float zoom) {
  constexpr float rad = 3.14159265f / 360.0f;
  return std::atan(std::tan(55.0f * rad) / std::clamp(zoom, 0.5f, 8.0f)) / rad;
}

// Ease in log magnification. Repeated notches change the destination,
// not the current frame, and reversing direction retains lens velocity.
struct PhoneLensMotion {
  float target = 0, velocity = 0;
  float Step(float fov, float wheel, float seconds) {
    float x = std::log(std::clamp(PhoneZoom(fov), .5f, 8.f));
    if (target == 0 && velocity == 0 && wheel == 0) return std::clamp(fov, PhoneFov(8), PhoneFov(.5f));
    if (!target) target = std::exp(x);
    target = std::clamp(target * std::pow(1.08f, static_cast<float>(wheel)), .5f, 8.f);
    const float dt = std::clamp(seconds, 0.f, .1f), rate = 19.f;
    const float goal = std::log(target), offset = x - goal;
    const float slope = velocity + rate * offset, decay = std::exp(-rate * dt);
    x = goal + (offset + dt * slope) * decay;
    velocity = (velocity - dt * rate * slope) * decay;
    if (std::fabs(x - goal) < .0001f && std::fabs(velocity) < .002f) {
      x = goal;
      *this = {};
    }
    return PhoneFov(std::exp(x));
  }
};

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

// Measure travel in scene time so scrubbing and render subsamples agree.
// Ignore changes in height, orientation and focal length.
inline float PhoneStride(const CameraPath& path, double seconds, float pace) {
  if (!(pace > 0) || path.size() < 2) return 0;
  constexpr float window = 0.16f;
  FlyPose a, b;
  float fov;
  if (!path.Sample(static_cast<float>(seconds) - window * .5f, &a, &fov) ||
      !path.Sample(static_cast<float>(seconds) + window * .5f, &b, &fov)) return 0;
  const float speed = std::hypot(b.position[0] - a.position[0], b.position[2] - a.position[2]) / window;
  const float mix = std::clamp((speed - 0.035f) / (1.2f * pace), 0.f, 1.f);
  return mix * mix * (3.f - 2.f * mix);
}

// Walking with a phone. Each stride has two footfalls, a single lateral
// weight transfer and a small delayed wrist correction at each landing.
// The clock is absolute so render samples can be visited in any order.
inline HandheldMove PhoneWalkAt(double seconds, float pace, uint32_t seed, float stride = 1.f) {
  if (!(pace > 0) || !(stride > 0) || !std::isfinite(seconds)) return {};
  using handheld_detail::Wander;
  const double t = seconds * pace;
  const uint32_t s = seed * 7919u + 317u;
  const double phase = t * 5.59 + 0.43 * Wander(t, 0.46f, s);
  const float sway = static_cast<float>(std::sin(phase));
  const float step = static_cast<float>(std::cos(phase * 2.0));
  const float landing = static_cast<float>(std::cos(phase * 2.0 - 0.57) + 0.24 * std::cos(phase * 4.0 - 0.94));
  const float energy = 0.58f + 0.42f * pace + 0.13f * Wander(t, 0.74f, s + 1);
  HandheldMove phone;
  phone.position[0] = 0.055f * sway * energy + 0.025f * Wander(t, 0.52f, s + 2);
  phone.position[1] = -0.031f * energy * (step + 0.17f * sway) + 0.013f * Wander(t, 0.7f, s + 3);
  phone.position[2] = 0.018f * static_cast<float>(std::sin(phase * 2.0)) * energy;
  phone.yaw = -0.007f * sway * energy + 0.017f * Wander(t, 0.62f, s + 4);
  phone.pitch = -0.0075f * landing * energy + 0.012f * Wander(t, 0.78f, s + 5);
  phone.roll = 0.019f * static_cast<float>(std::sin(phase - 0.52)) * energy + 0.022f * Wander(t, 0.45f, s + 6);
  for (float& axis : phone.position) axis *= stride;
  phone.yaw *= stride;
  phone.pitch *= stride;
  phone.roll *= stride;
  return phone;
}

// A planted operator still makes small, irregular wrist corrections. Scale
// angular drift with the lens so zooming in doesn't magnify it eightfold.
// Use film time for the grip even while the live stride is settling.
inline HandheldMove PhoneGripAt(double seconds, float fov, uint32_t seed, float stride) {
  HandheldMove grip;
  if (!std::isfinite(seconds) || stride >= 1.f) return grip;
  using handheld_detail::Wander;
  const uint32_t s = seed * 7919u + 517u;
  const float rest = 1.f - std::max(0.f, stride);
  const float scale = rest / std::max(1.f, PhoneZoom(fov));
  grip.yaw = scale * (0.0030f * Wander(seconds, 0.56f, s) + 0.00035f * Wander(seconds, 3.1f, s + 1));
  grip.pitch = scale * (0.0024f * Wander(seconds, 0.71f, s + 2) + 0.0003f * Wander(seconds, 3.7f, s + 3));
  grip.roll = rest * 0.0022f * Wander(seconds, 0.46f, s + 4);
  return grip;
}

// A phone walked with at `seconds` of the film, on a camera's `path`: the walk as far as the path goes on there, and the
// grip where it stands. Nothing for a pace of 0.
inline HandheldMove PhoneHeldAt(const CameraPath& path, double seconds, float pace, float fov, uint32_t seed) {
  if (!(pace > 0)) return {};
  const float stride = PhoneStride(path, seconds, pace);
  HandheldMove move = PhoneWalkAt(seconds, pace, seed, stride);
  const HandheldMove grip = PhoneGripAt(seconds, fov, seed, stride);
  move.yaw += grip.yaw;
  move.pitch += grip.pitch;
  move.roll += grip.roll;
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

// Distance attenuation for acoustic/shockwave camera rattle: strongest right beside the
// exhaust/rear diffuser (1-5 m) and fading cleanly to zero past ~22 m.
inline float AcousticFalloff(const float camera_pos[3], const float source_pos[3]) {
  const float dx = camera_pos[0] - source_pos[0];
  const float dy = camera_pos[1] - source_pos[1];
  const float dz = camera_pos[2] - source_pos[2];
  const float d2 = dx * dx + dy * dy + dz * dz;
  if (!(d2 < 484.0f)) return 0.0f;  // 22 m cutoff
  const float d = std::sqrt(d2);
  const float edge = std::clamp((22.0f - d) / 6.0f, 0.0f, 1.0f);
  return (edge * edge * (3.0f - 2.0f * edge)) / (1.0f + d2 / 20.25f);
}

// High-frequency acoustic shockwave micro-jolt from an exhaust pop/backfire.
// Age is seconds since the pop (0..0.34 s). Returns angular + tiny mm tremor.
inline HandheldMove ShockwaveAt(double age, const float camera_pos[3], const float source_pos[3],
                                float strength, float amount, uint32_t seed) {
  HandheldMove move;
  if (!(age >= 0.0 && age < 0.34) || !(strength > 0.0f) || !(amount > 0.0f)) return move;
  const float falloff = AcousticFalloff(camera_pos, source_pos);
  if (!(falloff > 0.001f)) return move;
  const float t = static_cast<float>(age);
  const float onset = std::clamp(t / 0.014f, 0.0f, 1.0f);
  const float env = onset * onset * (3.0f - 2.0f * onset) * std::exp(-11.5f * t) *
                    std::clamp(strength, 0.0f, 1.5f) * std::clamp(amount, 0.0f, 1.0f) * falloff;
  const float p = static_cast<float>((seed * 2654435761u) & 1023u) * 0.006135923f;
  // Crisp ~28-44 Hz percussion burst in pitch, yaw, roll, plus a 3 mm lens shudder.
  constexpr float kDeg = 0.01745329252f;
  move.pitch = env * 0.95f * kDeg * (0.7f * std::sin(t * 215.0f + p) + 0.3f * std::cos(t * 140.0f - p));
  move.yaw = env * 0.70f * kDeg * (0.65f * std::sin(t * 185.0f + p * 1.7f) + 0.35f * std::sin(t * 260.0f));
  move.roll = env * 1.15f * kDeg * std::sin(t * 240.0f + p * 2.3f);
  move.position[0] = env * 0.0032f * std::sin(t * 195.0f + p);
  move.position[1] = env * 0.0040f * std::cos(t * 230.0f - p);
  move.position[2] = env * 0.0035f * std::sin(t * 170.0f + p * 0.6f);
  return move;
}

// Sustained high-frequency camera vibration while crouching near an active burnout/drift.
inline HandheldMove BurnoutRumbleAt(double seconds, const float camera_pos[3], const float source_pos[3],
                                    float slip_strength, float amount, uint32_t seed) {
  HandheldMove move;
  if (!std::isfinite(seconds) || !(slip_strength > 0.01f) || !(amount > 0.0f)) return move;
  const float falloff = AcousticFalloff(camera_pos, source_pos);
  if (!(falloff > 0.001f)) return move;
  using handheld_detail::Wander;
  const uint32_t s = seed * 7919u + 911u;
  const float env = std::clamp(slip_strength, 0.0f, 1.0f) * std::clamp(amount, 0.0f, 1.0f) * falloff;
  constexpr float kDeg = 0.01745329252f;
  move.pitch = env * 0.34f * kDeg * Wander(seconds, 14.0f, s + 1);
  move.yaw = env * 0.28f * kDeg * Wander(seconds, 12.5f, s + 2);
  move.roll = env * 0.42f * kDeg * Wander(seconds, 16.0f, s + 3);
  move.position[0] = env * 0.0018f * Wander(seconds, 15.0f, s + 4);
  move.position[1] = env * 0.0022f * Wander(seconds, 17.0f, s + 5);
  return move;
}

// Phone auto-focus & auto-exposure breathing: brief exposure clamp and subtle focus hunt
// triggered by nearby exhaust flashes, burnout smoke surges, or rapid zoom changes.
struct PhoneBreathe {
  float af_blur = 0.0f;   // 0..1 soft-focus hunt
  float ae_ev = 0.0f;     // negative EV dip on bright flashes
  float last_fov = 0.0f;
  double last_time = -1.0;
  uint64_t last_cuts = 0;

  void Reset() {
    af_blur = 0.0f;
    ae_ev = 0.0f;
    last_fov = 0.0f;
    last_time = -1.0;
  }

  // `cuts`: how many of the views the camera was given so far were cut to, the one with this lens among them (fly::State::cuts).
  // Another lens after a cut is another shot's, and no zoom.
  void Step(double now, float fov, float flash_pulse, float smoke_near, uint64_t cuts = 0) {
    if (std::exchange(last_cuts, cuts) != cuts) last_time = -1.0;
    if (!std::isfinite(now) || last_time < 0.0 || now < last_time || now - last_time > 0.5) {
      af_blur = 0.0f;
      ae_ev = 0.0f;
      last_fov = fov;
      last_time = now;
      return;
    }
    const float dt = std::clamp(static_cast<float>(now - last_time), 0.0f, 0.1f);
    last_time = now;
    if (dt <= 0.0f) return;
    // Rapid lens zoom changes trigger a brief phone AF hunt.
    const float zoom_rate = std::fabs(std::log(std::max(1.0f, fov)) - std::log(std::max(1.0f, last_fov))) / dt;
    last_fov = fov;
    const float zoom_hunt = std::clamp((zoom_rate - 0.35f) * 0.55f, 0.0f, 0.65f);
    const float flash = std::clamp(flash_pulse, 0.0f, 1.0f);
    const float smoke = std::clamp(smoke_near, 0.0f, 1.0f);
    // Focus breathes up quickly when triggered, then snaps back sharp over ~0.22s.
    const float target_blur = std::clamp(std::max({zoom_hunt, flash * 0.55f, smoke * 0.28f}), 0.0f, 1.0f);
    const float blur_k = target_blur > af_blur ? 24.0f : 9.5f;
    af_blur += (target_blur - af_blur) * (1.0f - std::exp(-blur_k * dt));
    if (af_blur < 0.002f && target_blur == 0.0f) af_blur = 0.0f;
    // Exposure dips gently on bright flame/taillight bursts, recovering smoothly over ~0.30s.
    const float target_ev = -0.34f * flash - 0.08f * smoke;
    const float ev_k = target_ev < ae_ev ? 22.0f : 6.5f;
    ae_ev += (target_ev - ae_ev) * (1.0f - std::exp(-ev_k * dt));
    if (std::fabs(ae_ev) < 0.002f && target_ev == 0.0f) ae_ev = 0.0f;
  }
};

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
