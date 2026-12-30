#pragma once

// What becomes of a thrown weapon. While a recording runs, what somebody threw is followed from tick to tick until it goes off
// (ThrowWatch): the shot keeps where and when that was, and with which of the game's explosions (core/gunplay.h Landed). The film
// sets that one as it plays (core/world_blasts.h AllBlasts). Nothing here touches the game (plugin/throws.h does).

#include "core/gunplay.h"

namespace gta6d {

inline constexpr int kNoBlast = -1;
// Something thrown that moves less than this from one look to the next lies there (metres).
inline constexpr float kLiesStill = 0.1f;
// The game may read a thrown thing in before it lets go of it: so long it is looked for (seconds).
inline constexpr double kThrowComesWithin = 3.0;
// Once it is gone its explosion is looked for this long, and until so long after the throw: the game may lose sight of one before
// its fuse has burnt down.
inline constexpr double kBlastWithin = 0.5;
inline constexpr double kFuseBurns = 6.0;
// And it is followed no longer than this: a bomb that sticks lies there until somebody sets it off.
inline constexpr double kThrowFollowed = 30.0;

// A thrown thing in a recording. `thrown` and every look are on one clock, in seconds.
class ThrowWatch {
 public:
  explicit ThrowWatch(double thrown) : thrown_(thrown) {}
  // The explosion that is its own (core/world_blasts.h BlastList::OfThrows).
  struct Blast {
    double seconds = 0;
    float at[3] = {};
    int kind = kNoBlast;
  };
  // `at`: where it is, null when the game has it no more, or not yet. `blast`: null for none yet.
  // `turn`: entity rotation in radians (pitch, roll, yaw), optional.
  void Look(double seconds, const float* at, const Blast* blast, const float* turn = nullptr);
  bool over() const { return over_; }
  bool seen() const { return seen_; }
  bool gone() const { return gone_at_ >= 0; }
  bool lies() const { return lies_; }
  const float* last() const { return seen_ ? last_ : nullptr; }
  Landed landed() const { return landed_; }
  const std::vector<FlightKey>& flight() const { return landed_.flight; }

 private:
  void GoesOff(const Blast& blast);
  double thrown_ = 0, gone_at_ = -1;
  float last_[3] = {};
  float last_turn_[3] = {};
  bool seen_ = false, over_ = false, lies_ = false;
  Landed landed_;
};

}  // namespace gta6d
