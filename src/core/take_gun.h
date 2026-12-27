#pragma once

// The gun of the takes on an actor's track (Item::gun, core/gunplay.h; Walk::take). A take recorded for an actor brings what
// the person held, aimed at and fired in it. What was done with the gun in a take belongs to that take: it goes along when the
// take is moved in time, and goes with it when the take is removed.

#include <vector>

#include "core/film.h"
#include "core/gunplay.h"
#include "core/walk_plan.h"

namespace gta6d {

// Puts `taken`, whose frames count from its first, on `gun` from `start` on for `frames` frames, in place of what the gun held,
// aimed at and fired there. Before it and after it the gun is as it was: an aim over an edge keeps the part outside, and what
// was in the hand at the end is in it again. A gun that never held a weapon holds the last one of `taken` from then on, and its
// first one before (HeldAt), unless it says that the hand is empty.
void PlaceGun(Gunplay* gun, const Gunplay& taken, int start, int frames);

// The walks of an actor were `was` and are `now`: what its gun did in each take of them goes where that take went, or away with
// one that is not there any more. Nothing changes when no take moved.
void CarryGun(Gunplay* gun, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps);

// Puts a take on an actor's track (PlaceWalk) with `gun`, its frames counted from the take's first: it is played from where the
// take begins once it has found its place among the others, and what those pushed along did with the gun goes with them.
// Outside the take the actor holds what it did: its own gun's weapon, the one it was given (Item::weapon), or nothing when it
// does something before. One that only stands until then has the take's first weapon in its hand from the start. Returns the
// take's index.
int PlaceTake(Item* actor, Walk take, const Gunplay& gun, int fps, const GaitTable& gaits, const WalkRestart* restart = nullptr);

}  // namespace gta6d
