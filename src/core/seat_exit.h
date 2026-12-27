#pragma once

#include <algorithm>

namespace gta6d {

// Somebody taken out of the seat of a vehicle that leans, a tick at a time. The game has them upright a tick after it was
// told their place: turned or frozen before that, their body keeps the vehicle's tilt, and each heading told later gives it
// back to them. So what is asked for in between is kept, and told once they are upright.
class SeatExit {
 public:
  static constexpr int kMostTicks = 5;      // they do not come upright, or never left the seat: over all the same
  static constexpr int kUprightTicks = 2;   // turned in the first of these, frozen in the last

  struct Now {
    bool turn = false;   // to heading()
    bool hold = false;   // put at place() and frozen
    bool over = false;
  };

  // True when the heading is not to be told now.
  bool Turn(float heading, bool leans) {
    turns_ = leans;
    heading_ = heading;
    return leans;
  }
  // They were asked to be frozen at `place`, or no longer.
  void Hold(const float place[3]) {
    holds_ = true;
    std::copy(place, place + 3, place_);
  }
  void Loose() { holds_ = false; }
  void Moved(const float place[3]) {
    if (holds_) std::copy(place, place + 3, place_);
  }

  // `seated`: in a vehicle. `down`: dead or dying, whose fall is not to be turned or stopped.
  Now Tick(bool seated, bool leans, bool down) {
    Now now;
    ++ticks_;
    if (!seated && !leans) ++upright_;
    now.over = down || upright_ >= kUprightTicks || ticks_ >= kMostTicks;
    if (seated || down) return now;
    now.turn = turns_ && (!leans || now.over);
    if (now.turn) turns_ = false;
    now.hold = holds_ && now.over;
    return now;
  }

  float heading() const { return heading_; }
  const float* place() const { return place_; }

 private:
  int ticks_ = 0;
  int upright_ = 0;
  bool turns_ = false;
  bool holds_ = false;
  float heading_ = 0;
  float place_[3] = {};
};

}  // namespace gta6d
