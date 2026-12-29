#pragma once

// The film went back over a blast: the vehicle is made anew, and that takes a second or two until it can be seen (it is made, its look
// comes on, then the damage it had as its recording began, and the game draws it only once it has faded in). Its place was empty for
// that long, or a wreck stood beside pumps that were whole again. So the wreck stays in sight, and the world's things around it as they
// are, until the new one is ready; then all of it changes in one tick. Nobody waits for that: a film that plays goes on.

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "core/scenery_watch.h"

namespace gta6d {

struct StayNow {
  double seconds = 0;     // a steady clock's
  uint64_t film = 0;      // the open film (Document::serial)
  bool wanted = true;     // the vehicle is to be seen where the film is now, and as it was made before
  // The one made in its place: it is there and stands where the film has it, its look is on, so is its damage, the game draws it.
  bool made = false, look = false, damage = false, drawn = false;
  bool plays = false;     // the film goes on by itself
  double blast_in = 1e9;  // seconds of the film until it blows up (again), 0 or less once it has
  double breaks_in = 1e9; // ... and until it breaks again the first of what waits with the wreck (SceneryWaits)
  bool others = false;    // one near it that stays as well waits for its new one yet (OthersToCome)
};

enum class StayDoes {
  Stays,     // the wreck is seen; the new one is not to be (hides)
  Changes,   // the wreck goes and the new one is seen
  Goes,      // the wreck goes, whatever has become of the new one
  Returns,   // the film stands past the blast again: the wreck is its vehicle, and the new one goes
};

class WreckStay {
 public:
  static constexpr double kMost = 3.0;     // seconds
  static constexpr double kBefore = 0.5;   // seconds of a playing film: so long before a blast all is whole, if there is any

  WreckStay(uint64_t film, double seconds) : film_(film), since_(seconds) {}

  // Whether the new one could be seen now. Hidden it is not drawn: that it was once is enough, also before it is on its place.
  bool Ready(const StayNow& now) {
    drawn_ = drawn_ || now.drawn;
    return now.made && now.look && now.damage && drawn_;
  }
  // Once a tick.
  StayDoes Tick(const StayNow& now) {
    const bool ready = Ready(now);
    if (now.film != film_ || !now.wanted) return StayDoes::Goes;
    if (!now.plays && now.blast_in <= 0) return StayDoes::Returns;
    if (now.plays && std::min(now.blast_in, now.breaks_in) < kBefore) return StayDoes::Goes;
    if (ready && !now.others) return StayDoes::Changes;
    return now.seconds - since_ >= kMost ? StayDoes::Goes : StayDoes::Stays;
  }

  // The game draws the new one, and it is not to be seen yet: it is to be hidden for as long as the wreck stays.
  bool hides() const { return drawn_; }
  double since() const { return since_; }

 private:
  uint64_t film_;
  double since_;
  bool drawn_ = false;
};

// A wreck in sight before its blast, for the world's things around it.
struct SceneryWreck {
  int item = 0;           // whose it is
  float at[3] = {};       // where it lies
  float mark[3] = {};     // where the one made in its place is let down ...
  float clear = 0;        // ... and so far around that, metres, nothing is to lie about
  double next = SceneryKeeper::kUnknown;   // the frame at which the film breaks again the first of what waits with it
};

// What of the world's things waits with such wrecks: what lies near one is put right in the tick it goes in, or it would stand beside
// whole pumps. All else is put right at once, and so is what lies about where the new one is let down: it would come to rest on that,
// and keep the height for its whole drive.
class SceneryWaits {
 public:
  static constexpr float kReach = 2 * SceneryRewind::kFlames;   // metres from a wreck

  // In each tick in which things are put right, before the others: the wrecks there are now.
  void Wrecks(std::vector<SceneryWreck> wrecks) { wrecks_ = std::move(wrecks); }

  // Takes out of the things that are due those that wait.
  void Things(std::vector<SceneryKeeper::Change>* due) {
    if (wrecks_.empty()) return;
    const auto waits = [&](const SceneryKeeper::Change& change) {
      return !InTheWay(change) && Near(change.is.at, change.was.at, change.at);
    };
    due->erase(std::remove_if(due->begin(), due->end(), waits), due->end());
  }

  // The places where fires and marks go out in this tick: of `clear`, and of those that waited until now, all but those that wait.
  // Where the film has done by its frame what burns there (`marks`) they are its own again.
  std::vector<SceneryMark> Fires(std::vector<SceneryMark> clear, double frame, const std::vector<SceneryMark>& marks) {
    if (wrecks_.empty() && waiting_.empty()) return clear;
    for (const SceneryMark& one : waiting_) {
      const bool again = std::any_of(marks.begin(), marks.end(), [&](const SceneryMark& mark) {
        return mark.burns && mark.frame <= frame && SceneryAway(mark.at, one.at) < 1.0f;
      });
      if (!again) clear.push_back(one);
    }
    waiting_.clear();
    std::vector<SceneryMark> now;
    for (const SceneryMark& one : clear) {
      const bool waits = Near(one.at, one.at, one.frame > frame ? one.frame : SceneryKeeper::kUnknown);
      (waits ? waiting_ : now).push_back(one);
    }
    return now;
  }

  // SceneryWreck::next of a vehicle's wreck, by the last tick; far off for none.
  double Next(int item) const {
    for (const SceneryWreck& wreck : wrecks_) {
      if (wreck.item == item) return wreck.next;
    }
    return SceneryKeeper::kUnknown;
  }

 private:
  bool InTheWay(const SceneryKeeper::Change& change) const {
    return (!change.of_the_map || change.moved || change.bent) && std::any_of(wrecks_.begin(), wrecks_.end(), [&](const SceneryWreck& wreck) {
             return SceneryAway(change.is.at, wreck.mark) < wreck.clear;
           });
  }
  // Whether what is at a place, or was, waits with any of them. The film does it again at `frame`.
  bool Near(const float is[3], const float was[3], double frame) {
    bool near_one = false;
    for (SceneryWreck& wreck : wrecks_) {
      if (SceneryAway(is, wreck.at) >= kReach && SceneryAway(was, wreck.at) >= kReach) continue;
      wreck.next = std::min(wreck.next, frame);
      near_one = true;
    }
    return near_one;
  }

  std::vector<SceneryWreck> wrecks_;
  std::vector<SceneryMark> waiting_;
};

// Of the wrecks that stay, whether one near the wreck `me` waits for its new one yet: what lies between them changes once, and so they
// go together.
struct StayPlace {
  float at[3] = {};
  bool ready = false;   // WreckStay::Ready, or it goes anyway
};
inline bool OthersToCome(const std::vector<StayPlace>& all, size_t me) {
  return std::any_of(all.begin(), all.end(),
                     [&](const StayPlace& one) { return !one.ready && SceneryAway(one.at, all[me].at) < SceneryWaits::kReach; });
}

// What burns on a wreck and around it goes out in the tick it goes out of sight in, and once more as the one made in its place is
// seen: a flame burned on under a whole car for three seconds (2026-12-28).
class WreckFires {
 public:
  static constexpr float kReach = 6.0f;    // metres around the wreck
  static constexpr double kMost = 10.0;    // seconds: one that is not seen by then is not waited for

  // As it goes, in the film `film` at `seconds` of a steady clock.
  WreckFires(uint64_t film, double seconds, const float at[3]) : film_(film), since_(seconds) { std::copy(at, at + 3, at_); }

  // Once a tick from that one on; `seen`: the one made in its place is. Whether the fires there are put out now.
  bool Tick(uint64_t film, double seconds, bool seen) {
    const bool out = !over_ && film == film_ && (goes_ || seen);
    over_ = over_ || film != film_ || seen || seconds - since_ >= kMost;
    goes_ = false;
    return out;
  }
  bool over() const { return over_; }
  const float* at() const { return at_; }

 private:
  uint64_t film_;
  double since_;
  float at_[3];
  bool goes_ = true, over_ = false;
};

}  // namespace gta6d
