#pragma once

// The step told to the world for one of its frames (plugin/game_clock.h StepOnce), taken back by a thread that looks at the game's own
// count of frames, not by the next script. In a full scene on a slow PC up to four frames in a row have no script in them, and the
// world made the step again in each: of 33 a video's steps 11 were two to five times as long, and it stood for the pictures after
// them (measured 2026-12-30). What the film places was put back, but hair, cloth, wheels and smoke leapt and stopped.

#include <atomic>
#include <thread>

namespace gta6d::game_clock {

// While it is there steps are watched. The video's thread has it.
class StepWatch {
 public:
  explicit StepWatch(bool on);
  ~StepWatch();
  StepWatch(const StepWatch&) = delete;
  StepWatch& operator=(const StepWatch&) = delete;

 private:
  std::atomic<bool> ends_{false};
  std::thread looks_;
};

}  // namespace gta6d::game_clock
