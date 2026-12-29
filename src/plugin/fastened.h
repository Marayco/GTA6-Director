#pragma once

// Somebody on one of the film's vehicles without a seat of the game's, fastened to it at a place (core/vehicle_place.h): on a
// seat a recording had them on and the game does not take them onto, or where they went along in it. They are carried with it
// in the game's own frame, as an actor on a hood or a roof is (KeepPerches), and nothing puts them there from tick to tick.
// The script thread's.

#include <cstdint>

#include "core/film.h"
#include "plugin/natives.h"
#include "plugin/vehicles.h"

namespace gta6d::fastened {

struct Hold {
  uint64_t vehicle = 0;   // the fleet's (plugin/vehicles.h); 0: they are not fastened
  VehiclePlace at;
  float middle = 0;       // how far their middle was over their feet, and the vehicle's origin over the ground
  float rest = 0;
  uint64_t looked = 0;    // GetTickCount64 at the last look whether the game still has them there
};

// With each tick they are to be there. `middle`: how far their middle is over their feet; `rest`: how far the vehicle's origin
// is over the ground under it. True in the tick they are fastened anew.
bool Keep(Hold* hold, const natives::Entity& ped, const vehicles::Vehicle& car, const VehiclePlace& at, float middle, float rest);
// They stay where they are then.
void LetGo(Hold* hold, const natives::Entity& ped);

}  // namespace gta6d::fastened
