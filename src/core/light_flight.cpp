#include "core/light_flight.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {

constexpr float kDegrees = 57.2957795f;
constexpr float kNotch = 0.25f;       // metres a notch of the wheel
constexpr float kPadFaster = 3.0f;    // the stick pressed in
constexpr float kTiltMost = 1.553f;   // 89 degrees, as the camera's

}  // namespace

bool LightMove::any() const {
  return metres[0] != 0 || metres[1] != 0 || metres[2] != 0 || turn != 0 || tilt != 0 || roll != 0;
}

void LightMove::Add(const LightMove& more) {
  for (int i = 0; i < 3; ++i) metres[i] += more.metres[i];
  turn += more.turn;
  tilt += more.tilt;
  roll += more.roll;
}

LightMove LightMoveOf(const FlyInput& input, const PadFlight& pad, bool drone, float wheel, float seconds, const FlyPose& camera,
                      const FlyTuning& tuning) {
  LightMove out;
  FlyInput asked;
  asked.forward = input.forward;
  asked.right = input.right + pad.right;
  asked.up = input.up;
  if (drone) {   // that layout has up and down on a stick of its own, and in and out on the other
    asked.ahead = pad.ahead;
    asked.up += pad.up;
  } else {
    asked.up += pad.forward;
    asked.forward += pad.up;
  }
  asked.speed_scale = pad.fast && input.speed_scale == 1.0f ? kPadFaster : input.speed_scale;
  // Seen from where the camera stands: the step it would make itself.
  FlyPose from;
  from.yaw = camera.yaw;
  from.pitch = camera.pitch;
  const float step = std::clamp(seconds, 0.0f, 0.1f);
  FlyPose to = StepFly(from, asked, step, tuning);
  if (wheel != 0) {
    FlyInput in;
    in.forward = wheel > 0 ? 1.0f : -1.0f;
    FlyTuning notch = tuning;
    notch.speed = 1;
    to = StepFly(to, in, std::abs(wheel) * kNotch, notch);
  }
  for (int i = 0; i < 3; ++i) out.metres[i] = to.position[i];
  out.turn = -(input.turn * tuning.radians_per_count + pad.turn * step);
  out.tilt = input.look_up * tuning.radians_per_count + pad.look_up * step;
  out.roll = std::clamp(input.roll + pad.roll, -1.0f, 1.0f) * tuning.roll_rate * step;
  return out;
}

void FlyLight(Item* light, const LightAim& now, const LightMove& move, const SubjectAt& at) {
  float position[3];
  for (int i = 0; i < 3; ++i) position[i] = now.position[i] + move.metres[i];
  if (light->light_target != 0 || light->light_shape == LightShape::Point) {
    MoveLight(light, position, at);
  } else {
    PutLight(light, position, now.yaw + move.turn, std::clamp(now.pitch + move.tilt, -kTiltMost, kTiltMost), at);
  }
  if (light->light_shape == LightShape::Soft && move.roll != 0) {
    light->light_roll = static_cast<float>(std::remainder(static_cast<double>(light->light_roll + move.roll * kDegrees), 360.0));
  }
}

LightMove LightHands::Take() {
  const LightMove out = on_ ? moved_ : LightMove{};
  on_ = true;
  silent_ = 0;
  moved_ = {};
  return out;
}

void LightHands::Let() {
  on_ = false;
  silent_ = 0;
  moved_ = {};
}

bool LightHands::Step(float seconds) {
  if (!on_) return false;
  silent_ += std::clamp(seconds, 0.0f, 0.1f);
  if (silent_ > kKept) Let();
  return on_;
}

}  // namespace gta6d
