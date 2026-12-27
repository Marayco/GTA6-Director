#pragma once

// The lock the game's natives take round what they read, game+0xAAD44E0 of Xbox Series 1.0.2.1.
//
//   game+0x4B40      takes it (lock)        game+0x4D9DAB0  gives it back (lock)
//   game+0x526E340   the ped of an entity's reference, its index at +0x9C
//   game+0x4DA10F0   a part of the ped, by that index: IS_PED_ON_FOOT reads it and does not look whether there is one
//
// On the game's script thread, as the natives.

#include "core/kept_lock.h"
#include "plugin/natives.h"

namespace gta6d::game_lock {

// The lock as it is now; nobody's where the game's routines are not known.
LockSeen Look();
// After a native that faulted: gives back what it took of the lock since `before`. Returns how often.
uint32_t GiveBack(const LockSeen& before);

// Whether IS_PED_ON_FOOT may be asked of the ped: somebody far off or just made can be without the part it reads, and it
// faults on them. True as well where the game's routines are not known.
bool HasFooting(const natives::Entity& ped);

}  // namespace gta6d::game_lock
