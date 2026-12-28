#pragma once

// Which moment of the game is in the picture being presented, with frame generation as well.
//
// Without it each of the game's frames is one picture, and PictureFrame (core/seen_pose.h) says which. With it the card
// makes one to three more for each frame, and the plugin, which draws on the window's own pictures, is told of all of
// them: counted as frames they run ahead of what is seen. So the frames are counted where the host hands them over
// (Streamline's present call: once a frame), and the pictures are laid out between two of them. The generated ones come
// first, on the way from the frame before, then the frame itself; the card can only make them once it has both.
//
// Where the host's own call is not seen, a frame is taken to be handed over with every so many pictures, by the
// game's count of its frames. Which of the pictures is the game's own is then not known: right to less than a frame.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "core/seen_pose.h"

namespace gta6d {

// Frames to add to that moment while pictures are generated, for a card that holds them back by a whole one that nothing
// here can see: below 0 the picture is older. Tried in the running game with `fly shift`.
inline constexpr double kGeneratedShift = 0;

class ShownFrame {
 public:
  static constexpr int kMostEach = 6;

  // The game's frame its scripts ran last in, how far its timers have counted, and the time in milliseconds.
  struct Moment {
    uint64_t at_tick = 0, now = 0;
    double ms = 0;
  };

  // The host hands one of the game's frames over. Before any picture made of it, on whatever thread.
  void HostPresents(const Moment& at) {
    // Where the picture came within the host's own call, and none from elsewhere, there is no frame generation.
    const bool generates = hosts_ && !direct_;
    if (generates) {
      Learn(since_host_);
      // Pictures of the frame before are still to come: they were late, or one was never made. Twice in a row it is the
      // second, and the count starts over with this frame.
      late_ = behind_ > 0 || shown_ < each_ ? late_ + 1 : 0;
      if (late_ >= kLate) {
        behind_ = late_ = 0;
        shown_ = each_;
      }
    } else {
      behind_ = late_ = 0;
      shown_ = each_;
    }
    ++behind_;
    hosts_ = true;
    direct_ = false;
    others_ = other_ > 0;
    since_host_ = other_ = 0;
    host_now_ = at.now;
    before_ = picture_;
    ++count_;
    frame_ = picture_.Present(count_, at.at_tick, at.now, at.ms, !generates);
  }

  // A picture is presented. `within`: in the host's own call, which hands over the picture itself. Returns the moment it
  // shows, in the game's frames.
  double Present(const Moment& at, bool within) {
    ++presents_;
    if (within && hosts_ && !others_) {
      // Told of again with the numbers of this moment.
      if (!direct_) {
        picture_ = before_;
        frame_ = picture_.Present(count_, at.at_tick, at.now, at.ms);
      }
      direct_ = true;
      by_host_ = true;
      behind_ = 0;
      shown_ = each_;
      now_each_ = 1;
      steps_count_ = 0;
      return Told(static_cast<double>(frame_));
    }
    if (hosts_ && since_host_ < kQuiet) {
      ++since_host_;
      if (!within) {
        ++other_;
        direct_ = false;
      }
      by_host_ = true;
      steps_count_ = 0;
      if (shown_ < each_) {
        ++shown_;
      } else if (behind_ > 0) {
        --behind_;
        shown_ = 1;
      }   // else one more than expected: the frame itself again
      now_each_ = each_;
      return Told(static_cast<double>(frame_) - behind_ - static_cast<double>(each_ - shown_) / each_);
    }
    // The frames since then went uncounted.
    if (hosts_ && at.now > host_now_ && at.now - host_now_ < kQuiet * 2) count_ += at.now - host_now_ - 1;
    hosts_ = by_host_ = false;
    return Guess(at);
  }

  int each() const { return now_each_; }          // pictures for each of the game's frames
  bool by_host() const { return by_host_; }       // its frames are counted where the host hands them over

 private:
  static constexpr int kLate = 2;       // frames
  static constexpr int kSame = 3;       // frames in a row with as many pictures, to believe it
  static constexpr int kQuiet = 12;     // pictures without the host's call: it presents another way
  static constexpr size_t kSteps = 8;   // the game's frames the pictures are counted over, where the host's call is not seen
  static constexpr double kOther = 0.6;

  static double Told(double at) { return std::max(at, 0.0); }

  void Learn(int pictures) {
    same_ = pictures > 0 && pictures == last_pictures_ ? same_ + 1 : 1;
    last_pictures_ = pictures;
    if (pictures < 1 || same_ < kSame || std::min(pictures, kMostEach) == each_) return;
    each_ = std::min(pictures, kMostEach);
    shown_ = each_;
    behind_ = 0;
  }

  // One step of the game's count, and how everything stood at it.
  struct Step {
    uint64_t presents = 0, count = 0;
    PictureFrame picture;
  };

  double Guess(const Moment& at) {
    if (at.now != now_) {
      if (at.now != now_ + 1) steps_count_ = 0;
      now_ = at.now;
      steps_[steps_count_++ % (kSteps + 1)] = {presents_, count_, picture_};
      if (steps_count_ > kSteps) Rate();
    }
    phase_ = phase_ < guess_ ? phase_ + 1 : 1;
    if (phase_ == 1) {
      ++count_;
      frame_ = picture_.Present(count_, at.at_tick, at.now, at.ms, guess_ == 1);
    }
    now_each_ = guess_;
    return Told(static_cast<double>(frame_) - static_cast<double>(guess_ - phase_) / guess_);
  }

  // The pictures of the last steps, without the fullest and the emptiest. Where they are others than thought, what was
  // counted wrongly meanwhile is taken back.
  void Rate() {
    const auto step = [this](size_t back) -> const Step& { return steps_[(steps_count_ - 1 - back) % (kSteps + 1)]; };
    uint64_t sum = 0, most = 0, least = ~0ull;
    for (size_t i = 0; i < kSteps; ++i) {
      const uint64_t one = step(i).presents - step(i + 1).presents;
      sum += one;
      most = std::max(most, one);
      least = std::min(least, one);
    }
    const double rate = static_cast<double>(sum - most - least) / (kSteps - 2);
    if (rate > kMostEach + kOther || std::fabs(rate - guess_) < kOther) return;
    guess_ = std::clamp(static_cast<int>(std::lround(rate)), 1, kMostEach);
    const Step first = step(kSteps);
    count_ = first.count + kSteps;
    picture_ = first.picture;
    phase_ = guess_;
    steps_[0] = {presents_, count_, picture_};   // counted on from here
    steps_count_ = 1;
  }

  PictureFrame picture_, before_;   // before_: as it was at the host's last call
  uint64_t count_ = 0;              // the game's frames handed over
  uint64_t frame_ = 0;              // the one handed over last
  bool hosts_ = false;              // the host's calls are seen
  bool direct_ = false;             // and the picture came within the last one, the only one
  bool others_ = false;             // some came from elsewhere after the one before
  int other_ = 0;                   // ... and after the last
  bool by_host_ = false;
  int each_ = 2, now_each_ = 1;     // each_: while they are generated
  int shown_ = 2;                   // pictures shown of the frame they are at
  int behind_ = 0;                  // frames handed over after that one
  int late_ = 0;
  int since_host_ = 0, last_pictures_ = 0, same_ = 0;
  uint64_t host_now_ = 0;
  // Without the host's calls.
  uint64_t presents_ = 0, now_ = 0;
  int guess_ = 1, phase_ = 1;
  std::array<Step, kSteps + 1> steps_{};
  size_t steps_count_ = 0;
};

}  // namespace gta6d
