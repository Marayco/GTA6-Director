#pragma once

// What goes along with a vehicle's recorded drive when its bar is moved on the timeline, besides the doors and the things of the
// world it went through (core/world_doors.h, core/world_things.h): the vehicle's explosions in it.
//
// Always worked out from the film as it was before the edit under way (Document::ShotBefore), not from one step of a drag to the
// next: held on another cue's frame in the middle of one, they are what they were once the bar is back.

#include <vector>

#include "core/film.h"

namespace gta6d {

// The explosions of `vehicle` once its drives are `now`: those in the recorded drive go where that goes, and the recording's own
// (Drive::blown) goes away with it. One the person set outside it stays, and so does any of theirs when the drive is taken out.
std::vector<VehicleCue> CarryRideCues(const Item& vehicle, const std::vector<Drive>& now, int fps);
// In the document, before the vehicle's drives are set to `now` in the same step.
void CarryRideCues(Document* doc, int vehicle, const std::vector<Drive>& now, const char* label, const char* gesture);

}  // namespace gta6d
