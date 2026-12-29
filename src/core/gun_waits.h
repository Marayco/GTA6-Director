#pragma once

// Nothing of the film begins with an empty hand that had a weapon: a video and a still wait until it is there (core/weapon_wait.h
// Awaited), and a film that is played from the editor, or goes round, stands at its first moment for a little while. One that is
// played while its people and vehicles are still being loaded stands there until they have come (PlayWaitsForTheScene).

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "core/scene_arrival.h"

namespace gta6d {

// Which actors' weapons are to be in the hand and are not yet, and whose are there.
struct GunsNow {
  std::vector<int> to_come, there;
};

class PlayWaits {
 public:
  static constexpr double kMostSeconds = 3.0;
  enum class Begins { Not, Played, Round };
  // Each tick of a film that plays, before it goes on: whether it stands there in this tick. `begins`: it was started since the
  // last tick, or went round in that. `guns`: at the moment it is at; `seen`: that they were looked at since it came there.
  // `now`: the clock's seconds. Whose weapon does not come within kMostSeconds is not waited for again as the film goes round,
  // until it was there.
  bool Waits(Begins begins, const GunsNow& guns, bool seen, double now) {
    if (begins == Begins::Played) without_.clear();
    for (const int item : guns.there) without_.erase(item);
    if (begins != Begins::Not) {
      open_ = true;
      since_ = now;
      missing_.clear();
    }
    if (!open_) return false;
    const bool late = now - since_ >= kMostSeconds;
    if (!seen && !late) return true;
    missing_.clear();
    for (const int item : guns.to_come) {
      if (without_.count(item) == 0) missing_.push_back(item);
    }
    if (!missing_.empty() && !late) return true;
    without_.insert(missing_.begin(), missing_.end());
    open_ = false;
    took_ = now - since_;
    return false;
  }
  // The film stands by itself, or a video is made: nothing waits here.
  void Stops() { open_ = false; }
  double took() const { return took_; }                             // seconds, of the last time it stood
  const std::vector<int>& missing() const { return missing_; }      // whose it goes on without

 private:
  bool open_ = false;
  double since_ = 0, took_ = 0;
  std::vector<int> missing_;
  std::set<int> without_;
};

// Somebody plays the film: it stands at that moment until the people and vehicles that are wanted there, and in the seconds after
// it, are there with their looks. Played 33 s after it was opened, on a slow disk with little free memory, 17 of 19 people came in
// during the play and 172 of its 268 shots were never fired (2026-12-29). Who is given up is not among them, and it ends in any case.
class PlayWaitsForTheScene {
 public:
  // The last of them was there with its look 99 s after Play was pressed that day, and 47 s of those went by with nobody coming.
  static constexpr double kMostSeconds = 120.0;
  static constexpr double kNobodyComes = 60.0;
  static constexpr double kSoon = 10.0;   // seconds of the film after the moment it is played from
  // Each tick of a film that plays, while on() or when somebody `played` it since the last tick: whether it stands there in this one.
  // `comes`: of those wanted alone; `seen`: the film's people were looked at since it came to this moment `at`. `now`: the clock's
  // seconds. Played again after the person ended a wait at that moment it goes; and so it does while as many are missing as when
  // nobody came any more. With fewer somebody came since: the others may too.
  bool Waits(bool played, const ArrivalNow& comes, bool seen, uint64_t film, double at, double now) {
    const int here = comes.people_here + comes.people_dressed + comes.vehicles_here;
    const int missing = 2 * comes.people + comes.vehicles - here;
    if (film != film_ || (played && missing < vain_) || (seen && missing <= 0)) vain_ = 0;
    if (played) {
      on_ = !(ended_ && film == film_ && at == at_);
      ended_ = false;
      since_ = came_ = now;
      most_ = here;
    }
    film_ = film;
    at_ = at;
    if (!on_) return false;
    if (here > most_) came_ = now;
    most_ = std::max(most_, here);
    took_ = now - since_;
    if (now - came_ >= kNobodyComes) vain_ = std::max(0, missing);
    on_ = took_ < kMostSeconds && now - came_ < kNobodyComes && (!seen || missing > vain_);
    return on_;
  }
  // The film stands by itself: the person paused it.
  void Stops() {
    ended_ = ended_ || on_;
    on_ = false;
  }
  bool on() const { return on_; }
  double took() const { return took_; }   // seconds, so far or of the last time

 private:
  bool on_ = false, ended_ = false;
  uint64_t film_ = 0;
  double at_ = 0, since_ = 0, came_ = 0, took_ = 0;
  int most_ = 0, vain_ = 0;
};

// The shots of one play of the film: those whose gun was not in the hand yet went as bullets from there, with no flash and no
// sound of the gun.
class ShotsOfAPlay {
 public:
  void Fired(bool by_the_gun) { ++(by_the_gun ? by_the_gun_ : bullets_); }
  // Each tick, after its shots: what is to be said of the play that ended with it, or with the round it went; empty for nothing.
  std::string Says(bool runs, bool went_round) {
    if (runs && !went_round) return {};
    std::string says;
    if (bullets_ > 0) {
      says = std::to_string(bullets_) + " of the " + std::to_string(bullets_ + by_the_gun_) + " shots of this play went as bullets out of an empty hand";
    }
    bullets_ = by_the_gun_ = 0;
    return says;
  }

 private:
  int by_the_gun_ = 0, bullets_ = 0;
};

}  // namespace gta6d
