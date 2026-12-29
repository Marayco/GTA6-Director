#pragma once

// The director's clock (core/game_timer.h GameClock): the seconds the game's own timers counted, read once at the start
// of each script tick, before any part of the director's runs. The film, its people, its vehicles and its recordings
// all go by it, so a slow frame holds them up together.

#include <cstdint>

#include "core/game_timer.h"
#include "core/stand_step.h"

namespace gta6d::game_clock {

// Called by script_tick alone, first in each of its ticks: `wall` seconds since the last one.
void Step(double wall);

// Called by script_tick at the first script call of each of the game's frames (`frame` is its count), also in those the
// director has no tick in: the floor of a step told a frame ago is put back (core/exact_step.h FloorTold).
void NewFrame(int64_t frame);
// On the script thread, at a world speed of 0: the next frame moves the world by exactly `seconds`, and the frames after
// it by `standing` again.
void StepOnce(float seconds, float standing);
// Called by script_tick alone, last in each of its ticks: where the game's physics rest, the one frame they have after something was
// put into the world that stands (plugin/physics_rest.h LetOne) is as long as a stand's first, and those after it as they were.
void TickEnds();

// On the script thread, within a tick:
TickSeconds Last();    // what the game moved its people and vehicles by since the tick before, the frames between with it
TickSeconds Frame();   // by the last frame alone: about what the next will move them by (LikelyStep)
TickSeconds Total();   // everything so far; a part that can miss a tick takes differences of it (SincePart)
// The world's part of the first two, for WorldWentOn: with whether StepOnce told a step in it. Of the last frame alone it is all
// since the tick before when one was: that frame may be a standing one after the step.
WorldRan LastRan();
WorldRan FrameRan();

// From any thread: Total().frame at the last tick (and Total().world), and how many ticks there were.
double FrameSeconds();
double WorldSeconds();
uint64_t Ticks();
// How many frames the game's timers had counted at the last tick, and how many they have now (0: not read). A frame the
// world moved in without its scripts is counted by them alone.
uint32_t FramesAtTick();
uint32_t FramesNow();
// How many pictures are shown for each of those frames: more than one with frame generation (core/pictures_each.h).
int PicturesEachFrame();
// The most there were in the last few seconds: for what waits for a number of frames, asked anew as it waits.
int MostPicturesEachFrame();
// The frame of the last tick: the timers' count, or the ticks' own where the timers are not read.
uint64_t FrameOfTick();
// Of the frames the timers counted since the first tick: how many had none of the director's ticks, and how many of those
// had no script's call at all.
struct Missed {
  uint64_t frames = 0, without_tick = 0, without_scripts = 0;
};
Missed MissedFrames();
// The game's timers are read; else their steps are worked out from the clock on the wall.
bool Read();

}  // namespace gta6d::game_clock
