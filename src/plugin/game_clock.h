#pragma once

// The director's clock (core/game_timer.h GameClock): the seconds the game's own timers counted, read once at the start
// of each script tick, before any part of the director's runs. The film, its people, its vehicles and its recordings
// all go by it, so a slow frame holds them up together.

#include <cstdint>

#include "core/game_timer.h"

namespace gta6d::game_clock {

// Called by script_tick alone, first in each of its ticks: `wall` seconds since the last one.
void Step(double wall);

// Called by script_tick at the first script call of each of the game's frames (`frame` is its count), also in those the
// director has no tick in: the floor of a step told a frame ago is put back (core/exact_step.h FloorTold).
void NewFrame(int64_t frame);
// On the script thread, at a world speed of 0: the next frame moves the world by exactly `seconds`, and the frames after
// it by `standing` again.
void StepOnce(float seconds, float standing);

// On the script thread, within a tick:
TickSeconds Last();    // since the tick before, with the frames between that had none
TickSeconds Frame();   // the frame under way alone: what the game's people and vehicles are about to move by
TickSeconds Made();    // what the game has moved them by since the tick before: how far they went over it is their speed
TickSeconds Total();   // everything so far; a part that can miss a tick takes differences of it (SincePart)

// From any thread: Total().frame at the last tick (and Total().world), and how many ticks there were.
double FrameSeconds();
double WorldSeconds();
uint64_t Ticks();
// The game's timers are read; else their steps are worked out from the clock on the wall.
bool Read();

}  // namespace gta6d::game_clock
