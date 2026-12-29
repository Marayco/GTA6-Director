#pragma once

// How many pictures are shown for each frame the game draws. One, but for frame generation: then the card puts one to
// three of its own between two of the game's, and whatever waits for a number of pictures waits for too few frames. It can come
// and go many times in one export: what waits goes by the most of the last few seconds, for a frame too many costs a moment and
// one too few a picture of the wrong moment.

#include <algorithm>
#include <array>
#include <cstdint>

namespace gta6d {

class PicturesEach {
 public:
  // Once in each of the game's ticks: the pictures shown so far, and the game's own count of its frames (0: not read).
  void Tell(uint64_t shown, uint32_t frame) {
    if (frame && frame == frame_ && shown >= shown_) return;   // two ticks in one frame: what was shown counts for the next
    if (!frame || !frame_ || frame < frame_ || shown < shown_) {
      count_ = 0;
      each_ = 1;
      lately_.fill(1);
    } else {
      steps_[at_] = {static_cast<uint32_t>(std::min<uint64_t>(shown - shown_, 100000)), frame - frame_};
      at_ = (at_ + 1) % kSteps;
      count_ = std::min(count_ + 1, kSteps);
      if (count_ == kSteps) each_ = Of(kSteps, kLeftOut);
      lately_[lately_at_] = static_cast<uint8_t>(std::max(each_, count_ >= kQuick ? Of(kQuick, kQuickLeftOut) : 1));
      lately_at_ = (lately_at_ + 1) % kLately;
    }
    shown_ = shown;
    frame_ = frame;
  }

  int Get() const { return each_; }
  // The most there were of late, and there within kQuick ticks of a rise: for what must not wait for too few frames.
  int Most() const { return std::max<int>(1, *std::max_element(lately_.begin(), lately_.end())); }

 private:
  static constexpr size_t kSteps = 32;
  static constexpr size_t kLeftOut = 4;   // the most crowded of them: a menu is one step with all of its pictures
  static constexpr size_t kQuick = 16, kQuickLeftOut = 3;
  static constexpr size_t kLately = 200;  // ticks
  struct Step {
    uint32_t shown = 0, frames = 1;
  };

  // By the last `last` steps, `left_out` of them at either end.
  int Of(size_t last, size_t left_out) const {
    std::array<Step, kSteps> steps;
    for (size_t i = 0; i < last; ++i) steps[i] = steps_[(at_ + kSteps - 1 - i) % kSteps];
    std::sort(steps.begin(), steps.begin() + last,
              [](const Step& a, const Step& b) { return uint64_t(a.shown) * b.frames < uint64_t(b.shown) * a.frames; });
    uint64_t shown = 0, frames = 0;
    for (size_t i = left_out; i + left_out < last; ++i) shown += steps[i].shown, frames += steps[i].frames;
    return static_cast<int>(std::clamp<uint64_t>((shown * 2 + frames) / (frames * 2), 1, 4));   // to the nearest
  }

  std::array<Step, kSteps> steps_{};
  size_t at_ = 0, count_ = 0;
  uint64_t shown_ = 0;
  uint32_t frame_ = 0;
  int each_ = 1;
  std::array<uint8_t, kLately> lately_{};   // what each of the last ticks had
  size_t lately_at_ = 0;
};

}  // namespace gta6d
