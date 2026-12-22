#pragma once

// What the game does to its world between two ticks of the director, measured: a row a tick with what the game's timers
// counted and where a vehicle and a person were, to see which frame's step a move belongs to. And slow frames made
// on purpose, to test what they do.

#include <cstdint>
#include <string>

namespace gta6d::frame_order {

void Init();   // before script_tick::Install

// Rows for the next `ticks` ticks of a vehicle and an actor of the director's (0: none). `thrown`: the vehicle is let go
// 40 m up with a speed of its own first, so that nothing but the game's steps moves it.
void Watch(uint64_t vehicle, uint64_t actor, int ticks, bool thrown);
bool Watching();
std::string Csv();

// The game's script thread held up for `ms`: every `every` ticks (0: once), `times` times (0: until told otherwise).
void Stall(int ms, int every, int times);

}  // namespace gta6d::frame_order
