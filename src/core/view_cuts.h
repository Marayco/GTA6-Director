#pragma once

// Where a view cuts: the game's own scenes and a change of the person played cut from camera to camera, and a player view
// (core/film.h PlayedView) has only the moment before and the one after. Between those two there is nothing to fly through.

#include <cstddef>
#include <vector>

#include "core/camera_path.h"
#include "core/film.h"

namespace gta6d {

// Of each moment of a player view whether the view cuts to it: further from the one before than anything moves in the time
// between, and than it moved before and after; or, however near, turned in that one step many times faster than in those
// beside it, or zoomed so and turned as well. `rate`: frames a second.
std::vector<bool> CutsInto(const std::vector<PlayedView>& played, double rate);

// The place the path cuts to next after `from` and up to `until` (seconds), when that is at least `apart` metres from where
// it is held before; `at` when. False when there is none.
bool NextFarCut(const CameraPath& path, float from, float until, float apart, float place[3], float* at);

// Whether the view of the path at `now` is to be told to the game as a cut (core/cut_told.h). `shown`: the moment its last
// view was of (seconds, as `now`), below 0 when the view was not the path's till now. `ran`: the film came from there by
// itself, played or made into a video, and only a cut of the path's own on that way counts, however fast a shot flies. Else
// the playhead was moved, or went round its loop: each step of a drag is one, as 60 cm can lead from a dark room to the sun.
bool CutsTo(const CameraPath& path, double shown, double now, bool ran);

}  // namespace gta6d
