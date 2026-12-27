#pragma once

// The gun of the takes on an actor's track (Item::gun, core/gunplay.h; Walk::take). A take recorded for an actor brings what
// the person held, aimed at and fired in it. What was done with the gun in a take belongs to that take: it goes along when the
// take is moved in time, and goes with it when the take is removed.

#include <string>
#include <vector>

#include "core/film.h"
#include "core/gunplay.h"
#include "core/walk_plan.h"

namespace gta6d {

// The walks of an actor were `was` and are `now`: what its gun did in each take of them goes where that take went, or away with
// one that is not there any more. What is in the hand outside the takes goes with none of them: a gap between two that closes
// and opens again has in it what it had. With the last take gone, and no aim or shot outside the takes, the gun is empty, and
// the weapon the actor was given counts again (Item::weapon). Nothing changes when no take moved. `actor` is whose gun it is, for
// the weapon it was given and its performances; without it these are what the gun tells of them.
void CarryGun(Gunplay* gun, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps, const Item* actor = nullptr);

// Puts a take on an actor's track (PlaceWalk) with `gun`, its frames counted from the take's first: it is played from where the
// take begins once it has found its place among the others, in place of what the actor's gun did there, and what those pushed
// along did with the gun goes with them. Outside the takes the actor holds what its gun says for there, else the weapon it was
// given (Item::weapon). One that was given none keeps what a take left in its hand, and has the first take's first weapon in it
// until then, or nothing when it does something before. Returns the take's index.
int PlaceTake(Item* actor, Walk take, const Gunplay& gun, int fps, const GaitTable& gaits, const WalkRestart* restart = nullptr);

// Gives an actor a weapon (Item::weapon; core/weapon_names.h kUnarmed for empty hands): it holds that everywhere outside its takes.
void GiveWeapon(Item* actor, const std::string& weapon, int fps);

}  // namespace gta6d
