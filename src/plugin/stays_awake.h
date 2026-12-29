#pragma once

// While one is there the PC does not go to sleep and its screen stays on. Windows counts the time since somebody last touched the
// keyboard, the mouse or a pad: a video that is made for an hour, or a night's queue, does not count, and a PC that slept in the
// middle of it has lost its graphics card's work. It is the thread's own that made it, and over with that: on the thread that makes
// a video, a still or a queue, never on one of the game's.

#include <windows.h>

namespace gta6d {

class StaysAwake {
 public:
  StaysAwake() { SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED); }
  ~StaysAwake() { SetThreadExecutionState(ES_CONTINUOUS); }
  StaysAwake(const StaysAwake&) = delete;
  StaysAwake& operator=(const StaysAwake&) = delete;
};

}  // namespace gta6d
