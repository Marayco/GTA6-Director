#pragma once

// The game's own vehicles that a recording had the person in, or somebody who goes with them (core/games_car.h): whose they
// were as it ended, before the camera is on and the film moves anything.

#include <vector>

#include "core/vehicle_parts.h"
#include "plugin/natives.h"
#include "plugin/record.h"

namespace gta6d::games_cars {

// As a recording ends, before the camera comes on: reads them on the script thread. Waits for that a moment.
void SeeThem(const record::Played& played);
// Whether the film may take it over. Not one a script of the game has, nor one the game said nothing of. Any thread.
bool FilmMayHave(const natives::Entity& car);
// The look it had then; none for one the film may have, which is read once it is the film's. Any thread.
std::vector<VehiclePart> LookOf(const natives::Entity& car);

}  // namespace gta6d::games_cars
