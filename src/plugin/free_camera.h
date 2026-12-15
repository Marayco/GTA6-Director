#pragma once

// The free camera: the director's own script camera (plugin/game.h), flown by the plugin's fly
// camera (plugin/fly.h) while the game gets no mouse and no keys (the flight takes the raw input,
// plugin/game_input.h holds back the rest and frees the cursor), with the editor up
// (plugin/overlay.h).
//
// Its key (F2 unless the person chose another in Settings > Keys, plugin/keys.h) turns it on and
// off while the game's window is in front. A watcher here reads the director's keys
// (core/director_keys.h); the keys held to fly are the fly camera's.

#include <cstdint>
#include <string>

namespace gta6d::free_camera {

struct State {
  bool supported = false;
  bool on = false;
  uint64_t presses = 0;      // presses of a director key the watcher acted on
  std::string last;          // what the last one did, or why it did nothing
};

// Call once after the plugin has identified its host. In the supported build, starts watching the
// director's keys.
void Init(bool supported_build);
// Leaves the free camera if it is on, and stops watching. Before the script tick comes out.
void Shutdown();

bool Enter(std::string* error);
bool Leave(std::string* error);
State Get();

}  // namespace gta6d::free_camera
