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
// Whether a camera that works with an actor flies this value of its keys as the key has it, so that the key's handles on it
// are followed: how it turns towards him, and where it rides, are told from him and run as the key's ease says.
bool FliesValue(CameraRig rig, ViewValue value);
// The handles of a view, on the key at `time` of a path flown at `fps`.
void BendKey(const CameraView& view, CameraRig rig, float time, int fps, CameraPath* path);
// A key put on the path at `frame`, with what the camera sees there. Values with handles run on as they did, on both sides
// of it. False between no two keys and where there is a key.
bool InsertCameraKey(Item* camera, int frame, int fps);
// Whether any of its values runs along a handle at `frame`, between two keys.
bool BentCameraAt(const Item& camera, int frame);

}  // namespace gta6d
