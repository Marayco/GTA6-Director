#pragma once

#include <vector>

#include "core/drive_plan.h"

namespace gta6d {

struct TireCloud {
  float center[3];
  float radius;
  float density;
  float age;
  float seed;
  float ground;
};

struct DriftTrail {
  VehiclePose pose;
  VehicleSize size;
  std::vector<TireCloud> clouds;
};

// Positions relative to the picture centre in units of picture height.
struct SmokeSprite {
  float x, y, radius, density;
  float age, seed, ground_x, ground_y;
  // Support distances of the projected chassis and cabin along eight
  // axes, matching the pixel shader.
  float low[8], high[8];
  float feather;
};

void ProjectTireSmoke(const CameraView& view, const VehiclePose& car, VehicleSize size,
                      const std::vector<TireCloud>& clouds, std::vector<SmokeSprite>* sprites);

}  // namespace gta6d
