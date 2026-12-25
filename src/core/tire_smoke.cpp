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

}  // namespace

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
