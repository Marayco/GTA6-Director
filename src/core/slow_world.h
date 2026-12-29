#pragma once

// When the game's world ran slower than its frames while a recording was made, as it does behind some of the game's own
// screens: the film is as slow there, and the log says when that was and for how long. A speed the director itself told the
// world does not count.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <string>

namespace gta6d {

class SlowWorld {
 public:
  static constexpr double kSlower = 0.5;    // of the frames' pace
  static constexpr double kAtLeast = 0.1;   // seconds: a shorter stretch is not said
  static constexpr size_t kNamed = 8;

  // In each tick of a recording, `second` into it: the seconds the game's frames and its world moved since the tick before
  // (core/game_timer.h TickSeconds), and the speed the world was told.
  void Tick(double second, double frame, double world, float told) {
    if (!(frame > 0)) return;
    const double speed = world / frame;
    if (told != 1.0f || !(speed < kSlower)) {
      Close();
      return;
    }
    if (!(open_.lasts > 0)) open_.from = second - frame;
    open_.lasts += frame;
    open_.slowest = std::min(open_.slowest, speed);
  }

  // The recording is over: what its log says of them, empty when there was none. The next one begins anew.
  std::string End() {
    Close();
    std::string said;
    if (times_ > 0) {
      char text[120];
      std::snprintf(text, sizeof text, "record: the game ran its world slower %zu times, %.2f s in all, slowest %.2f", times_, lasted_, slowest_);
      said = text;
      for (size_t i = 0; i < std::min(times_, kNamed); ++i) {
        std::snprintf(text, sizeof text, "%s %.1f s for %.2f s", i == 0 ? ":" : ",", named_[i].from, named_[i].lasts);
        said += text;
      }
      if (times_ > kNamed) said += " and " + std::to_string(times_ - kNamed) + " more";
    }
    *this = SlowWorld();
    return said;
  }

 private:
  struct Stretch {
    double from = 0, lasts = 0;   // seconds
    double slowest = 1;
  };
  void Close() {
    if (open_.lasts >= kAtLeast - 1e-9) {
      if (times_ < kNamed) named_[times_] = open_;
      ++times_;
      lasted_ += open_.lasts;
      slowest_ = std::min(slowest_, open_.slowest);
    }
    open_ = Stretch();
  }

  Stretch open_;
  std::array<Stretch, kNamed> named_{};
  size_t times_ = 0;
  double lasted_ = 0, slowest_ = 1;
};

}  // namespace gta6d
