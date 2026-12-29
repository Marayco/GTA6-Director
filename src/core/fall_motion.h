#pragma once

// How somebody who falls dead goes on while the world stands (plugin/falls.cpp).
//
// In a video made by exact steps, and under a film that is paused, the game goes on with frames of next to no
// time. Each of them gives a falling body the push of the shot again, and the next real step threw it into the sky. As
// with a wreck (core/wreck_motion.h), what counts is how it moved after the last frame in which the world went on. The
// game's own small corrections are left alone: they let a body come to lie.

#include "core/wreck_motion.h"

#include <algorithm>
#include <cmath>

namespace gta6d {

class FallMotion {
 public:
  // `now`: the world's own seconds so far. `velocity`: how it went as it was killed, metres a second.
  void Begin(double now, const float velocity[3]) {
    Motion had;
    std::copy(velocity, velocity + 3, had.velocity);
    motion_.Begin(had);
    until_ = now + kLasts;
  }
  bool Over(double now) const { return now > until_; }
  // Once a frame, as WreckMotion::Tick. True when it is to be given velocity() again; where the physics rest, when it would have been.
  bool Tick(const WorldRan& ran, const float velocity[3]) {
    Motion now;
    std::copy(velocity, velocity + 3, now.velocity);
    const Motion before = motion_.kept();
    if (!motion_.Tick(ran, now)) return false;
    const float* kept = (ran.rests ? before : motion_.kept()).velocity;
    const float apart = std::hypot(velocity[0] - kept[0], velocity[1] - kept[1], velocity[2] - kept[2]);
    return !(apart < kKicked);   // no number at all is a push too
  }
  const float* velocity() const { return motion_.kept().velocity; }

  static constexpr double kLasts = 10.0;   // the world's seconds in which it may still fall or roll
  static constexpr float kKicked = 1.0f;   // metres a second

 private:
  WreckMotion motion_;
  double until_ = 0;
};

}  // namespace gta6d
