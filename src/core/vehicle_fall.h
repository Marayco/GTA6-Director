#pragma once

// A vehicle let go over its mark to find out how high it rests there (plugin/vehicles.cpp Drop): whether it is down.
//
// It was held a second after it was let go. The game takes up to 0.8 s of its time before a vehicle just made falls at
// all, and one that has landed rocks on its springs for a second more: held in the middle of that, the same car stood at
// 0.23 to 0.28 m over the same mark, another height each time its film was opened (2026-12-22).

#include <cmath>

#include "core/stand_step.h"

namespace gta6d {

class VehicleFall {
 public:
  static constexpr float kHangs = 0.003f;       // metres: nearer to where it was let go, it has not fallen
  static constexpr float kStillSpeed = 0.01f;   // metres a second, up or down: slower, it stands
  static constexpr float kStillFor = 0.25f;     // seconds of the world's, for one that stands to be down
  static constexpr float kHangsFor = 1.5f;      // seconds: not fallen by then, it will not
  static constexpr float kLongest = 4.0f;       // seconds: rocking still, it is taken as it is

  // Let go with its origin `height` over its mark.
  void Begin(float height) {
    *this = VehicleFall{};
    from_ = last_ = height;
  }
  // `ran`: what the game's world moved since the last tick; nothing counts while it stands.
  void Tick(const WorldRan& ran, float height) {
    if (!WorldWentOn(ran) || !std::isfinite(height)) return;
    const float world = static_cast<float>(ran.seconds);
    seconds_ += world;
    if (std::fabs(height - from_) > kHangs) fell_ = true;
    still_ = std::fabs(height - last_) <= kStillSpeed * world ? still_ + world : 0.0f;
    last_ = height;
  }
  bool fell() const { return fell_; }
  float seconds() const { return seconds_; }
  // It stands where it landed, or it will not fall here.
  bool Over() const { return fell_ ? still_ >= kStillFor || seconds_ >= kLongest : seconds_ >= kHangsFor; }

 private:
  float from_ = 0, last_ = 0, seconds_ = 0, still_ = 0;
  bool fell_ = false;
};

// One falls again from the beginning when what stood under it was taken away. So many times: were something put there each time it
// would never be down.
struct FallsAgain {
  static constexpr int kMost = 3;
  int times = 0;
  bool Once() { return times < kMost && ++times > 0; }
};

}  // namespace gta6d
