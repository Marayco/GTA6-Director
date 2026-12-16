#pragma once

// Record mode's recorder: while a take runs, the view the game draws from and the person's own
// character are sampled once in every tick of the game's scripts (core/take.h TakeRecorder), with the
// moment by the machine's clock. Starting and ending the take, and what the game and the editor do
// meanwhile, is plugin/free_camera.h's.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/take.h"
#include "core/walk_plan.h"

namespace gta6d::record {

// Adds the recorder's step to the script tick. Before script_tick::Install.
void Init();
// A new take, empty.
void Begin();
// Ends the take and gives its samples; nothing more is sampled.
std::vector<TakeSample> End();
// The person's character as it went in the take last ended (End): where it stood, at its feet, and the
// way it faced, sampled with each tick. Given once: a second call is empty.
std::vector<BodySample> TakeBody();

struct State {
  bool on = false;
  double elapsed = 0;      // since the take began, by the clock: what the timer shows
  double seconds = 0;      // from the first view sampled to the latest
  size_t samples = 0;      // views kept so far (a repeat of the view before is not kept)
  uint64_t ticks = 0;      // ticks of the game's scripts during the take
  uint64_t missed = 0;     // of those, ticks whose view could not be read
  size_t body = 0;         // samples of the person's character so far
};
State Get();

}  // namespace gta6d::record
