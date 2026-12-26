#pragma once

// How many pictures are shown for each frame the game draws. One, but for frame generation: then the card puts one to
// three of its own between two of the game's, and whatever waits for a number of pictures waits for too few frames.

#include <algorithm>
#include <array>
#include <cstdint>

namespace gta6d {

class PicturesEach {
 public:
  // Once in each of the game's ticks: the pictures shown so far, and the game's own count of its frames (0: not read).
  void Tell(uint64_t shown, uint32_t frame) {
    if (!frame || !frame_ || frame <= frame_ || shown < shown_) {
      count_ = 0;
      each_ = 1;
    } else {
      steps_[at_] = {static_cast<uint32_t>(std::min<uint64_t>(shown - shown_, 100000)), frame - frame_};
      at_ = (at_ + 1) % kSteps;
      count_ = std::min(count_ + 1, kSteps);
      if (count_ == kSteps) Work();
    }
    shown_ = shown;
    frame_ = frame;
  }

  int Get() const { return each_; }

 private:
  static constexpr size_t kSteps = 32;
  static constexpr size_t kLeftOut = 4;   // the most crowded of them: a menu is one step with all of its pictures
  struct Step {
    uint32_t shown = 0, frames = 1;
  };

  void Work() {
    std::array<Step, kSteps> steps = steps_;
    std::sort(steps.begin(), steps.end(),
              [](const Step& a, const Step& b) { return uint64_t(a.shown) * b.frames < uint64_t(b.shown) * a.frames; });
    uint64_t shown = 0, frames = 0;
    for (size_t i = kLeftOut; i + kLeftOut < kSteps; ++i) shown += steps[i].shown, frames += steps[i].frames;
    each_ = static_cast<int>(std::clamp<uint64_t>((shown * 2 + frames) / (frames * 2), 1, 4));   // to the nearest
  }

  std::array<Step, kSteps> steps_{};
  size_t at_ = 0, count_ = 0;
  uint64_t shown_ = 0;
  uint32_t frame_ = 0;
  int each_ = 1;
};

}  // namespace gta6d
