#pragma once

// The stretches in which nobody saw somebody a recording brought (Item::away). Each begins where one of their takes or rides ends
// and lasts to where the next one begins: an end at a take goes where that take goes, one at a ride stays with the ride, which
// keeps to its vehicle's drive.

#include <vector>

#include "core/film.h"

namespace gta6d {

// Nobody saw the actor from the frame `from` up to `until`, when they were seen again. Their takes and rides are in place: on a seat
// they are there for as long as that ride lasts, also unseen.
void NobodySaw(Item* actor, int from, int until);
// Whether that was right before the ride, or right after it: they were found on the seat then, or lost sight of on it, and
// never got in or out.
bool FoundOnTheSeat(const Item& actor, const Ride& ride);
bool LostOnTheSeat(const Item& actor, const Ride& ride);

// Everything the actor does was moved by so many frames (core/actor_copy.h ShiftPerformances). Moved back, they are what they were.
void ShiftAway(Item* actor, int by);
// The actor's walks, still as they were, are about to be `now`.
void CarryAway(Item* actor, const std::vector<Walk>& now, int fps);
// The film is cut to its frames from `first` up to `end`, which is left out. Who was not seen again before that is gone for good.
void TrimAway(Item* actor, int first, int end);
// The actor had the rides `were`, and has none of them any more: nobody sees them for as long as one next to such a stretch was.
void AwayWithoutRides(Item* actor, const std::vector<Ride>& were);
void AwayToFrameRate(Item* actor, int from_fps, int to_fps);

}  // namespace gta6d
