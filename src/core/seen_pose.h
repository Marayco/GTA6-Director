#pragma once

// The camera's pose the presented picture was drawn from.
//
// The game draws a frame while its scripts make the next ones, so the picture presented now shows the camera as it
// was given to the game one to three presented frames ago. The editor's marks over the picture (an actor's ring and
// name, walks, drives, lights) drawn with the newest pose run ahead of the picture while the camera moves.
//
// How many frames is not one number: while the game waits for its frame rate's limit, two finished frames stand
// before the one presented; where it does not reach the limit, none does. But each of the game's frames is
// presented once, so the frame in the picture is the count of presents less a number that stays (PictureFrame). With
// frame generation there are more pictures than frames, some of them between two: core/shown_frame.h.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "core/fly_camera.h"

namespace gta6d {

template <typename Pose, size_t kKept = 16>
class PoseHistory {
 public:
  // A pose given to the game in its frame `frame`.
  void Push(uint64_t frame, const Pose& pose) {
    Given& given = given_[count_ % kKept];
    given.frame = frame;
    given.pose = pose;
    ++count_;
  }
  // The newest pose given in the frame `seen` or before it; false when none is kept (then the caller has the newest, or
  // nothing).
  bool Seen(uint64_t seen, Pose* out) const {
    const size_t kept = count_ < kKept ? static_cast<size_t>(count_) : kKept;
    for (size_t back = 0; back < kept; ++back) {
      const Given& given = given_[(count_ - 1 - back) % kKept];
      if (given.frame > seen) continue;
      *out = given.pose;
      return true;
    }
    return false;
  }
  // The two poses a picture at the moment `at` lies between, counted in the game's frames (12.5: half way from the frame 12
  // to the 13), and how far it is from the first to the second. At a whole frame both are the one Seen gives, and so
  // they are where nothing newer is kept.
  bool Around(double at, Pose* before, Pose* after, float* part) const {
    const double whole = std::floor(std::max(at, 0.0));
    const uint64_t seen = static_cast<uint64_t>(whole);
    *part = 0;
    const size_t kept = count_ < kKept ? static_cast<size_t>(count_) : kKept;
    const Given* next = nullptr;
    for (size_t back = 0; back < kept; ++back) {
      const Given& given = given_[(count_ - 1 - back) % kKept];
      if (given.frame > seen) {
        if (!next || given.frame != next->frame) next = &given;   // of two in one frame the newest
        continue;
      }
      *before = *after = given.pose;
      if (next && at > whole) {
        *after = next->pose;
        *part = static_cast<float>((at - static_cast<double>(given.frame)) / static_cast<double>(next->frame - given.frame));
      }
      return true;
    }
    return false;
  }
  // The pose given `back` poses before the newest one, and its frame.
  bool Back(size_t back, Pose* out, uint64_t* frame) const {
    if (back >= kKept || back >= count_) return false;
    const Given& given = given_[(count_ - 1 - back) % kKept];
    *out = given.pose;
    *frame = given.frame;
    return true;
  }
  uint64_t count() const { return count_; }
  void Clear() { count_ = 0; }

 private:
  struct Given {
    uint64_t frame = 0;
    Pose pose{};
  };
  std::array<Given, kKept> given_{};
  uint64_t count_ = 0;
};

// Of what each tick gives for its picture, that of the picture being presented, of the game's frame `seen`: the newest is for
// one that comes one to three pictures later, and at a cut it is for another shot. `settled`: the picture is taken once its
// view stands (a still, a video's), and `newest` is right whatever frame it is taken for.
template <typename Given, size_t kKept>
Given GivenForPicture(const PoseHistory<Given, kKept>& kept, uint64_t seen, const Given& newest, bool settled) {
  Given given = newest;
  if (!settled) kept.Seen(seen, &given);
  return given;
}

// Finished frames that stand before the one presented, at most, and the presents a picture then is behind its pose.
inline constexpr int kMostWaiting = 2;
inline constexpr int kMostPictureLag = kMostWaiting + 1;

// Which of the game's frames is in the picture being presented. Told of every present, on the presenting thread.
class PictureFrame {
 public:
  // The `present`th present; the scripts ran last in the game's frame `at_tick`, and its timers have counted to `now`.
  // `ms` is the time. `limited`: frames that come evenly come at the limit; frame generation paces them otherwise.
  // Returns the frame in the picture.
  uint64_t Present(uint64_t present, uint64_t at_tick, uint64_t now, double ms, bool limited = true) {
    const double took = ms - ms_;
    ms_ = ms;
    // Without the scripts (its pause menu, loading) the last tick's frame says nothing of the one drawn last.
    if (now <= at_tick + 1) {
      const int64_t newest = static_cast<int64_t>(present) - static_cast<int64_t>(at_tick);
      // A picture is of no later frame than the newest, and of none before the ones that can wait: seen once at the
      // limit and once below it, the number is exact.
      // (The first frame without the scripts looks like one more present: twice in a row it is one.)
      const int64_t least = learning_ ? std::min(newest, last_) : newest - 1;
      // For a moment one more can wait (after loading): only what lasts takes the number down.
      above_ = less_ > newest + kMostWaiting ? above_ + 1 : 0;
      if (!known_ || above_ >= kLasts) less_ = newest + kMostWaiting;
      else if (less_ < least) less_ = least;
      // Where it lasted longer the number is one short. Frames that come evenly for so long come at the limit, where as
      // many wait as can.
      if (!limited || !learning_ || newest != last_) even_ = 0;
      if (even_ == 0) even_ms_ = took;
      even_ = std::fabs(took - even_ms_) < kEven * even_ms_ ? std::min(even_ + 1, kEvenPresents) : std::max(even_ - kUnevenCosts, 0);
      if (even_ == kEvenPresents && less_ == newest + kMostWaiting - 1) less_ = newest + kMostWaiting;
      known_ = learning_ = true;
      last_ = newest;
    } else {
      learning_ = false;
      even_ = 0;
    }
    const int64_t frame = static_cast<int64_t>(present) - less_;
    return frame > 0 ? static_cast<uint64_t>(frame) : 0;
  }

 private:
  static constexpr int kEvenPresents = 90;
  static constexpr int kUnevenCosts = 15;   // presents: a hitch now and then is no other rate
  static constexpr double kEven = 0.04;     // of the time a present takes
  static constexpr int kLasts = 10;         // presents
  int64_t less_ = 0, last_ = 0;
  double ms_ = 0, even_ms_ = 0;
  int even_ = 0, above_ = 0;
  bool known_ = false, learning_ = false;
};

// The camera `part` of the way from one pose to the next, its angles the short way round. Two that are too far apart for
// one frame are a cut: the nearer one then.
inline FlyPose PoseBetween(const FlyPose& from, const FlyPose& to, float part) {
  constexpr float kMostStep = 8.0f, kMostTurn = 1.0f;   // metres and radians
  constexpr float kWhole = 6.283185307f;
  if (part <= 0) return from;
  const float turn[3] = {std::remainder(to.yaw - from.yaw, kWhole), std::remainder(to.pitch - from.pitch, kWhole),
                         std::remainder(to.roll - from.roll, kWhole)};
  const float step = std::hypot(to.position[0] - from.position[0], to.position[1] - from.position[1], to.position[2] - from.position[2]);
  if (step > kMostStep || std::fabs(turn[0]) > kMostTurn || std::fabs(turn[1]) > kMostTurn) return part < 0.5f ? from : to;
  FlyPose pose = from;
  for (int i = 0; i < 3; ++i) pose.position[i] += (to.position[i] - from.position[i]) * part;
  pose.yaw += turn[0] * part;
  pose.pitch += turn[1] * part;
  pose.roll += turn[2] * part;
  return pose;
}

}  // namespace gta6d
