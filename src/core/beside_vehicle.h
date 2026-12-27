#pragma once

// Where a body goes that came to rest on a vehicle or against it (plugin/kept_falls.cpp): beside it, as far as it takes for
// none of it to be over the vehicle. The vehicle may stand somewhere else at another moment of the film.

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace gta6d {

// A vehicle seen from above: its middle, the way it points (radians, along (-sin h, -cos h)) and half its size, metres.
struct VehicleBox {
  float x = 0, z = 0;
  float heading = 0;
  float half_width = 0, half_length = 0;
};
using FlatPoint = std::array<float, 2>;   // x, z

// Where a point is within the box's axes: across and along.
inline FlatPoint WithinBox(const VehicleBox& box, const FlatPoint& point) {
  const float x = point[0] - box.x, z = point[1] - box.z, s = std::sin(box.heading), c = std::cos(box.heading);
  return {x * c - z * s, -x * s - z * c};
}
inline bool OverBox(const VehicleBox& box, const std::vector<FlatPoint>& body, float room = 0) {
  return std::any_of(body.begin(), body.end(), [&](const FlatPoint& point) {
    const FlatPoint at = WithinBox(box, point);
    return std::fabs(at[0]) < box.half_width + room && std::fabs(at[1]) < box.half_length + room;
  });
}

// The ways (x, z) by which all of a body gets out of `box`, `room` metres from it, to one of its four sides, the shortest
// first; none that ends over another of the boxes.
inline std::vector<FlatPoint> WaysBeside(const VehicleBox& box, const std::vector<VehicleBox>& others, const std::vector<FlatPoint>& body, float room) {
  std::vector<FlatPoint> ways;
  if (body.empty()) return ways;
  FlatPoint least = WithinBox(box, body.front()), most = least;
  for (const FlatPoint& point : body) {
    const FlatPoint at = WithinBox(box, point);
    for (size_t i = 0; i < 2; ++i) {
      least[i] = std::min(least[i], at[i]);
      most[i] = std::max(most[i], at[i]);
    }
  }
  const float s = std::sin(box.heading), c = std::cos(box.heading);
  const auto add = [&](float across, float along) {
    const FlatPoint way{across * c - along * s, -across * s - along * c};
    std::vector<FlatPoint> moved = body;
    for (FlatPoint& point : moved) point = {point[0] + way[0], point[1] + way[1]};
    if (std::none_of(others.begin(), others.end(), [&](const VehicleBox& other) { return OverBox(other, moved); })) ways.push_back(way);
  };
  add(box.half_width + room - least[0], 0);
  add(-box.half_width - room - most[0], 0);
  add(0, box.half_length + room - least[1]);
  add(0, -box.half_length - room - most[1]);
  std::stable_sort(ways.begin(), ways.end(), [](const FlatPoint& a, const FlatPoint& b) { return std::hypot(a[0], a[1]) < std::hypot(b[0], b[1]); });
  return ways;
}

}  // namespace gta6d
