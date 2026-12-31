#pragma once

// What has left a hand or a weapon in the running game: the store of everything that is thrown or shot (Xbox Series 1.0.2.1). The
// native that finds a thrown thing (plugin/throws.cpp) goes on for hand thrown weapons alone and never gives the round of a launcher.
//
//   game+0x99AAF70   where the store is: +0x00 the first record, +0x08 the size of one, +0x0C how many it has room for, +0x28 a state each,
//                    4 bytes, +0x30 the bits that are all set in the state of one that is taken
//     a record       +0x08 its object, of which the low 4 bits are not a part of the address, +0x18 -> +0x20 the hash of its ammunition,
//                    +0x20 flags: bit 0 it was let go. Without that it is on somebody's belt, in a hand or loaded
//     its object     +0x9C its number (plugin/pools.h)
// (Read in the running game from outside, 2026-12-29: 256 places. The round for the next shot is there 0.05 to 0.45 s after one.)

#include <cstdint>
#include <vector>

#include "core/weapon_thing.h"

namespace gta6d {

struct FlyingThing {
  uint32_t number = 0;   // of its object
  uint32_t ammo = 0;     // 0 where the game does not say
};
// All that was let go and is there yet, flying or lying. `base`: the game's. False when the store could not be read.
bool ThingsLetGo(uint64_t base, const ReadGame& read, std::vector<FlyingThing>* out);

// The launchers of rockets and grenades, whose rounds can be seen in the air (data/weapons.txt).
bool IsLauncher(uint32_t weapon);
// The model of what a weapon throws or shoots, as it was read off the ones in the air; 0 where nobody has read it.
uint64_t ModelInTheAir(uint32_t weapon);

}  // namespace gta6d
