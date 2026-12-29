#pragma once

// Nothing of the film begins with an empty hand that had a weapon: a video and a still wait until it is there (core/weapon_wait.h
// Awaited), and a film that is played from the editor, or goes round, stands at its first moment for a little while.

#include <algorithm>
#include <set>
#include <string>
#include <vector>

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
