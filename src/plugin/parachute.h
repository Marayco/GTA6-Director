#pragma once

// A person's parachute in the game (core/chute.h): how it is with it, asked while a recording runs, and the bag and the
// canopy an actor has when its take does (plugin/props.h).
//
// On the script thread.

#include <string>
#include <vector>

#include "core/chute.h"
#include "plugin/natives.h"
#include "plugin/props.h"

namespace gta6d::parachute {

// The game's number for a person: -1 none, 0 on the back, 1 opening, 2 open, 3 landing or falling with it; below -1 when
// it cannot be asked.
int Number(const natives::Entity& ped);
ChuteState Now(const natives::Entity& ped);
// What an actor should have fastened to it now. Both are made as soon as one is in use, and seen when they are.
void AddWants(const natives::Entity& ped, ChuteState now, std::vector<props::Want>* wants);
// How a person is in the air, as JSON: the number, falling, limp, fastened to something, and how it is turned.
std::string State(const natives::Entity& ped);

}  // namespace gta6d::parachute
