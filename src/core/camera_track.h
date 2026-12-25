#pragma once

// A camera of the film as the fly camera flies it: the views at its keys become the path
// the camera is flown along, each key at the time of its frame.

#include "core/camera_path.h"
#include "core/film.h"

namespace gta6d {

CameraView ViewOf(const FlyPose& pose, float fov);
FlyPose PoseOf(const CameraView& view);
// The path through a camera's keys. Empty for anything that is not a camera; a key without
// a view is left out.
CameraPath PathOf(const Item& camera, int fps);

}  // namespace gta6d
