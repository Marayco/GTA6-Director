#pragma once

// What goes along with a vehicle's recorded drive when its bar is moved on the timeline, besides the doors and the things of the
// world it went through (core/world_doors.h, core/world_things.h): the vehicle's explosions in it, and those who ride it, with all
// they do from the moment they get in. Before that they are on foot, where and when they were.
//
// Always worked out from the film as it was before the edit under way (Document::ShotBefore), not from one step of a drag to the
// next: held at the film's start in the middle of one, they are what they were once the bar is back.

#include <vector>

#include "core/film.h"
#include "core/performance_carry.h"

namespace gta6d {

// The explosions of `vehicle` once its drives are `now`: those in the recorded drive go where that goes, and the recording's own
// (Drive::blown) goes away with it. One the person set outside it stays, and so does any of theirs when the drive is taken out.
std::vector<VehicleCue> CarryRideCues(const Item& vehicle, const std::vector<Drive>& now, int fps);
// In the document, before the vehicle's drives are set to `now` in the same step.
void CarryRideCues(Document* doc, int vehicle, const std::vector<Drive>& now, const char* label, const char* gesture);

// The recorded drive of `vehicle` begins `by` frames later. Whoever rides nothing but that vehicle, and only while it drives, gets
// in, sits, gets out, and does all they do after getting in, that much later; earlier, no further than to where the walk before
// the ride ends when they are out of the vehicle again. Who got in rides from the film's second frame at the earliest, which is
// shown as from its start (core/ride.h RidesOf) and still tells that there was a way to the vehicle: let go there, and later moved
// back, they walk to it again. False, and nothing changes, for anybody else.
bool CarryRider(Item* actor, const Item& vehicle, int by, int fps);

// In the document, before the vehicle's drives are set to `now` in the same step, with what blew up and which doors, things and skies
// there were in the riders' walks. Returns the riders that changed.
std::vector<int> CarryRiders(Document* doc, int vehicle, const std::vector<Drive>& now, const char* label, const char* gesture);

// How long the scene has to be for those the edit under way has taken along so far: up to the end of their last walk or performance.
// What was past the film's end before it, as in a film the person made shorter, stays that far past it. 0 when nobody is.
int CarriedEnd(const Document& doc, int vehicle, const char* gesture, const PlanFor& plan_for = {});

}  // namespace gta6d
