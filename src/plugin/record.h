#pragma once

// Record mode's recorder: while a recording runs, the person's own character and the vehicle it is in are
// sampled once in every tick of the game's scripts, with the moment by the machine's clock. Starting and
// ending it, and what the game and the editor do meanwhile, is plugin/free_camera.h's; what becomes of it
// in the film is core/recording.h's and plugin/director.h's.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/walk_plan.h"
#include "plugin/game.h"
#include "plugin/natives.h"

namespace gta6d::record {

// The vehicle the person was in at one tick: its origin and its turn as the game has it (nose up,
// leaning, heading; radians).
struct CarSample {
  double seconds = 0;
  natives::Entity car;
  uint64_t model = 0;
  float place[3] = {};
  float turn[3] = {};
};

// What was recorded.
struct Played {
  double seconds = 0;              // from Begin to End, by the clock
  double began = 0;                // the clock at Begin: a sample's seconds less this is how far in it is
  std::vector<BodySample> body;    // the character with each tick: its feet, the way it faced
  std::vector<CarSample> car;      // the vehicle it was in, with each tick it was in one
  bool has_view = false;
  game::View view;                 // what the game showed when it began
  // The director's own vehicles (plugin/vehicles.h ids) the person sat in: each was let go for them to
  // drive, and the film has to put it back where it belongs.
  std::vector<uint64_t> freed;
};

// Adds the recorder's step to the script tick. Before script_tick::Install.
void Init();
// A new recording, empty.
void Begin();
// Ends it and gives what was recorded; nothing more is sampled.
Played End();

struct State {
  bool on = false;
  double elapsed = 0;      // since it began, by the clock: what the timer shows
  uint64_t ticks = 0;      // ticks of the game's scripts during it
  size_t body = 0;         // samples of the person's character so far
  size_t car = 0;          // samples of the vehicle it was in
};
State Get();

}  // namespace gta6d::record
