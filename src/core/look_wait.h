#pragma once

// Waiting for a look.
//
// A look is a whole outfit of a ped's own model. Putting one on takes the game a while the first
// time: the look's files come from disk, which is seconds, not frames. LookWait says, frame by frame,
// what to do next: ask the game for the files (again every second while they are not in), try to put
// the look on (as soon as the files are in; else from 0.75 s after the first ask, every 0.25 s while
// the game says not yet), or give up after ten seconds. The timing is Kerosene's (src/looks.cpp),
// found in the game by its author.

namespace gta6d {

struct LookWait {
  static constexpr double kFirstTry = 0.75;      // seconds after the start: the first try, if the files do not report in
  static constexpr double kRetryEvery = 0.25;    // seconds between tries while the game says not yet
  static constexpr double kAskEvery = 1.0;       // seconds between asks for the files while they are not in
  static constexpr double kGiveUpAfter = 10.0;   // seconds after the start
  static constexpr int kMostRefusals = 3;        // asks in a row the game turns away before giving up

  double began = -1;
  double next_try = 0;
  double next_ask = 0;
  int asks = 0;
  int tries = 0;
  int refusals = 0;

  void Begin(double now) {
    *this = LookWait();
    began = now;
    next_try = now + kFirstTry;
    next_ask = now;
  }
  // Whether to ask the game for the files now. Files that are in are never asked for.
  bool AskNow(double now, bool files_in) const { return began >= 0 && !files_in && now >= next_ask; }
  // The ask was made: `taken` is whether the game took it.
  void Asked(double now, bool taken) {
    ++asks;
    next_ask = now + kAskEvery;
    refusals = taken ? 0 : refusals + 1;
  }
  // The game turned the files away too often: there is no point in waiting.
  bool Refused() const { return refusals >= kMostRefusals; }
  // Whether to try to put the look on now. Files that are in need no wait before the first try.
  bool TryNow(double now, bool files_in) const {
    if (began < 0) return false;
    if (files_in && tries == 0) return true;
    return now >= next_try;
  }
  // A try was made and the game said not yet.
  void Tried(double now) {
    ++tries;
    next_try = now + kRetryEvery;
  }
  bool Over(double now) const { return began >= 0 && now - began >= kGiveUpAfter; }
};

// Whether a look that did not go on is asked for again. While the game loads (just started, or the camera sent far away)
// ten seconds are not enough, and one given up then leaves a film's person someone else. `told_for`: the seconds since it
// was first asked for; `dressed_over`: pieces of clothing went on since, which a whole look would take off again.
constexpr double kLookAskedForUpTo = 120.0;
inline bool LookAskedAgain(bool failed, bool dressed_over, double told_for) {
  return failed && !dressed_over && told_for < kLookAskedForUpTo;
}

}  // namespace gta6d
