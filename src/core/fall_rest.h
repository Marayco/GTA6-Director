#pragma once

// When one who dies in the film has come to lie. The game may leave them standing for a second or more before it has them
// fall, so that they do not move is not enough: they went down first, or lay already.

#include <algorithm>
#include <cmath>

namespace gta6d {

class FallRest {
 public:
  // `now`: the world's seconds since the death. `hips` and `head`: where they are, y up, metres. True once they are at rest.
  bool Add(double now, const float hips[3], const float head[3]) {
    if (!any_) {
      any_ = true;
      std::copy(hips, hips + 3, first_);
      std::copy(hips, hips + 3, still_);
      still_since_ = began_ = now;
    }
    if (!moved_) {
      if (Apart(hips, first_) > kSways) moved_ = true;
      else began_ = now;
    }
    if (Apart(hips, still_) > kStillWithin) {
      std::copy(hips, hips + 3, still_);
      still_since_ = now;
    }
    if (first_[1] - hips[1] > kWentDown || head[1] - hips[1] < kLiesFlat) down_ = true;
    return down_ && now >= kAtLeast && now - still_since_ >= kStillFor;
  }
  // The second their fall began in: up to then they stood as they had. 0 for one who never moved.
  double began() const { return moved_ ? began_ : 0; }

  static constexpr double kAtLeast = 1.0;       // seconds
  static constexpr double kStillFor = 0.5;
  static constexpr float kStillWithin = 0.02f;  // metres
  static constexpr float kSways = 0.05f;        // metres the hips of one who still stands may move
  static constexpr float kWentDown = 0.3f;      // metres the hips came down
  static constexpr float kLiesFlat = 0.3f;      // metres the head of one who lies is over the hips, at most

 private:
  static float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
  bool any_ = false, moved_ = false, down_ = false;
  float first_[3] = {}, still_[3] = {};
  double still_since_ = 0, began_ = 0;
};

}  // namespace gta6d
