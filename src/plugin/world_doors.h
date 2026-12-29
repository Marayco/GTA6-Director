#pragma once

// The game's own records of its doors, gates, shutters and barriers, of Xbox Series 1.0.2.1: which there are, how far each is open
// and who has locked it; and the natives that open, shut, lock and unlock one by its number. All of it on the game's script thread.
//
//   game+0x7C22DF0   the store of the records, as plugin/pools.h has the others': 0x130 bytes each, room for 1250. It is always
//                    full: one that comes takes the place of one that is far, so a record is found by its number each time.
//     each  +0x00 game+0x633F2B0, +0x10 its number, made of the place it stands at, +0x20 its kind (a byte), +0x2C the number of
//           its object, +0x34 what it is now: bit 0 that it is locked, bit 19 without bit 21 that it is broken off, bits 20 and 21
//           that nobody may move it just now, +0x80 and +0x84 which of those bits scripts have said, and what, +0xD4 the script
//           that did, +0xEA how far it is open, 16 bits: -1 to 1, by its joint
//   game+0x9E24D78   the store of what scripts have made theirs, +0x0C room for so many, +0x10 in use. A door takes a place there
//                    when a script first tells it something, until that script ends; with none left the game ends itself.
//
// Seen in the running game (2026-12-28): a house's door, a roll-up shutter, a sliding gate and a car park's barrier are all of
// these and go where they are told, while the world stands too; one that runs shuts a shutter and a barrier by itself.

#include <cstdint>
#include <vector>

#include "core/world_doors.h"

namespace gta6d::world_doors {

struct Door {
  WorldDoorLook look;   // its place the director's; none for one without its object (WorldDoorNow::there)
  WorldDoorNow now;
};
// Every door the game has a record of. False when they could not be read: the game's code is another, or a look faulted, after which
// there is none again.
bool All(std::vector<Door>* out);

// Asked right before the first time one is told anything: whether the game has it there, by its number.
bool IsThere(uint64_t id);
// Whether another door may be told something: that takes a place of the game's.
bool HasRoom();

void Tell(uint64_t id, const HeldWorldDoor::Tell& tell);
// After it was given back, where its lock was said elsewhere and went with ours (HeldWorldDoor::LockAgain).
void LockAgain(uint64_t id);

}  // namespace gta6d::world_doors
