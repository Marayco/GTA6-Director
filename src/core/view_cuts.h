#pragma once

// Where a view cuts: the game's own scenes and a change of the person played cut from camera to camera, and a player view
// (core/film.h PlayedView) has only the moment before and the one after. Between those two there is nothing to fly through.

#include <cstddef>
#include <vector>

#include "core/camera_path.h"
#include "core/film.h"

namespace gta6d {

// Of each moment of a player view whether the view cuts to it: further from the one before than anything moves in the time
// between, and than it moved before and after. `rate`: frames a second.
std::vector<bool> CutsInto(const std::vector<PlayedView>& played, double rate);

// The place the path cuts to next after `from` and up to `until` (seconds), when that is at least `apart` metres from where
// it is held before; `at` when. False when there is none.
bool NextFarCut(const CameraPath& path, float from, float until, float apart, float place[3], float* at);

}  // namespace gta6d
