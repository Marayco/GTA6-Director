#pragma once

// The lock the game's natives take round what they read, and others some of its routines take, of Xbox Series 1.0.2.1.
//
//   game+0x4B40      takes one (lock)       game+0x4D9DAB0  gives it back (lock)
//   game+0x526E340   the ped of an entity's reference, its index at +0x9C
//   game+0x4DA10F0   part 0x46 of the ped by that index, null when it has none
//   game+0x4DD7540   part 0x47, the same way
//
// On the game's script thread, as the natives.

#include "core/kept_lock.h"
#include "plugin/natives.h"

namespace gta6d::game_lock {

// Where each lies in the image. A routine that takes several takes them in this order.
enum class Lock : uint32_t {
  Natives = 0x0AAD44E0,   // every native's
  Tasks = 0x07612D90,     // the clearing and giving of tasks
  Dressing = 0x07895AB8,  // the looks as they are built, tied to a ped and taken off
  Looks = 0x07895A98,     // the looks' files
};

// Whether the game's routines are where they are known. Where not, nothing here is looked at or given back.
bool Known();
// The lock as it is now; nobody's where the game's routines are not known.
LockSeen Look(Lock lock = Lock::Natives);
// After a native or routine that faulted: gives back what it took of the lock since `before`. Returns how often. Of
// several the last in the order above goes first.
uint32_t GiveBack(const LockSeen& before, Lock lock = Lock::Natives);
// Calls `what` with the natives' lock taken, and gives it back. False when that faulted, which ends it where it was, or
// when the game's routines are not known and it was not called. Nothing in it may need its destructor.
bool Under(void (*what)(void*), void* with);

// Whether the reference is to a ped; false as well where the game's routines are not known. The natives about peds do not
// say: of a wall IS_PED_HUMAN and IS_PED_DEAD_OR_DYING both give true.
bool IsPed(const natives::Entity& entity);

// Whether IS_PED_ON_FOOT may be asked of the ped: it reads part 0x46 of one with a part 0x47 and does not look whether it
// is there. This avoids the usual case only: the game can take a part away right after the look, and then GiveBack is what
// keeps it running. True as well where the game's routines are not known.
bool HasFooting(const natives::Entity& ped);
// The same of IS_ENTITY_IN_AIR, which reads part 0x46 of one without a part 0x47 too.
bool MayAskInAir(const natives::Entity& ped);

}  // namespace gta6d::game_lock
