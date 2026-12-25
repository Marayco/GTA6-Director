#pragma once

// The controller that flies the free camera, read through XInput while the director's camera is on (core/gamepad.h says
// what its sticks and buttons do), and kept from the game meanwhile.
//
// The game gets its controller from the host, which reads it in one of several ways of its own. So it is held back at the
// game's end: each frame the game is told, by its own native for that, that the controls of the player and of the menus
// are off for this frame. Nothing has to be put back: a frame in which it is not told has them all. Where the host reads
// the controller through XInput, its own call is answered with one at rest as well.
//
// With no controller connected nothing is done in a frame; one that is plugged in is found within a few seconds.

#include <cstdint>
#include <string>
#include <vector>

#include "core/gamepad.h"

namespace gta6d::gamepad {

struct State {
  bool can = false;         // this build of the game lets its controls be held, so a controller may fly the camera
  bool connected = false;   // one is read
  int slot = -1;            // XInput's number for it
  bool other = false;       // one is there that Windows does not offer as an Xbox controller: it cannot be read
  bool held_back = false;   // the game's controls were held in the last quarter of a second
  uint64_t held_frames = 0;
  uint64_t host_reads = 0;        // the host's own XInput reads, seen since they go through the plugin
  uint64_t host_reads_kept = 0;   // ... answered with a controller at rest
  std::string problem;            // what could not be done
};

// After the natives were bound (plugin/natives.h).
void Init(bool supported_build);
// Takes the host's read out again. False when it would not come out cleanly: the plugin must stay mapped then.
bool Shutdown();

// On the thread that watches the director's keys, every 10 ms: looks for a controller and at its buttons while
// `flying`, and lets go of it otherwise. The presses since the last call, none while the game is not in front.
std::vector<PadPress> Watch(bool flying);

// On the game's script thread, in the flight's step. The controller now; false, at once, when there is none or the game is
// not `in_front`.
bool Read(bool in_front, PadState* pad);
// The same thread, every frame the director's camera is on: holds the game's own controls for this frame.
void HoldTheGames();

// Stands in for a controller for a while, for a test with nobody at one, whatever program is in front; the game's own
// controls are held as for a real one.
void Pretend(const PadState& pad, uint32_t milliseconds);

State Get();

}  // namespace gta6d::gamepad
