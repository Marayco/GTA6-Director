#pragma once

// The game's own records of its doors, gates, shutters and barriers, of Xbox Series 1.0.2.1: which there are, how far each is open
// and who has locked it; and the natives that open, shut, lock and unlock one by its number. All of it on the game's script thread.
//
//   game+0x7C22DF0   the store of the records, as plugin/pools.h has the others': 0x130 bytes each, room for 1250. It is always
//                    full: one that comes takes the place of one that is far, so a record is found by its number each time.
//     each  +0x00 game+0x633F2B0, +0x10 its number, made of the place it stands at, +0x20 its kind (a byte), +0x22 who needs it (a
//           byte): bit 0 its object is there, bit 1 a script has told it something, which stays until that script ends; only at 0
//           another door may have the record, and with none such left for one that comes the game ends itself. +0x2C the number of
//           its object, +0x34 what it is now: bit 0 that it is locked, bit 19 without bit 21 that it is broken off, bit 20 that
//           nobody may move it, bit 21 that something holds it just now, +0xD4 the script that said something of it first, +0xEA
//           how far it is open, 16 bits: -1 to 1, by its joint
//           What it is now is said in 13 places, +0x40 and 8 bytes each: which bits, and what. The highest that says one counts.
//           The game's own lock is in place 5, scripts say theirs in 8 (+0x80, +0x84), and as one says something of the lock there
//           it goes from 9, 10 and 12 (+0x88, +0x90, +0xA0). Who holds the door has 11.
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
  uint32_t object = 0;  // the place of its object in the game's store of them (plugin/pools.h), where it is there
  uint32_t number = 0;  // ... and the object's number (pools::ReferenceTo)
};
// Every door the game has a record of, and in `room` how many records another may have. They are read once in a tick, and once more
// after one was told something: until then the list is as it was, for all who asked. Null when they could not be read: the game's
// code is another, or a look faulted, after which there is none again.
const std::vector<Door>* All(DoorRoom* room = nullptr);

// Asked right before the first time one is told anything: whether the game has it there, by its number.
bool IsThere(uint64_t id);
// How many places are left among what scripts have (DoorRoom); 0 when that cannot be read.
int PlacesLeft();

void Tell(uint64_t id, const HeldWorldDoor::Tell& tell);
// After it was given back, where its lock was said elsewhere and went with ours (HeldWorldDoor::LockAgain).
void LockAgain(uint64_t id);

}  // namespace gta6d::world_doors
