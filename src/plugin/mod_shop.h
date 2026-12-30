#pragma once

// What the game's mod shop offers a vehicle (core/vehicle_shop.h): the slots its model has and the parts each takes,
// as the game lists them, read through the game's own routines the way Kerosene's Mod Shop does (its src/vehmods.cpp
// and src/vehshop.cpp, from Gamen0ut's pull request #133 and issue #128 by fraustiz): the vehicle's record from its
// reference, its ECS handle at +0x9C, then the list of its slots and the list for a slot, each into the game's
// { capacity, count, data } and freed with the game's own free. Build 1.0.2.1 only: each routine's first bytes are
// checked once, and every call is guarded; a fault switches the reading off until the plugin is loaded again.
// A paint's colour is asked of the game (0xCC9674C536710C5C, _GET_PURCHASABLE_PAINT_RGB, as Kerosene asks it).
// The names are Kerosene's (data/vehicle_parts.txt, packed in as PARTS).

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/health.h"
#include "core/vehicle_shop.h"
#include "plugin/natives.h"

namespace gta6d::mod_shop {

// Whether this build has the routines; false with the reason.
bool Can(std::string* why);

// On the script thread: the vehicle's slots of a look with what the game offers in each, named. The colours are not
// asked here (AskColours). False with the reason when it cannot be read.
bool Read(const natives::Entity& vehicle, VehicleShop* shop, std::string* why);

// On the script thread: the vehicle's ECS handle (its record's +0x9C), or false when the game has no such vehicle
// or this build is not the one read.
bool EcsOf(const natives::Entity& vehicle, uint32_t* ecs);

// On the script thread: the kit a vehicle has and the preset it was made with. No native says the preset: it is read where
// this build's game keeps it, and so it is only worth something with the kit as the game gives it (game::ModKitOf).
bool PresetOf(const natives::Entity& vehicle, uint32_t* kit, uint32_t* preset);

// On the script thread: clears the game's per-slot lock bits on a vehicle's mods record for each slot hash in `slots`,
// so paint or part slots locked by a preset accept fittings. False when this build does not match, the vehicle has no
// mods record, or a call faulted.
bool UnlockSlots(const natives::Entity& entity, const uint32_t* slots, size_t count);

// On the script thread: asks the game the colour of at most `most` parts of the shop not asked before (each part is
// asked once a session) and fills in those known; the slots of colours are then put in the colour wheel's order.
// Returns how many are still to be asked.
size_t AskColours(VehicleShop* shop, size_t most);

// How it stands, for plugin/health.h: from any thread, and nothing is tried by it.
health::Part Health();

}  // namespace gta6d::mod_shop
