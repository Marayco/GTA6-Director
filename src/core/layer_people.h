#pragma once

// Whom a still's layers (core/layers.h) cut out of a scene: its people and its vehicles. All else in the film is scenery and
// stays in every layer as it is in the picture: the props placed in the scene, and its lights, also one that goes with
// someone who is cut out.

#include <set>
#include <vector>

#include "core/film.h"
#include "core/walk_plan.h"

namespace gta6d {

// By item, at a frame of the scene (Document::scene_time): those of `who` (none: everyone) who are in it to be seen, and
// whoever rides in or stands on such a vehicle. By the scene's time a freeze holds them in their seats.
std::set<int> CutOutAt(const Shot& shot, const std::vector<int>& who, double frame, int fps, const GaitTable& gaits);

}  // namespace gta6d
