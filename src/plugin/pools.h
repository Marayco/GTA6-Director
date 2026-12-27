#pragma once

// Who and what the game has near any place, from its own stores of all peds and all vehicles, of Xbox Series 1.0.2.1. The
// lists of what is around a ped (game::Nearby) are that ped's: with the picture elsewhere, or their ped put aside, nobody
// who is seen is on them.
//
//   game+0xABBE7C0   a store's address by its kind, 8 bytes each: 2 the vehicles, 3 the peds
//     store +0x00 the first, +0x08 the size of one, +0x0C how many there is room for, +0x10 how many there are,
//           +0x28 a state each, 4 bytes: in use when all bits of the mask at +0x30 are set
//   each     +0x30 its kind, +0x34 bit 0 that nothing hides it, +0x70 where it is, +0x9C its number: bits 0 to 16
//            its place in the store, 17 to 21 its kind; +0xE8 bits 18 to 21 its population, not yet as the native has it
//            (game::PopulationOf)
//   game+0x1FBBAC0   the reference scripts have of it (it, out, 2)
//
// The natives that give a ped's lists look an entry up in the same stores by the same state and mask, and make its
// reference with the same call, with the natives' lock held as here.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "plugin/natives.h"

namespace gta6d::pools {

enum class Kind : uint32_t { Vehicles = 2, People = 3 };

struct Near {
  natives::Entity entity;
  float away = 0;            // metres from the place
  bool shown = false;        // nothing hides it, as the game keeps it; not tried in the running game yet
  uint32_t population = 0;   // game::PopulationOf
};

// On the script thread. Whether the stores can be read: `player`, the person's character, is found in the peds' where the
// game says it is. Until it once was, nothing else is read of them; after a fault never again.
bool Known(const natives::Entity& player);

// On the script thread, once Known: the nearest within `within` metres of `place`, at most kMostNear, the nearest first.
// `all`: how many the game has. `most`: more than kMostNear, where more are wanted, up to kMostAtAll. False when nothing
// could be read.
inline constexpr size_t kMostNear = 48, kMostAtAll = 1024;
bool Around(Kind kind, const float place[3], float within, std::vector<Near>* out, size_t* all = nullptr, size_t most = kMostNear);

}  // namespace gta6d::pools
