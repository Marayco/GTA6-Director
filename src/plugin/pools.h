#pragma once

// Who and what the game has near any place, from its own stores of all peds, vehicles and objects, of Xbox Series 1.0.2.1. The
// lists of what is around a ped (game::Nearby) are that ped's: with the picture elsewhere, or their ped put aside, nobody
// who is seen is on them.
//
//   game+0xABBE7C0   a store's address by its kind, 8 bytes each: 2 the vehicles, 3 the peds, 4 the objects
//     store +0x00 the first, +0x08 the size of one, +0x0C how many there is room for, +0x10 how many there are,
//           +0x28 a state each, 4 bytes: in use when all bits of the mask at +0x30 are set
//   each     +0x30 its kind, +0x34 bit 0 that nothing hides it, +0x70 where it is within its cell of the map, 32 m
//            across, +0x7C and +0x7E which cell that is, x and y (read in the running game, 2026-12-27: 0.00 m from
//            what the native says), +0x9C its number: bits 0 to 16 its place in the store, 17 to 21 its kind; +0xE8
//            bits 18 to 21 its population, not yet as the native has it (game::PopulationOf)
//   game+0x1FBBAC0   the reference scripts have of it (it, out, 2)
//   game+0x4DE6250   how the one with a number is fastened, null when it is not: +0x10 what it is fastened to, null for
//                    nothing, +0x50 where on the bone, 3 numbers, metres, +0x60 its turn on it, x y z w, +0xC0 the bone
//                    (read of four things fastened in the running game, 2026-12-27: just what they were fastened with)
//
// The natives that give a ped's lists look an entry up in the same stores by the same state and mask, and make its
// reference with the same call, with the natives' lock held as here.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "plugin/natives.h"

namespace gta6d::pools {

enum class Kind : uint32_t { Vehicles = 2, People = 3, Objects = 4 };

struct Near {
  natives::Entity entity;
  float away = 0;            // metres from the place
  bool shown = false;        // nothing hides it, as the game keeps it; not tried in the running game yet
  uint32_t population = 0;   // game::PopulationOf
  // Of an object that is fastened to something: to what and how, along the bone's own axes, the turn x, y, z, w.
  natives::Entity on;
  int bone = -1;
  float offset[3] = {}, turn[4] = {};
};

// On the script thread. Whether the stores can be read: `player`, the person's character, is found in the peds' where the
// game says it is. Until it once was, nothing else is read of them; after a fault never again. Not for the objects.
bool Known(const natives::Entity& player);

// On the script thread, once Known: the nearest within `within` metres of `place`, at most kMostNear, the nearest first.
// `all`: how many the game has. `most`: more than kMostNear, where more are wanted, up to kMostAtAll. False when nothing
// could be read. How objects are fastened is told only where the game's routine for it is known (Fastenings).
bool Fastenings();
inline constexpr size_t kMostNear = 48, kMostAtAll = 1024;
bool Around(Kind kind, const float place[3], float within, std::vector<Near>* out, size_t* all = nullptr, size_t most = kMostNear);

}  // namespace gta6d::pools
