#pragma once

// When somebody the film has dead lies still where they are to lie: said once a death, with how high they are over the ground
// then. A body that stands in the ground, or hangs over it, is seen by its hips.

#include <algorithm>
#include <cmath>

namespace gta6d {

class LiesStill {
 public:
  // `now`: seconds. `hips`: where they are, metres. True once: when they have been in one place for long enough.
  bool Add(double now, const float hips[3]) {
    if (said_ || !std::isfinite(hips[0] + hips[1] + hips[2])) return false;
    if (since_ < 0 || std::hypot(hips[0] - at_[0], hips[1] - at_[1], hips[2] - at_[2]) > kWithin) {
      std::copy(hips, hips + 3, at_);
      since_ = now;
    }
    said_ = now - since_ >= kFor;
    return said_;
  }
  bool said() const { return said_; }

  static constexpr double kFor = 2.0;       // seconds
  static constexpr float kWithin = 0.02f;   // metres

 private:
  bool said_ = false;
  double since_ = -1;
  float at_[3] = {};
};

}  // namespace gta6d
