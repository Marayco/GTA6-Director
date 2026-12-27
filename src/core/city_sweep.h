#pragma once

// How a sweep over the city's own people and vehicles (plugin/population.cpp) goes through all of them without asking the
// game for more than a little in any one frame: who is around is collected first, then each is looked at once, the nearest to
// the camera first, over as many steps as it takes. One that is hidden stays in the game, so whoever is behind it must not
// have to wait for its place.
//
// Nothing here asks the game.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

namespace gta6d {

using CityKey = std::pair<uint64_t, uint64_t>;   // the game's two cells for one

// What one step may take: about so many natives, and so long. More in the first sweep after the camera came on: the film's
// recorded street comes in at once, and is not to meet the city's own.
class CityBudget {
 public:
  static constexpr int kNatives = 600, kFirstNatives = 12000;
  static constexpr double kSeconds = 0.002, kFirstSeconds = 0.012;
  explicit CityBudget(bool first = false) : natives_(first ? kFirstNatives : kNatives), seconds_(first ? kFirstSeconds : kSeconds) {}
  // Whether there is room for another look. The first of a step always has it, or nothing would ever be done.
  bool More(double seconds) const { return spent_ == 0 || (spent_ < natives_ && seconds < seconds_); }
  void Spend(int natives) { spent_ += std::max(1, natives); }

 private:
  int natives_ = kNatives;
  double seconds_ = kSeconds;
  int spent_ = 0;
};

class CityRound {
 public:
  struct Found {
    CityKey who;
    bool vehicle = false;
    float away = 0;   // metres from the camera
  };

  // The game's lists of who is near somebody are short: so many of those found who are not hidden are asked for theirs
  // too. Those that count for nothing (the film's own, and everybody hidden already) are all asked, or a sweep would reach
  // no further than the first ring that was hidden.
  static constexpr int kHops = 24;

  // One whose lists are to be read, once each.
  void Source(const CityKey& who, bool counts) {
    if (counts && hops_ >= kHops) return;
    if (!asked_.insert(who).second) return;
    hops_ += counts ? 1 : 0;
    sources_.push_back(who);
  }
  bool NextSource(CityKey* who) {
    if (source_ >= sources_.size()) return false;
    *who = sources_[source_++];
    return true;
  }

  // Whether it was met in this round before; from now on it was.
  bool Met(const CityKey& who) { return !met_.insert(who).second; }
  void Add(const CityKey& who, bool vehicle, float away) { found_.push_back({who, vehicle, away}); }

  // Everybody is collected: they are gone through, the nearest first.
  void Collected() {
    std::stable_sort(found_.begin(), found_.end(), [](const Found& a, const Found& b) { return a.away < b.away; });
    collected_ = true;
  }
  bool collected() const { return collected_; }
  bool Next(Found* one) {
    if (next_ >= found_.size()) return false;
    *one = found_[next_++];
    return true;
  }
  const std::vector<Found>& found() const { return found_; }

 private:
  std::vector<CityKey> sources_;
  std::set<CityKey> asked_, met_;
  std::vector<Found> found_;
  size_t source_ = 0, next_ = 0;
  int hops_ = 0;
  bool collected_ = false;
};

}  // namespace gta6d
