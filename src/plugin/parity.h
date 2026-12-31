#pragma once

// What a scene is made of, written down as the game has it: everybody, every vehicle and every object round a place, a few
// times a second, with whether it is shown, what it hangs on, and the camera that is on the picture. Once while the game
// plays a cutscene and once while the film of it plays: the difference of the two files is what the film gets wrong
// (tools/parity_compare.py). Nothing is changed in the game and no references are made.
//
// Only the game's own stores are read (plugin/pools.h), so it costs what one look of the recorder costs. For checks: nothing
// of the editor starts it.

#include <cstdint>
#include <string>

namespace gta6d::parity {

struct State {
  bool on = false;
  std::string file;
  uint32_t lines = 0;       // looks written so far
  uint32_t people = 0, vehicles = 0, objects = 0;   // in the last one
  double cost_ms = 0;       // the dearest look
  std::string problem;      // why nothing is written, when nothing is
  uint64_t now_ms = 0;      // this machine's clock, the same as `ms` in each line
};

// Adds its step (before the script tick goes in).
void Init();
// `file` is begun anew. A look each `every_ms`, of what is within `radius` metres of `place` (the director's axes), or of the
// camera on the picture where `place` is null. For any thread.
bool Start(const std::string& file, float radius, uint32_t every_ms, const float* place, std::string* error);
void Stop();
State Get();

}  // namespace gta6d::parity
