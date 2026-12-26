#include "core/scene_props.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gta6d {
namespace {

constexpr float kDegree = 3.14159265358979f / 180.0f;
constexpr char kUntitled[] = "Prop";   // the name of one whose model has none

// A point of the box from the prop's origin, turned as the game turns an entity: about its length, about its side, then
// to its heading (the game's axes).
void Turned(const float point[3], float heading, const float tilt[2], float out[3]) {
  const float cp = std::cos(tilt[0] * kDegree), sp = std::sin(tilt[0] * kDegree);
  const float cr = std::cos(tilt[1] * kDegree), sr = std::sin(tilt[1] * kDegree);
  const float ch = std::cos(heading * kDegree), sh = std::sin(heading * kDegree);
  const float x = point[0] * cr + point[2] * sr;
  const float up = point[2] * cr - point[0] * sr;
  const float y = point[1] * cp - up * sp;
  out[0] = x * ch - y * sh;
  out[1] = x * sh + y * ch;
  out[2] = point[1] * sp + up * cp;
}

void Corner(const PropBox& box, int index, float out[3]) {
  constexpr bool kAcross[4] = {false, true, true, false};
  constexpr bool kAlong[4] = {false, false, true, true};
  out[0] = kAcross[index % 4] ? box.high[0] : box.low[0];
  out[1] = kAlong[index % 4] ? box.high[1] : box.low[1];
  out[2] = index >= 4 ? box.high[2] : box.low[2];
}

}  // namespace

int PropsIn(const Shot& shot) {
  return static_cast<int>(
      std::count_if(shot.items.begin(), shot.items.end(), [](const Item& item) { return item.kind == ItemKind::Prop; }));
}

bool UsableBox(const PropBox& box) {
  float most = 0;
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(box.low[i]) || !std::isfinite(box.high[i])) return false;
    const float size = box.high[i] - box.low[i];
    if (size < 0 || size > 500.0f || std::fabs(box.low[i]) > 500.0f) return false;
    most = std::max(most, size);
  }
  return most > 0.001f;
}

float FootBelowOrigin(const PropBox& box, const float tilt[2]) {
  float lowest = 0;
  for (int i = 0; i < 8; ++i) {
    float corner[3], at[3];
    Corner(box, i, corner);
    Turned(corner, 0, tilt, at);
    lowest = i == 0 ? at[2] : std::min(lowest, at[2]);
  }
  return -lowest;
}

void PropCorners(const PropBox& box, const float position[3], float heading, const float tilt[2], float corners[8][3]) {
  const float foot = FootBelowOrigin(box, tilt);
  for (int i = 0; i < 8; ++i) {
    float corner[3], at[3];
    Corner(box, i, corner);
    Turned(corner, heading, tilt, at);
    // The game's x, y (north) and z (up) are the director's x, -z and y.
    corners[i][0] = position[0] + at[0];
    corners[i][1] = position[1] + foot + at[2];
    corners[i][2] = position[2] - at[1];
  }
}

float PropHit(const PropBox& box, const float position[3], float heading, const float tilt[2], const float from[3],
              const float along[3], float grown) {
  // The line in the prop's own axes: its three axes are where one step along each of them comes to.
  float axes[3][3];
  for (int i = 0; i < 3; ++i) {
    const float unit[3] = {i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f};
    Turned(unit, heading, tilt, axes[i]);
  }
  const float start[3] = {from[0] - position[0], position[2] - from[2],
                          from[1] - position[1] - FootBelowOrigin(box, tilt)};
  const float way[3] = {along[0], -along[2], along[1]};
  float enters = 0, leaves = 1e9f;
  for (int i = 0; i < 3; ++i) {
    const float s = start[0] * axes[i][0] + start[1] * axes[i][1] + start[2] * axes[i][2];
    const float w = way[0] * axes[i][0] + way[1] * axes[i][1] + way[2] * axes[i][2];
    const float low = box.low[i] - grown, high = box.high[i] + grown;
    if (std::fabs(w) < 1e-6f) {
      if (s < low || s > high) return -1;
      continue;
    }
    const float a = (low - s) / w, b = (high - s) / w;
    enters = std::max(enters, std::min(a, b));
    leaves = std::min(leaves, std::max(a, b));
  }
  return enters <= leaves ? enters : -1;
}

bool VehicleBeforeProp(VehicleSize size, const float position[3], float heading, const float origin[3],
                       const float direction[3], float vehicle, float prop) {
  if (vehicle < 0 || vehicle >= prop) return false;
  const PropBox body{{-size.width / 2, -size.length / 2, 0}, {size.width / 2, size.length / 2, kVehicleUpright}};
  constexpr float kUpright[2] = {0, 0};
  const float meets = PropHit(body, position, heading / kDegree, kUpright, origin, direction, 0);
  return meets >= 0 && meets < prop;
}

float ClampTilt(float degrees) { return std::isfinite(degrees) ? std::clamp(degrees, -180.0f, 180.0f) : 0.0f; }

std::string FreePropName(const Shot& shot, const std::string& title) {
  const std::string base = title.empty() ? std::string(kUntitled) : title;
  const auto used = [&](const std::string& name) {
    return std::any_of(shot.items.begin(), shot.items.end(),
                       [&](const Item& item) { return item.kind == ItemKind::Prop && item.name == name; });
  };
  if (!used(base)) return base;
  for (int number = 2;; ++number) {
    const std::string name = base + " (" + std::to_string(number) + ")";
    if (!used(name)) return name;
  }
}

bool IsGivenPropName(const std::string& name, const std::string& title) {
  const std::string base = title.empty() ? std::string(kUntitled) : title;
  if (name == base) return true;
  const std::string open = base + " (";
  if (name.size() < open.size() + 2 || name.compare(0, open.size(), open) != 0 || name.back() != ')') return false;
  return std::all_of(name.begin() + static_cast<std::ptrdiff_t>(open.size()), name.end() - 1, [](char c) { return c >= '0' && c <= '9'; });
}

std::string PropSizeText(const PropBox& box) {
  const auto metres = [](float size) {
    char text[32];
    std::snprintf(text, sizeof(text), size < 0.1f ? "%.2f" : size < 99.0f ? "%.2g" : "%.0f", static_cast<double>(size));
    return std::string(text);
  };
  return metres(box.high[0] - box.low[0]) + " x " + metres(box.high[1] - box.low[1]) + " m, " + metres(box.high[2] - box.low[2]) + " m high";
}

Item CopyOfProp(const Item& prop, const float offset[3]) {
  Item copy = prop;
  copy.hidden = false;
  copy.locked = false;
  for (int i = 0; i < 3; ++i) copy.position[i] = prop.position[i] + offset[i];
  return copy;
}

}  // namespace gta6d
