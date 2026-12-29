#pragma once

// The insides of buildings as the game has them, of Xbox Series 1.0.2.1: which one a place is in, whether all of it is there,
// and keeping one. Which of them a film needs is core/film_insides.h's. All of it on the game's script thread.
//
//   game+0x9E576C8   the store of them, as plugin/pools.h has the others'. One's number is its index << 8, and the low 7 bits of
//                    its state, which are others for the next one in that place. It is there while its piece of the map is.
//     each  +0x90 its middle, +0x9C how far it reaches, +0xA0 its piece of the map (22 bits), +0xB0 marks: 0xA000 that the game
//           refuses it to everybody, the lowest nine none that the camera's nearness does not bring it, +0xB2 to +0xBF who asks
//           for it, 0x10 for all of it: +0xB6 the scripts, +0xC1 how much is there: 4 all, +0xC4 bit 3 that it is hidden,
//           +0xC8 what the game built of it, nought until then: only as it builds one does it put the inside's own sets of
//           furniture to those that are on (game+0xA5E65F), and they stay on the list when what was built goes,
//           +0xF8 its sets of furniture that are on, 0x18 each with the hash first: how many there is room for, +0xFC how many
//           there are, +0x100 where, +0x110 its name's hash. In a set +0x04 0x7FFF, +0x08 how it was told to be on: bit 4 that it is
//           still to come, bit 5 that it is to go, and +0x10 nought, when somebody told the game to have it
//   game+0xA024310   16 bits for each piece of the map: of 0x180 only 0x80, the piece is switched off
//
// Kept by a script (0x4097FE9742C2CC15) one stays when the camera leaves, until that script lets go of it or ends. It does not
// come sooner for that (measured 2026-12-28).

#include <cstdint>
#include <string>
#include <vector>

#include "core/film_insides.h"
#include "core/film_rooms.h"
#include "core/place_state.h"

namespace gta6d::insides {

// The one a place is in, and one by its number; no number for none, for one that is gone, and where the game's code is another.
InsideNow At(const float place[3]);
InsideNow Look(int number);

// Keeps one until LetGo, both from the same script.
void Pin(int number);
void LetGo(int number);

// Whether the game's code is as known, so that they can be read at all.
bool Readable();
// As it stands now, for the film of a recording (core/place_state.h) and for the log. False for none.
bool See(int number, InsideSeen* out);
// Its sets of furniture that are on, and whether the game has built it, so that its own are among them. False for none, and where
// they cannot be read.
bool FurnitureOf(int number, std::vector<FurnitureOn>* out, bool* built = nullptr);
// The one the game has its picture in, by its own word; it may be another than the one at that place.
InsideNow OfTheView();
// How the game has one marked (see above). False for none.
struct Marks {
  uint16_t marks = 0;
  bool piece_off = false, hidden = false, pinned = false;
};
bool MarksOf(int number, Marks* out);

// For the log: its name, what it is marked with, how much of it is there, and how far its middle is from the place.
std::string Said(int number, const float place[3]);

}  // namespace gta6d::insides
