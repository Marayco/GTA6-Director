#pragma once

// Where the game keeps the long gun that hangs on somebody, of Xbox Series 1.0.2.1: at which of the places 9 and 10 there is one,
// whether the code for weapons shows it, and how it is fastened. Only read, and nothing of the game is called.
//
//   each person      +0x9C its number, as plugin/pools.h has it. Of their parts there is a table: game+0xABBEECC how many each has,
//                    game+0xABBEED8 two bytes a part, its place among those of its kind, FFFF for none, and game+0xABBEEE8 for
//                    each kind where the first is and the size of one, 8 bytes each
//     part 0x19      from +0x88 on what they have at the places 0, 1, 2, 3, 9 and 10, 0x28 bytes each: first where the weapon
//                    is, and at +0x18 of that the handle of its object (core/object_number.h: not the number that has at +0x9C)
//     part 0x0E      of who goes with the person's character
//   game+0xABBE2E8   the store of objects (plugin/pools.h)
//   game+0xABBF3B0   0x238 bytes for each kind of thing, how one with a number is fastened among them: what game+0x4DE6250 gives
//                    (plugin/pools.h), read as that reads it
//   an object        +0x10 a chain of what besides hides it: +0x00 the one, +0x08 the next. One of the kind game+0x62E7A30 has at
//                    +0x08 a bit for each that may hide it, set while it does not; bit 4 is the code for weapons. Without one it shows
// (Read in the running game from outside, 2026-12-29: on the person's own character FFFFFFFF, on one that was made FFFFFFEF.)

#include <cstdint>
#include <vector>

#include "core/weapon_thing.h"

namespace gta6d {

struct GunHangs {
  int place = 0;           // core/gun_place.h
  bool shown = false;
  int bone = -1;           // its number in the skeleton
  float offset[3] = {}, turn[4] = {};   // the turn x, y, z, w
};
// `base`: the game's; `person`: where theirs is. False when it could not be read, which is not the same as nothing.
bool GunsThatHang(uint64_t base, uint64_t person, const ReadGame& read, std::vector<GunHangs>* out);
// Whether somebody goes with the person's character, whose gun on the back the game shows as theirs.
bool GoesWithThePerson(uint64_t base, uint64_t person, const ReadGame& read);

}  // namespace gta6d
