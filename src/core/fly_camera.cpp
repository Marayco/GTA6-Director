#include "core/fly_camera.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {

struct Axes {
  float right[3];
  float up[3];
  float back[3];
};

constexpr float kTurn = 6.28318530718f;
constexpr float kSlowest = 0.1f;        // metres a second
constexpr float kFastest = 400.0f;
constexpr float kFaster = 1.25f;        // one press of the faster key
constexpr float kDegreesPerNotch = 2.0f;
constexpr float kUsualFov = 55.0f;

// The axes of a view with no roll: the right axis is level.
Axes LevelAxesOf(const FlyPose& pose) {
  const float sy = std::sin(pose.yaw), cy = std::cos(pose.yaw);
  const float sp = std::sin(pose.pitch), cp = std::cos(pose.pitch);
  Axes a;
  // The view is -back, so looking up (positive pitch) tips the back axis down.
  a.back[0] = sy * cp;
  a.back[1] = -sp;
  a.back[2] = cy * cp;
  a.right[0] = cy;
  a.right[1] = 0;
  a.right[2] = -sy;
  // up = back x right, which keeps right x up = back.
  a.up[0] = a.back[1] * a.right[2] - a.back[2] * a.right[1];
  a.up[1] = a.back[2] * a.right[0] - a.back[0] * a.right[2];
  a.up[2] = a.back[0] * a.right[1] - a.back[1] * a.right[0];
  return a;
}

// The axes of the view as it is drawn: the level axes turned about the view by the roll.
Axes AxesOf(const FlyPose& pose) {
  const Axes level = LevelAxesOf(pose);
  if (pose.roll == 0) return level;
  const float s = std::sin(pose.roll), c = std::cos(pose.roll);
  Axes a = level;
  for (int i = 0; i < 3; ++i) {
    a.right[i] = c * level.right[i] - s * level.up[i];
    a.up[i] = s * level.right[i] + c * level.up[i];
  }
  return a;
}

}  // namespace

FlyPose ReadFlyMatrix(const float matrix[16]) {
  FlyPose pose;
  pose.position[0] = matrix[12];
  pose.position[1] = matrix[13];
  pose.position[2] = matrix[14];
  const float bx = matrix[8], by = matrix[9], bz = matrix[10];
  const float length = std::sqrt(bx * bx + by * by + bz * bz);
  if (length > 1e-6f) {
    pose.pitch = -std::asin(std::max(-1.0f, std::min(1.0f, by / length)));
    // Looking straight up or down leaves no heading in the back axis; take it from the
    // right axis, which is level by construction.
    if (std::fabs(bx) + std::fabs(bz) > 1e-4f * length) {
      pose.yaw = std::atan2(bx, bz);
    } else {
      pose.yaw = std::atan2(-matrix[2], matrix[0]);
    }
    // The roll is how far the right axis has turned away from level, about the view.
    const Axes level = LevelAxesOf(pose);
    const float along_right = matrix[0] * level.right[0] + matrix[1] * level.right[1] + matrix[2] * level.right[2];
    const float along_up = matrix[0] * level.up[0] + matrix[1] * level.up[1] + matrix[2] * level.up[2];
    if (std::fabs(along_right) + std::fabs(along_up) > 1e-4f) pose.roll = std::atan2(-along_up, along_right);
  }
  return pose;
}

void WriteFlyMatrix(const FlyPose& pose, float matrix[16]) {
  const Axes a = AxesOf(pose);
  for (int i = 0; i < 3; ++i) {
    matrix[i] = a.right[i];
    matrix[4 + i] = a.up[i];
    matrix[8 + i] = a.back[i];
    matrix[12 + i] = pose.position[i];
  }
}

FlyPose StepFly(const FlyPose& pose, const FlyInput& input, float seconds, const FlyTuning& tuning) {
  FlyPose next = pose;
  next.yaw -= input.turn * tuning.radians_per_count;
  next.pitch += input.look_up * tuning.radians_per_count;
  next.pitch = std::max(-tuning.pitch_limit, std::min(tuning.pitch_limit, next.pitch));
  // Keep the heading in one turn, so hours of flying do not wear its precision down.
  if (next.yaw > kTurn || next.yaw < -kTurn) next.yaw = std::fmod(next.yaw, kTurn);
  if (input.level) {
    next.roll = 0;
  } else if (input.roll != 0) {
    next.roll = std::remainder(next.roll + input.roll * tuning.roll_rate * seconds, kTurn);
  }

  float forward = input.forward, right = input.right, up = input.up, ahead = input.ahead;
  const float length = std::sqrt(forward * forward + right * right + up * up + ahead * ahead);
  if (length > 1.0f) {
    forward /= length;
    right /= length;
    up /= length;
    ahead /= length;
  }
  if (forward != 0 || right != 0 || up != 0 || ahead != 0) {
    // Move along the axes of the view as it is after this step's turn. Rolling the camera
    // does not change where the keys take it: sideways stays level, up stays up.
    const Axes a = LevelAxesOf(next);
    const float distance = tuning.speed * input.speed_scale * seconds;
    for (int i = 0; i < 3; ++i) {
      next.position[i] += (right * a.right[i] - forward * a.back[i]) * distance;
    }
    next.position[0] -= ahead * std::sin(next.yaw) * distance;
    next.position[1] += up * distance;
    next.position[2] -= ahead * std::cos(next.yaw) * distance;
  }
  return next;
}

void GlideMotion::Step(const FlyPose& before, FlyPose* pose, float seconds) {
  if (!(seconds > 0)) return;
  const float dt = std::min(seconds, 0.1f);
  float wanted[3], asked = 0;
  for (int i = 0; i < 3; ++i) {
    wanted[i] = (pose->position[i] - before.position[i]) / seconds;
    asked += wanted[i] * wanted[i];
  }
  // A little slower to start than to stop, so that it does not run far past where the key was let go.
  const float rate = asked > 0 ? 3.2f : 4.2f;
  const float blend = 1.0f - std::exp(-rate * dt);
  float left = 0;
  for (int i = 0; i < 3; ++i) {
    const float was = velocity[i];
    velocity[i] = was + (wanted[i] - was) * blend;
    pose->position[i] = before.position[i] + wanted[i] * dt + (was - wanted[i]) * (blend / rate);
    left += velocity[i] * velocity[i];
  }
  if (!(asked > 0) && left < 1e-6f) Reset();
}

float RollMotion::Step(float roll, float input_roll, bool level, float seconds, float rate) {
  const float dt = std::clamp(seconds, 0.0f, 0.1f);
  if (dt <= 0.0f) return roll;
  const float cmd = std::clamp(input_roll, -1.0f, 1.0f);
  if (cmd != 0.0f) {
    leveling = false;
    const float target = cmd * rate;
    // Respond a little quicker when reversing direction so opposing taps feel natural.
    const float k = (velocity * target < 0.0f) ? 11.5f : 7.5f;
    const float blend = 1.0f - std::exp(-k * dt);
    const float prev = velocity;
    velocity = prev + (target - prev) * blend;
    // Integrate the exact exponential velocity curve over dt so motion is framerate-independent.
    const float delta = target * dt + (prev - target) * (blend / k);
    return std::remainder(roll + delta, kTurn);
  }
  if (level) leveling = true;
  if (leveling) {
    // Critically damped spring back to level (roll = 0).
    constexpr float kLevelRate = 10.0f;
    const float decay = std::exp(-kLevelRate * dt);
    const float slope = velocity + kLevelRate * roll;
    roll = (roll + dt * slope) * decay;
    velocity = (velocity - dt * kLevelRate * slope) * decay;
    if (std::fabs(roll) < 0.0002f && std::fabs(velocity) < 0.001f) {
      roll = 0.0f;
      velocity = 0.0f;
      leveling = false;
    }
    return roll;
  }
  if (velocity == 0.0f) return roll;
  constexpr float kCoastRate = 11.0f;
  const float decay = std::exp(-kCoastRate * dt);
  const float delta = velocity * ((1.0f - decay) / kCoastRate);
  velocity *= decay;
  if (std::fabs(velocity) < 0.001f) velocity = 0.0f;
  return std::remainder(roll + delta, kTurn);
}

void LookMotion::Step(float* yaw, float* pitch, float turn_counts, float look_up_counts, float seconds,
                      float radians_per_count, float pitch_limit, float rate) {
  const float dt = std::clamp(seconds, 0.0f, 0.1f);
  if (dt <= 0.0f) return;
  const bool moved = (turn_counts != 0.0f || look_up_counts != 0.0f);
  if (!active && !moved) return;
  if (!active) {
    target_yaw = *yaw;
    target_pitch = *pitch;
    vel_yaw = 0.0f;
    vel_pitch = 0.0f;
    active = true;
  }
  if (moved) {
    target_yaw = std::remainder(target_yaw - turn_counts * radians_per_count, kTurn);
    target_pitch = std::clamp(target_pitch + look_up_counts * radians_per_count, -pitch_limit, pitch_limit);
  }
  const float decay = std::exp(-rate * dt);
  // Yaw: step along the shortest angular offset to target_yaw.
  const float off_y = std::remainder(*yaw - target_yaw, kTurn);
  const float slope_y = vel_yaw + rate * off_y;
  *yaw = std::remainder(target_yaw + (off_y + dt * slope_y) * decay, kTurn);
  vel_yaw = (vel_yaw - dt * rate * slope_y) * decay;
  // Pitch: critically damped spring clamped to pitch_limit.
  const float off_p = *pitch - target_pitch;
  const float slope_p = vel_pitch + rate * off_p;
  *pitch = std::clamp(target_pitch + (off_p + dt * slope_p) * decay, -pitch_limit, pitch_limit);
  vel_pitch = (vel_pitch - dt * rate * slope_p) * decay;
  if (!moved && std::fabs(std::remainder(*yaw - target_yaw, kTurn)) < 1e-4f && std::fabs(*pitch - target_pitch) < 1e-4f &&
      std::fabs(vel_yaw) < 5e-4f && std::fabs(vel_pitch) < 5e-4f) {
    *yaw = target_yaw;
    *pitch = target_pitch;
    Reset();
  }
}

float WalkMotion::Step(FlyPose* pose, const FlyInput& input, float seconds, float speed) {
  const float dt = std::clamp(seconds, 0.0f, 0.1f);
  if (dt <= 0.0f) return std::clamp(std::hypot(vx, vz) / std::max(0.1f, speed), 0.0f, 1.0f);
  float forward = input.forward + input.ahead, right = input.right, up = input.up;
  const float length = std::sqrt(forward * forward + right * right + up * up);
  if (length > 1.0f) {
    forward /= length;
    right /= length;
    up /= length;
  }
  const float sy = std::sin(pose->yaw), cy = std::cos(pose->yaw);
  // Level right = (cy, 0, -sy), level forward = (-sy, 0, -cy).
  const float move_speed = std::max(0.0f, speed * input.speed_scale);
  const float tx = (right * cy - forward * sy) * move_speed;
  const float ty = up * move_speed;
  const float tz = (-right * sy - forward * cy) * move_speed;
  const bool pushing = (forward != 0.0f || right != 0.0f || up != 0.0f);
  const float k = pushing ? 8.5f : 11.0f;
  const float blend = 1.0f - std::exp(-k * dt);
  const float inv_k = blend / k;
  const auto integrate = [&](float& v, float target, float& coord) {
    const float prev = v;
    v = prev + (target - prev) * blend;
    coord += target * dt + (prev - target) * inv_k;
    if (!pushing && std::fabs(v) < 0.005f) v = 0.0f;
  };
  integrate(vx, tx, pose->position[0]);
  integrate(vy, ty, pose->position[1]);
  integrate(vz, tz, pose->position[2]);
  return std::clamp(std::hypot(vx, vz) / std::max(0.1f, speed), 0.0f, 1.0f);
}

float StepFlySpeed(float metres_per_second, int steps) {
  const float stepped = metres_per_second * std::pow(kFaster, static_cast<float>(steps));
  return std::max(kSlowest, std::min(kFastest, stepped));
}

float StepFlyFov(float degrees, float notches) {
  return std::max(kLongestLens, std::min(kWidestLens, degrees - notches * kDegreesPerNotch));
}

float ShownLens(float degrees) { return std::max(kLongestLens, std::min(kWidestLens, degrees)); }

float FlyLookScale(float degrees) {
  return std::max(kLongestLens / kUsualFov, std::min(1.0f, degrees / kUsualFov));
}

FlyRoute RouteFlyInput(bool in_front, bool right_held, bool editor) {
  FlyRoute route;
  if (!in_front) return route;
  route.steer = right_held;
  route.lens = right_held || !editor;
  return route;
}

FlyTaken TakeAsked(const FlyPose& pose, const FlyAsked& asked) {
  FlyTaken out;
  out.pose = pose;
  out.cuts = asked.move || (asked.place && asked.place_cuts);
  const auto place = [&] {
    out.pose = asked.place_pose;
    out.placed = true;
    out.fov = asked.place_fov;
  };
  const bool place_first = asked.place && asked.move && asked.place_order < asked.move_order;
  if (place_first) place();
  if (asked.move) {
    for (int i = 0; i < 3; ++i) out.pose.position[i] = asked.move_pose.position[i];
    if (asked.move_angles) {
      out.pose.yaw = asked.move_pose.yaw;
      out.pose.pitch = asked.move_pose.pitch;
      out.pose.roll = asked.move_pose.roll;
    }
  }
  if (asked.place && !place_first) place();
  return out;
}

}  // namespace gta6d
