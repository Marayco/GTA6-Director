#pragma once

// A camera turned to somebody's face, chest or hand (CameraRig::Watch), or mounted on it (CameraRig::Eyes): Item::camera_bone.
//
// Where that is only the game knows, so in each tick the view the camera's path gives is turned to it, or put on it. Which view
// that is matters: the flight draws a view the film puts there with its next step only (plugin/fly.h Coming). Taken from the
// step before it, the path's was put back in every tick, and the camera never left the place it had begun at.

#include <cmath>

#include "core/camera_rig.h"

namespace gta6d {

// The view `position`, `angles` (heading and pitch, radians) turned to a point of somebody, or mounted ahead of it by where it
// looks. False, and as it was, for one that stands in the point it is to look at.
inline bool AtTheBone(CameraRig rig, const float point[3], float position[3], float angles[3]) {
  if (rig == CameraRig::Watch) {
    const float x = point[0] - position[0], y = point[1] - position[1], z = point[2] - position[2];
    if (std::hypot(x, y, z) < kNearestWatch) return false;
    angles[0] = std::atan2(-x, -z);
    angles[1] = std::atan2(y, std::hypot(x, z));
    return true;
  }
  const float forward = kEyeAhead * std::cos(angles[1]);
  position[0] = point[0] - forward * std::sin(angles[0]);
  position[1] = point[1] + kEyeAhead * std::sin(angles[1]);
  position[2] = point[2] - forward * std::cos(angles[0]);
  return true;
}

}  // namespace gta6d
