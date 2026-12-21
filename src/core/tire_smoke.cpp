#include "core/tire_smoke.h"

#include <algorithm>
#include <cmath>

#include "core/fly_camera.h"

namespace gta6d {
namespace {

float Ramp(float x) {
  x = std::clamp(x, 0.0f, 1.0f);
  return x * x * (3.0f - 2.0f * x);
}

constexpr int kSamples = 24;   // per second per wheel
constexpr float kRear = 0.29f;  // rear axle offset as a fraction of overall length

}  // namespace

void EmitTireSmoke(const DriveTrack& track, double frame, VehicleSize size, int percent, float linger,
                   std::vector<TireCloud>* clouds, int burnout_start, float burnout_seconds) {
  if (percent <= 0 || track.poses.size() < 2 || track.fps <= 0 || !(frame > track.moves_from)) return;
  const double fps = track.fps;
  const double last = static_cast<double>(track.poses.size() - 1);
  if (frame >= last + linger * fps) return;
  const double now = frame / fps;
  const float axle = size.length * kRear;
  for (double tick = std::floor(now * kSamples); tick >= 0 && tick > (now - linger) * kSamples; --tick) {
    const double at = tick * fps / kSamples;
    if (at < track.moves_from) break;
    if (at >= last) continue;
    // A short central difference smooths sparse recorded keys. Measure the
    // rear axle, which follows the turn even when the nose swings out.
    const double lo = std::max(0.0, at - 0.065 * fps), hi = std::min(last, at + 0.065 * fps);
    const VehiclePose a = TrackAt(track, lo), b = TrackAt(track, hi), p = TrackAt(track, at);
    const float rate = static_cast<float>(fps / (hi - lo));
    const float vx = (b.position[0] - a.position[0]) * rate;
    const float vz = (b.position[2] - a.position[2]) * rate;
    const float sn = std::sin(p.heading), cs = std::cos(p.heading);
    const float lateral = vx * cs - vz * sn;
    const float rear = lateral + axle * (std::sin(b.heading - p.heading) - std::sin(a.heading - p.heading)) * rate;
    const float speed = std::hypot(vx, vz);
    const float slip = std::max(std::fabs(rear), 0.72f * std::fabs(lateral));
    // The drivetrain already produces particles during a burnout.
    if (track.Burning(at) || (burnout_start >= 0 && at >= burnout_start &&
                              at < burnout_start + burnout_seconds * fps)) continue;
    const float slide = Ramp((slip - 0.6f - 0.035f * speed) / 2.5f) * Ramp(speed / 1.4f);
    if (!(slide > 0.001f) || speed > 110.0f) continue;
    const float age = static_cast<float>(now - tick / kSamples);
    const float fade = Ramp(age / 0.065f) * Ramp((1.0f - age / linger) / 0.75f);
    const float radius = 0.34f + 0.98f * std::sqrt(age);
    // Faster cars deposit fewer samples per metre, slow turns overlap heavily.
    const float density = percent * 0.0028f * slide * fade * std::clamp(speed / 5.0f, 0.55f, 2.0f) / (0.6f + radius);
    if (density < 0.0001f) continue;
    for (int side : {-1, 1}) {
      const float seed = static_cast<float>(std::fmod(tick * 13.37 + side * 37.0, 197.0));
      const float across = side * (size.width * 0.42f + age * 0.22f) + std::sin(seed) * 0.16f * age;
      const float back = axle + 0.08f + 0.18f * age;
      const float ground = p.position[1] - kVehicleRest - axle * std::sin(p.pitch);
      const float lift = 0.13f + age * (0.43f + 0.12f * std::cos(seed));
      clouds->push_back({{p.position[0] + sn * back + cs * across, ground + lift,
                          p.position[2] + cs * back - sn * across}, radius, density, age, seed, ground});
    }
  }
}

void ProjectTireSmoke(const CameraView& view, const VehiclePose& car, VehicleSize size,
                      const std::vector<TireCloud>& clouds, std::vector<SmokeSprite>* sprites) {
  if (clouds.empty()) return;
  FlyPose pose;
  pose.yaw = view.yaw;
  pose.pitch = view.pitch;
  pose.roll = view.roll;
  float m[16];
  WriteFlyMatrix(pose, m);
  const float focal = 0.5f / std::tan(std::clamp(view.fov, 1.0f, 179.0f) * 0.00872664626f);
  const auto project = [&](const float* point, float& x, float& y) {
    const auto dot = [&](int i) {
      float d = 0;
      for (int k = 0; k < 3; ++k) d += (point[k] - view.position[k]) * m[i + k];
      return d;
    };
    const float depth = -dot(8);
    const float scale = focal / std::max(0.1f, depth);
    x = dot(0) * scale;
    y = -dot(4) * scale;
    return depth;
  };
  // The game supplies colour only. Project the wheels, shoulders and roof
  // separately so a rear view protects both corners and the rear glass.
  // Use a soft boundary for every puff, including those nearer the lens.
  SmokeSprite body{};
  std::fill_n(body.low, 8, 1e6f);
  std::fill_n(body.high, 8, -1e6f);
  const float sn = std::sin(car.heading), cs = std::cos(car.heading);
  const float roof = std::clamp(size.width * 0.74f, 1.35f, 2.25f);
  const auto section = [&](float back, float half_width, float level) {
    for (int side : {-1, 1}) {
      const float z = back * size.length, x = half_width * side * size.width;
      const float at[] = {car.position[0] + z * sn + x * cs,
                          car.position[1] - kVehicleRest + level * roof - z * std::sin(car.pitch) - x * std::sin(car.bank),
                          car.position[2] + z * cs - x * sn};
      float u, v;
      project(at, u, v);
      constexpr float dx[] = {1, .92388f, .707107f, .382683f, 0, -.382683f, -.707107f, -.92388f};
      constexpr float dy[] = {0, .382683f, .707107f, .92388f, 1, .92388f, .707107f, .382683f};
      for (int i = 0; i < 8; ++i) {
        const float edge = u * dx[i] + v * dy[i];
        body.low[i] = std::min(body.low[i], edge);
        body.high[i] = std::max(body.high[i], edge);
      }
    }
  };
  for (float sign : {-1.0f, 1.0f}) {
    section(sign * 0.36f, 0.46f, 0);
    section(sign * 0.50f, 0.47f, 0.15f);
    section(sign * 0.48f, 0.49f, sign > 0 ? 0.71f : 0.56f);
  }
  section(-0.15f, 0.40f, 1.0f);
  section(0.25f, 0.40f, 1.0f);
  body.feather = std::clamp((body.high[4] - body.low[4]) * 0.19f, 0.002f, 0.06f);
  for (const TireCloud& cloud : clouds) {
    SmokeSprite s = body;
    const float depth = project(cloud.center, s.x, s.y);
    if (!(depth > 0.1f)) continue;
    s.radius = focal * cloud.radius / depth;
    if (std::fabs(s.y) > 0.5f + s.radius) continue;
    s.density = cloud.density * Ramp((depth - 0.1f) / cloud.radius);
    s.age = cloud.age;
    s.seed = cloud.seed;
    // Project local vertical into the billboard to feather the bottom
    // along the road even with camera roll.
    const float height = std::max(0.01f, cloud.center[1] - cloud.ground);
    s.ground_x = m[1] * cloud.radius / height;
    s.ground_y = -m[5] * cloud.radius / height;
    sprites->push_back(s);
  }
}

}  // namespace gta6d
