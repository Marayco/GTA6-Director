#pragma once

// Whether the game is still loading the place its camera looks at.
//
// Nothing in the game's memory says so (its count of streaming requests is 0 or 2, whatever is drawn), but what it reads
// does. Measured with a film opened in another part of the map, world and camera standing, a picture looked at every second:
// while trees went from blobs to leaves and paving came to the ground, the game's process made 400 to 1200 reads a second,
// in every second of it, for 33 s. With the last piece in the picture it made 14, and nothing changed any more. The pieces
// themselves come up to ten seconds apart, so a picture that stands still says nothing.

#include <cstdint>

namespace gta6d {

class PlaceLoading {
 public:
  static constexpr double kWindow = 0.9;        // seconds the reads are counted over
  static constexpr double kBusyReads = 150.0;   // reads a second: more is loading
  static constexpr double kLoads = 3.0;         // seconds of that on end until it is said (Loads): a piece now and then is none
  static constexpr double kOver = 2.5;          // ... and said no more after this long without

  // `reads`: how many the process has made in all, at `now` (seconds, on any clock that goes forward).
  void See(double now, uint64_t reads) {
    if (from_ < 0) {
      from_ = busy_at_ = began_ = now;
      reads_ = reads;
      return;
    }
    const double passed = now - from_;
    if (passed < kWindow) return;
    rate_ = reads >= reads_ ? static_cast<double>(reads - reads_) / passed : 0.0;
    if (rate_ > kBusyReads) {
      if (from_ - busy_at_ > kOver || !busy_) began_ = from_;
      busy_ = true;
      busy_at_ = now;
    } else if (now - busy_at_ > kOver) {
      busy_ = false;
    }
    from_ = now;
    reads_ = reads;
  }
  // For how long nothing much was read. Counted from the first look, so that not knowing is no calm.
  double CalmFor(double now) const { return from_ < 0 ? 0.0 : now - busy_at_; }
  // It loads a place, for the person to be told.
  bool Loads(double now) const { return busy_ && now - busy_at_ <= kOver && busy_at_ - began_ >= kLoads; }
  double rate() const { return rate_; }

 private:
  double from_ = -1, busy_at_ = 0, began_ = 0, rate_ = 0;
  uint64_t reads_ = 0;
  bool busy_ = false;
};

}  // namespace gta6d
