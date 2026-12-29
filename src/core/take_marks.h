#pragma once

// Frames of the shot that belong to an actor's takes without being a part of the actor: what blew up in one (core/world_blasts.h),
// how far a door of the world was open (core/world_doors.h). They go along with their take, and away with it, by the same rules as
// what was fired in it (core/take_gun.h). What happened in a ride goes with the vehicle's recorded drive instead.

#include <vector>

#include "core/film.h"
#include "core/walk_plan.h"

namespace gta6d {

inline constexpr int kFrameGone = -1;

// The walks of the actor were `was` and are `now`: where each of the frames is then, kFrameGone for one that went with its take.
std::vector<int> CarryFrames(const std::vector<int>& frames, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps);
// A take goes on the track of `actor`, which is as it was before that, by PlaceTake with the same `take`: where the frames there
// are then, and after them those of the take itself, `taken`, counted from its first.
std::vector<int> PlaceFrames(const Item& actor, const std::vector<int>& frames, const Walk& take, const std::vector<int>& taken, int fps,
                             const GaitTable& gaits, const WalkRestart* restart = nullptr);

// The vehicle of the one of `rides` that a frame is in; 0 for on foot.
int RideOf(int frame, const std::vector<Ride>& rides);
// The drives of a vehicle were `was` and are `now`: whether its recorded one is gone, and else by how many frames it went on. A
// vehicle has one of those: a recording takes the place of all it had. Without one there is nothing to go with it.
struct DriveMoved {
  bool gone = false;
  int by = 0;
};
DriveMoved RecordedDriveMoved(const std::vector<Drive>& was, const std::vector<Drive>& now);
// Whether the shot has the actor whose take brought something, and the vehicle that was in: 0 for nobody's, and for on foot. Hidden,
// they are there yet.
bool HasWhose(const Shot& shot, int by, int ride);

}  // namespace gta6d
