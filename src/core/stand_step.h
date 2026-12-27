#pragma once

// How long the game's frames are to the world while it stands (paused, scrubbed, frozen, or between a video's pictures).
//
// The game's physics set right what is in one another by a speed of about the overlap over the frame's length. With frames
// of a millionth of a second, loose things that touched as the world came to stand (a cone on a barrel, what a car had just
// hit) were given up to 150 m/s, and flew off with the next step. With a ten-thousandth they keep to what a frame of the
// game's own gives them (1 to 2 m/s). For that a standing world goes on by 3 ms a second: after two minutes somebody
// walking had taken half a step. So it does that only until what touches has come apart, and creeps from there.

#include <cmath>

namespace gta6d {

inline constexpr float kStandStep = 1e-4f;   // seconds of the world's a frame, as it has come to stand
inline constexpr float kCreepStep = 1e-6f;   // and after a while of that

// Whether the world went on by `seconds` in a frame, or stood: in one frame, or a few that no tick of the director's ran in.
inline bool WorldWentOn(double seconds) {
  if (!(seconds >= 1e-5)) return false;   // a creeping frame, or none
  for (int frames = 1; frames <= 4; ++frames) {
    if (std::fabs(seconds - frames * static_cast<double>(kStandStep)) < 1e-7) return false;
  }
  return true;
}

class StandStep {
 public:
  static constexpr double kMost = 0.05;      // seconds of the world's: a frame or two of a film
  static constexpr double kMoment = 0.002;   // seconds: what runs no longer (the lens told anew) begins no new stand

  // Once a tick: `moved`, how far the world went since the last; `runs`, whether it is told to go on now; `creeps`, whether
  // it may only creep, whatever it stands from: between a still's views nothing may move, and what a video's world goes on
  // by between its steps is taken off the next, in which the film's things go their whole way. The next standing frame's length.
  float Next(double moved, bool runs, bool creeps = false) {
    if (runs || moved > kMoment) {
      stood_ = 0;
    } else if (moved > 0) {
      stood_ += moved;
      crept_ += moved;
    }
    return stood_ < kMost && !creeps ? kStandStep : kCreepStep;
  }
  // So many standing frames until what touched as the world came to stand has come apart, 0 when it has.
  static constexpr int kApartFrames = 60;
  int ApartIn() const {
    const double frames = kApartFrames - stood_ / static_cast<double>(kStandStep);
    return frames < 0.5 ? 0 : static_cast<int>(frames + 0.5);
  }
  // The world's seconds that went by in standing frames in all.
  double crept() const { return crept_; }

 private:
  double stood_ = 0, crept_ = 0;
};

}  // namespace gta6d
