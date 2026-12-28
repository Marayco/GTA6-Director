#pragma once

// What becomes of a thrown weapon. While a recording runs, what somebody threw is followed from tick to tick until it goes off
// (ThrowWatch): the shot keeps where and when that was, and with which of the game's explosions (core/gunplay.h Landed). When
// the film throws it again (ThrowPlayed) the game's own goes off by itself; where none does, the recorded one is set at its
// moment. Nothing here touches the game (plugin/throws.h does).

#include "core/gunplay.h"

namespace gta6d {

inline constexpr int kNoBlast = -1;
// Something thrown that moves less than this from one look to the next lies there (metres).
inline constexpr float kLiesStill = 0.1f;
// The game may read a thrown thing in before it lets go of it: so long it is looked for (seconds).
inline constexpr double kThrowComesWithin = 3.0;
// Once it is gone its explosion is looked for this long.
inline constexpr double kBlastWithin = 0.5;
// And it is followed no longer than this: a bomb that sticks lies there until somebody sets it off.
inline constexpr double kThrowFollowed = 30.0;
// One that is in the air yet may go off so much later than in the recording: it was held for a while then.
inline constexpr double kBlastMayBeLate = 1.5;

// A thrown thing in a recording. `thrown` and every look are on one clock, in seconds.
class ThrowWatch {
 public:
  explicit ThrowWatch(double thrown) : thrown_(thrown) {}
  // `at`: where it is, null when the game has it no more, or not yet. `blast`: which explosion there is where it is or was
  // last, kNoBlast for none; one it only flies past is not its own.
  void Look(double seconds, const float* at, int blast);
  bool over() const { return over_; }
  bool seen() const { return seen_; }
  const float* last() const { return seen_ ? last_ : nullptr; }
  Landed landed() const { return landed_; }

 private:
  void GoesOff(double seconds, int blast);
  double thrown_ = 0, gone_at_ = -1;
  float last_[3] = {};
  bool seen_ = false, over_ = false;
  Landed landed_;
};

// The same thing thrown again as the film plays. `since`: seconds of the film from its throw.
class ThrowPlayed {
 public:
  explicit ThrowPlayed(const Landed& recorded) : recorded_(recorded) {}
  // `there`: the game has it in the air or lying there. `blast`: an explosion where it was last. True once, when the recorded
  // explosion is to be set: its moment has come and the game's own does not.
  bool Look(double since, bool there, bool blast);
  bool over() const { return over_; }
  bool seen() const { return seen_; }
  bool went_off() const { return went_off_; }   // by itself

 private:
  Landed recorded_;
  bool seen_ = false, over_ = false, went_off_ = false;
};

// Where the film throws it to: where the person aimed (`aimed`), as one that rolled on or bounced does so again; but where it
// went off when that was farther away than this (metres): the aim's line may have met something else than it did. Returns
// whether it is the latter.
inline constexpr float kRollsOn = 4.0f;
bool ThrownTo(const Landed& recorded, const float aimed[3], float to[3]);

}  // namespace gta6d
