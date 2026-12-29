#pragma once

// How far each person's middle is over their feet, for as long as a recording runs. A person is read by their middle and
// kept by their feet, on foot and in the capture of their movement alike: with two heights for the same one, whoever was
// played for a while and followed for the rest would float or sink in one of the two.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace gta6d {

// Until somebody has been measured, metres: a grown person's, and an animal's. What is kept before that has these feet, and
// a recorded body the measured ones (core/body_play.h BodyMeeting).
inline constexpr float kPersonMiddleOverFeet = 1.0f;
inline constexpr float kAnimalMiddleOverFeet = 0.35f;

class FeetHeights {
 public:
  static constexpr int kLooks = 30;   // the one played is looked at so many times, as they stand and walk; others once
  static constexpr int kMisses = 12;  // and no more once it did not show so often: they sit on a bench, or stand on a step
  // `standard`: until somebody has been measured.
  explicit FeetHeights(float standard) : standard_(standard) {}

  void Clear() { all_.clear(); }
  // The height of the person `a`, `b` (the game's handle). `measure` gives it as it is now, 0 when it does not show; it is
  // asked only when it is wanted, with somebody `on_foot`. `played`: the person plays them at the moment. Below 0, where it
  // cannot be looked now, settles nothing: they are measured once it can.
  template <typename Measure>
  float Of(uint64_t a, uint64_t b, bool on_foot, bool played, const Measure& measure) {
    One& one = Find(a, b);
    if (!on_foot || one.settled) return one.height;
    if (!played && one.looks > 0) {   // played until now
      one.settled = true;
      return one.height;
    }
    const float now = measure();
    if (now > 0) {
      one.height += (now - one.height) / static_cast<float>(++one.looks);
      one.settled = !played || one.looks >= kLooks;
    } else if (now == 0 && !played && ++one.misses >= kMisses) {
      one.settled = true;
    }
    return one.height;
  }

 private:
  struct One {
    uint64_t a = 0, b = 0;
    float height = 0;
    int looks = 0, misses = 0;
    bool settled = false;
  };
  One& Find(uint64_t a, uint64_t b) {
    for (One& one : all_) {
      if (one.a == a && one.b == b) return one;
    }
    all_.push_back({a, b, standard_, 0, 0, false});
    return all_.back();
  }

  float standard_;
  std::vector<One> all_;
};

}  // namespace gta6d
