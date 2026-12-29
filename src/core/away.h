#pragma once

// The stretches in which nobody saw somebody a recording brought (Item::away). Each begins where one of their takes or rides ends
// and lasts to where the next one begins: an end at a take goes where that take goes, one at a ride stays with the ride, which
// keeps to its vehicle's drive. And those in which the game had not a vehicle that is no passer-by (core/vehicle_there.h).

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

// When a vehicle of a shot's `items` is out of the scene, whatever its recorded drive does: it was not in the game then (Item::away).
// Where the person has it drive in such a stretch, or before it once its recorded drive is over, it is there all through it. And it is
// there for whoever is in the scene all along, from the frame they get in and up to the one they get out at: its drive was moved, and
// their rides stay. Who sits in it from the film's first frame on comes with it, and who does so to the last goes with it.
std::vector<Away> AwayOf(const std::vector<Item>& items, const Item& vehicle);
bool NotThere(const std::vector<Item>& items, const Item& vehicle, double frame);
bool IsAway(const std::vector<Away>& away, double frame);
// The stretches of a vehicle whose drives were `was` and are `now`: they go with its recorded drive, and there are none without it.
std::vector<Away> AwayWithDrives(std::vector<Away> away, const std::vector<Drive>& was, const std::vector<Drive>& now);

}  // namespace gta6d
