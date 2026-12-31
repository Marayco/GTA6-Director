#pragma once

// The game's own list of the explosions that run now, of Xbox Series 1.0.2.1: what an explosion is of, how large, where, and what
// blew up. The natives only say whether there is one at a place. All 32 slots (ordinary and directed/jet) are polled, and an inline
// hook on insertion (game+0x2519CB0) catches single-frame blasts that finish before the next script tick.
//
//   game+0x7645500   32 of them, 8 bytes each, null for none: the first 16 the ordinary ones, the others jets of fire, steam, water
//   game+0x76462D0   the store they are in: +0x00 the first, +0x08 the size of one, 0x1FA0, +0x0C how many there is room for, +0x10
//                    how many there are
//   game+0x2519CB0   inserts a running explosion into the 32-slot list (entry, delay_ms) -> entry
//   each     +0x00 its kind, 0 to 67, +0x10 what blew up (as plugin/pools.h: +0x30 its kind, +0x9C its number), +0x60 its place on
//            the game's axes, +0x10EC its size, +0x1122 that it is not seen, +0x1131 that it has begun, +0x1A68 when, in
//            milliseconds of the game

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/world_blasts.h"
#include "plugin/natives.h"

namespace gta6d::blasts {

// Whether the game's code is what this was read from: looked at once, and said in the log when it is not.
bool Known();
// Installs the inline hook on explosion insertion so single-frame blasts are captured between script ticks.
void Install();
// Removes the explosion insertion hook and drains active calls so the plugin can unload cleanly.
void Shutdown();
// Who looks: what the hook caught is told to each of them once, or the one that asks first would have the other miss it.
enum class Reader { Recorder, Film };
// On the script thread: those captured by the hook since that reader last asked and those that have begun and run now across all 32
// slots, each as it is now. False when they could not be read.
bool Running(Reader reader, std::vector<RunningBlast>* out);
// On the script thread, right after a look: the number of `thing`, one of the game's objects, when it is among what the last `fresh`
// explosions of the list are of; else 0.
uint32_t NumberOf(const natives::Entity& thing, const BlastList& list, size_t fresh);
// For the log, when one that was asked for did not come or is not seen: how many the game has room for, whether it shows none
// around some place just now, and how many of the looks it takes for their fire are free.
std::string Room();

}  // namespace gta6d::blasts
