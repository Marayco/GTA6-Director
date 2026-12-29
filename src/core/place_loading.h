#pragma once

// Whether the game is still loading the place its camera looks at.
//
// Nothing in the game's memory says so (its count of streaming requests is 0 or 2, whatever is drawn), but what it reads
// does. Measured with a film opened in another part of the map, world and camera standing, a picture looked at every second:
// while trees went from blobs to leaves and paving came to the ground, the game's process made 400 to 1200 reads a second,
// in every second of it, for 33 s. With the last piece in the picture it made 14, and nothing changed any more. The pieces
// themselves come up to ten seconds apart, so a picture that stands still says nothing.
//
// What else lives in the process reads too. On one PC it never came under 150 reads a second: no place was ever there, all
// pictures of all its videos "were taken while the game loaded more of the place", and each export waited its 20 s, or its
// two minutes, for nothing (2026-12-28). So more is loading only when it is more than what this process reads anyway, which
// is learned from the camera at rest in a place that is there.

#include <algorithm>
#include <cstdint>

namespace gta6d {

class PlaceLoading {
 public:
  static constexpr double kWindow = 0.9;        // seconds the reads are counted over: a look
  static constexpr double kBusyReads = 150.0;   // reads a second: fewer are no loading on any PC
  static constexpr double kMore = 100.0;        // ... and this many more than is usual here are some
  static constexpr double kMoreShare = 0.25;    // ... or this share of what is usual, when that is more
  static constexpr double kOfPeak = 0.3;        // not knowing that, less than this share of the most since the landing is none
  static constexpr double kLoads = 3.0;         // seconds of that on end until it is said (Loads): a piece now and then is none
  static constexpr double kOver = 2.5;          // ... and said no more after this long without
  static constexpr double kThere = 3.0;         // seconds of calm after which the place is there, and its reads are the usual ones
  static constexpr double kThereAtLast = 60.0;  // ... or this long after the landing, calm or not
  static constexpr double kApart = 3 * kWindow; // seconds: a look over longer says nothing of what is usual
  static constexpr double kLevel = 1.4;         // looks of which the most is no more than this times the least are level: a place
                                                // that loads reads three times as much in one second as in another
  static constexpr int kLevelLooks = 4;         // so many of them on end are the usual reads where nothing has landed yet
  static constexpr int kLevelLanded = 15;       // ... and where something has: a load that runs out falls by more in that time
  static constexpr int kRow = 3;                // looks on end, the most of which is one word on what is usual
  static constexpr int kKept = 67;              // of those words the last minute's; the lowest counts

  // The camera was put somewhere else at `now`: that place is not there yet, whatever is read in the first moment.
  void Landed(double now) {
    landed_ = true;
    since_ = now;
    here_ = false;
    peak_ = 0;
    in_row_ = level_ = 0;
  }

  // `reads`: how many the process has made in all, at `now` (seconds, on any clock that goes forward). `rests`: the camera
  // has been where it is, so that what is usual can be learned.
  void See(double now, uint64_t reads, bool rests = true) {
    if (from_ < 0) {
      from_ = busy_at_ = began_ = now;
      if (!landed_) since_ = now;
      reads_ = reads;
      return;
    }
    const double passed = now - from_;
    if (passed < kWindow) return;
    rate_ = reads >= reads_ ? static_cast<double>(reads - reads_) / passed : 0.0;
    if (rate_ > limit()) {
      if (from_ - busy_at_ > kOver || !busy_) began_ = from_;
      busy_ = true;
      busy_at_ = now;
    } else if (now - busy_at_ > kOver) {
      busy_ = false;
    }
    if (rests && passed <= kApart) Learn(now);
    else in_row_ = level_ = 0;
    from_ = now;
    reads_ = reads;
  }
  // For how long nothing much was read. Counted from the first look, so that not knowing is no calm.
  double CalmFor(double now) const { return from_ < 0 ? 0.0 : now - busy_at_; }
  // It loads a place, for the person to be told.
  bool Loads(double now) const { return busy_ && now - busy_at_ <= kOver && busy_at_ - began_ >= kLoads; }
  double rate() const { return rate_; }
  // More reads a second than this are loading, as far as is known now.
  double limit() const {
    if (usual_ >= 0) return std::max(kBusyReads, usual_ + std::max(kMore, kMoreShare * usual_));
    return std::max(kBusyReads, kOfPeak * peak_);
  }
  // What the process reads a second in a place that is there; below 0 when that is not known yet.
  double usual() const { return usual_; }

 private:
  void Learn(double now) {
    for (int i = kRow - 1; i > 0; --i) row_[i] = row_[i - 1];
    row_[0] = rate_;
    in_row_ = std::min(in_row_ + 1, kRow);
    const bool row = in_row_ == kRow;
    if (row && landed_) peak_ = std::max(peak_, *std::min_element(row_, row_ + kRow));
    if (std::min(now - busy_at_, now - since_) >= kThere || now - since_ >= kThereAtLast) here_ = true;
    if (here_) {
      if (row) Keep(*std::max_element(row_, row_ + kRow));
      return;
    }
    if (usual_ >= 0) return;
    // Nothing is known of this process, and it was never calm. When it reads evenly on and on, that is no place.
    if (level_ > 0 && std::max(high_, rate_) <= kLevel * std::min(low_, rate_)) {
      high_ = std::max(high_, rate_);
      low_ = std::min(low_, rate_);
      ++level_;
    } else {
      high_ = low_ = rate_;
      level_ = 1;
      level_from_ = from_;
    }
    if (level_ < (landed_ ? kLevelLanded : kLevelLooks)) return;
    here_ = true;
    Keep(high_);
    busy_ = false;
    busy_at_ = level_from_;   // it was calm all along
  }
  void Keep(double most) {
    kept_[next_] = most;
    next_ = (next_ + 1) % kKept;
    count_ = std::min(count_ + 1, kKept);
    usual_ = *std::min_element(kept_, kept_ + count_);
  }

  double from_ = -1, busy_at_ = 0, began_ = 0, rate_ = 0;
  uint64_t reads_ = 0;
  bool busy_ = false;
  double since_ = 0;                  // the last landing, or the first look
  bool landed_ = false;               // there was one
  bool here_ = false;                 // the place is there: what is read now is the usual
  double peak_ = 0;                   // the most reads a second since the landing, in each look of a row
  double row_[kRow] = {};             // the last looks
  int in_row_ = 0;
  double high_ = 0, low_ = 0, level_from_ = 0;   // of the level looks up to now
  int level_ = 0;
  double kept_[kKept] = {}, usual_ = -1;
  int next_ = 0, count_ = 0;
};

// The place a view was put in comes after it, and a view that settled (core/world_time.h ViewSettle) has settled before
// that: once the place is there the world is to run for it once more. Where the reads never say so, that is done at the
// latest some time after the landing, once; and once more should the place come after all.
class PlaceComes {
 public:
  static constexpr double kCalm = PlaceLoading::kThere;   // seconds nothing much is read for; its reads begin a moment late
  static constexpr double kMost = 40.0;                   // seconds after the landing: longer than the 33 s one was seen to take
  static constexpr double kSoon = 6.0;                    // ... after which most of it is there, whatever the reads say

  // The camera was put somewhere at `now` (seconds).
  void Landed(double now) {
    landed_at_ = now;
    waits_ = true;
    there_ = came_ = counted_ = late_ = ran_late_ = soon_ = false;
  }
  // Each tick, `calm`: for how long the game has read nothing much. True in the one tick in which the place is found to be
  // there, or taken to be after all that time.
  bool See(double now, double calm) {
    there_ = came_ = false;
    const double since = now - landed_at_;
    if (!waits_ || since < kCalm) return false;
    calm_ = calm >= kCalm;
    there_ = calm_ || (since >= kMost && !ran_late_);
    if (!there_ || (counted_ && !(late_ && calm_))) return false;
    came_ = counted_ = true;
    late_ = !calm_;
    return true;
  }
  // The last look found it so.
  bool came() const { return came_; }
  // Once for a place, when it is still on its way after some seconds: what has come by then is worth a light of its own.
  bool Unsure(double now) {
    if (!comes() || soon_ || now - landed_at_ < kSoon) return false;
    soon_ = true;
    return true;
  }
  // Something is new: the place, or what the world still has to run for.
  bool waits() const { return waits_; }
  // The world is to run for it now.
  bool there() const { return there_; }
  // It is still on its way.
  bool comes() const { return waits_ && !counted_; }
  // It is, and the world is still to run for it: a picture waits.
  bool owes() const { return waits_ && !there_ && !ran_late_; }
  // The world has run for it.
  void Ran() {
    if (!there_) return;
    if (calm_) waits_ = false;
    else ran_late_ = true;
    there_ = false;
  }
  // It need not any more.
  void Drop() { waits_ = there_ = false; }

 private:
  double landed_at_ = 0;
  bool waits_ = false, there_ = false, came_ = false, calm_ = false;
  bool soon_ = false;       // Unsure has said it
  bool counted_ = false;    // the place has been said to be there
  bool late_ = false;       // ... because of the time only
  bool ran_late_ = false;   // and the world ran for that
};

}  // namespace gta6d
