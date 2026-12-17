#pragma once

// The camera's pose the presented picture was drawn from.
//
// The game draws a frame while its scripts make the next ones, so the picture presented now shows the camera as it
// was given to the game a few presented frames ago. The editor's marks over the picture (an actor's ring and name,
// walks, drives, lights) drawn with the newest pose ran ahead of the picture while the camera moved and came back
// when it stopped. Measured that day with the camera turning steadily at 45 degrees a second past a car whose
// footprint the editor draws: the footprint sat where it sits in a still picture with the pose given when three
// fewer frames had been presented.

#include <array>
#include <cstddef>
#include <cstdint>

namespace gta6d {

template <typename Pose, size_t kKept = 16>
class PoseHistory {
 public:
  // A pose given to the game when `presents` frames had been presented.
  void Push(uint64_t presents, const Pose& pose) {
    Given& given = given_[count_ % kKept];
    given.presents = presents;
    given.pose = pose;
    ++count_;
  }
  // The newest pose given at least `lag` presented frames before `now`; false when none is kept (then the caller
  // has the newest, or nothing).
  bool Seen(uint64_t now, uint64_t lag, Pose* out) const {
    const size_t kept = count_ < kKept ? static_cast<size_t>(count_) : kKept;
    for (size_t back = 0; back < kept; ++back) {
      const Given& given = given_[(count_ - 1 - back) % kKept];
      if (given.presents + lag > now) continue;
      *out = given.pose;
      return true;
    }
    return false;
  }
  uint64_t count() const { return count_; }

 private:
  struct Given {
    uint64_t presents = 0;
    Pose pose{};
  };
  std::array<Given, kKept> given_{};
  uint64_t count_ = 0;
};

// Presented frames the picture is behind the pose given last (measured 2026-12-17; `fly lag` tries another).
inline constexpr int kPictureLagFrames = 3;

}  // namespace gta6d
