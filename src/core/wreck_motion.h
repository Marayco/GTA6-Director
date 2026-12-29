#pragma once

// A wreck's own motion while the world stands (plugin/vehicles.cpp).
//
// Nothing holds a wreck: the game's physics have it. In a video made by exact steps, and under a film that is paused, the
// game goes on with frames of next to no time (core/stand_step.h), and what its physics set right in one of those (a wreck pressed
// into the road, the blast's push) comes out as a speed of hundreds of metres a second: the next real step threw the
// wreck off. So what counts is how it moved after the last frame in which the world went on. It has that again, before the
// next one, whenever a standing frame made something else of it.

#include "core/stand_step.h"

#include <algorithm>
#include <cmath>

namespace gta6d {

struct Motion {
  float velocity[3] = {};   // metres a second
  float spin[3] = {};       // radians a second
};

// Whether a wreck that moves so has come to rest: one that still flies does not wait where it is (plugin/director.cpp WreckGoes).
inline bool WreckLies(const Motion& motion) {
  constexpr float kStill = 0.5f;   // metres and radians a second
  return std::hypot(motion.velocity[0], motion.velocity[1], motion.velocity[2]) < kStill &&
         std::hypot(motion.spin[0], motion.spin[1], motion.spin[2]) < kStill;
}

class WreckMotion {
 public:
  // `had`: how it moved as it was blown up. Without it, it starts from rest.
  void Begin(const Motion& had = {}) {
    *this = WreckMotion();
    if (IsOne(had)) kept_ = had;
  }
  // Once a tick, after the game's physics have made a frame that moved the world by `ran`, the last one there was: how it
  // moves `now`. True when it is to be given kept() again.
  //
  // Where the physics rest while the world stands (WorldRan::rests) it is to be given nothing: what is seen of it after a standing
  // frame is a step's own doing, or that of a frame let through. It is counted, and true for the log's sake alone (before()).
  bool Tick(const WorldRan& ran, const Motion& now) {
    if (ran.rests) {
      const bool changed = !WorldWentOn(ran) && !Same(now, kept_);
      if (changed) Count(now);
      if (IsOne(now)) kept_ = now;
      stood_ = false;
      return changed;
    }
    if (WorldWentOn(ran)) {
      // A step that comes after standing frames may still carry something of what they made of it.
      kept_ = stood_ ? Within(now, kept_) : IsOne(now) ? now : kept_;
      stood_ = false;
      return !Same(now, kept_);
    }
    stood_ = true;
    if (Same(now, kept_)) return false;
    Count(now);
    return true;
  }
  const Motion& kept() const { return kept_; }
  const Motion& before() const { return before_; }   // how it moved before the last standing frame that changed it
  int put() const { return put_; }         // how often a standing frame had changed it
  float worst() const { return worst_; }   // the fastest one of those had it, metres a second

  static constexpr float kMostFaster = 30.0f;   // metres a second, in one step: no blast makes more of it
  static constexpr float kMostSpin = 15.0f;     // the same of its spin

 private:
  void Count(const Motion& now) {
    ++put_;
    before_ = kept_;
    worst_ = std::max(worst_, Length(now.velocity));
  }
  static float Length(const float v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
  static bool IsOne(const Motion& motion) { return std::isfinite(Length(motion.velocity)) && std::isfinite(Length(motion.spin)); }
  static void Limit(float v[3], float most) {
    const float length = Length(v);
    if (length <= most) return;
    for (int i = 0; i < 3; ++i) v[i] *= most / length;
  }
  static Motion Within(Motion now, const Motion& before) {
    if (!IsOne(now)) return before;
    Limit(now.velocity, Length(before.velocity) + kMostFaster);
    Limit(now.spin, Length(before.spin) + kMostSpin);
    return now;
  }
  // What the game does to it in a standing frame that is of no account: a wreck that rests is left to rest.
  static bool Same(const Motion& a, const Motion& b) {
    float velocity[3], spin[3];
    for (int i = 0; i < 3; ++i) {
      velocity[i] = a.velocity[i] - b.velocity[i];
      spin[i] = a.spin[i] - b.spin[i];
    }
    return Length(velocity) < 0.02f && Length(spin) < 0.02f;   // no number at all is not the same either
  }

  Motion kept_, before_;
  bool stood_ = false;   // the world has stood since its last step
  int put_ = 0;
  float worst_ = 0;
};

}  // namespace gta6d
