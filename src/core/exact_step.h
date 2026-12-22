#pragma once

// A video's pictures at exact moments of the game's world (plugin/director.cpp WriteVideo).
//
// The world used to creep from one picture of a video to the next at a speed worked out from how long pictures had
// taken (its share of the time), and was read somewhere on the way: how far it had come then hung on how fast the PC was
// that moment, and the same film made twice was not the same twice. Now it makes one step of exactly the film's
// length and stands until the picture is read.
//
// The game has no call for that, but its timers' update has a floor (core/game_timer.h GameStepOf): at a world speed of
// 0 a frame's step is the floor, whatever the frame took. So the floor is told the step in one frame, the next makes it,
// and the first script that runs in that one puts the floor back.

#include <cstdint>

namespace gta6d {

// The floor put back in the frame that made the step. Asked by whichever script comes first in a frame, not by the
// director's own tick alone: that one misses frames (its script does not run in every one, the editor has its lock),
// and the world would make the step again in each.
class FloorTold {
 public:
  void Tell(int64_t frame) { told_ = frame; }
  // `frame`: the game's count of them. True once, when the step has been counted and the floor is to be put back.
  bool TakeBack(int64_t frame) {
    if (told_ < 0 || frame == told_) return false;
    told_ = -1;
    return true;
  }
  bool told() const { return told_ >= 0; }

 private:
  int64_t told_ = -1;
};

// One picture's step, from the video's thread asking for it to the world standing after it with everything in its place.
class StepOrder {
 public:
  enum class Now {
    Nothing,   // no step is asked for, or all is done
    Tell,      // tell the world step() for the next frame, and the vehicles their speeds through it
    Make,      // the film moves on to the asked moment: its step is made after these scripts, or has just been
    Stand,     // the world stands at that moment: what is a little off its plan is put on it, and the picture can come
  };

  void Begin() { *this = StepOrder{}; }
  // A step of `seconds` of the world's (none in a freeze, or between two samples of one moment).
  void Ask(double seconds) {
    asked_ = seconds > 0 ? seconds : 0;
    state_ = State::Asked;
  }
  // Each tick of the director's that has the film. `world`: what the world has moved in all (GameClock::total).
  // `waits`: the world runs a moment for something else (a thing just made fades in): the step waits for it to end.
  Now Tick(double world, bool waits) {
    const double moved = known_ ? world - last_ : 0;
    known_ = true;
    last_ = world;
    if (state_ == State::Told) {
      moved_ += moved;
      // A frame of the game that counted no time (its own pause): told once more.
      if (moved_ < 0.5 * told_) return Now::Tell;
      ahead_ = moved_ - told_;
      state_ = State::Made;
      return Now::Make;
    }
    // Standing, the world still creeps by a millionth of a second a frame: a long video would owe that to its clips. What
    // it ran for something else is not the film's.
    if (moved > 0 && moved < kCreep) ahead_ += moved;
    if (waits) return Now::Nothing;
    if (state_ == State::Made) {
      state_ = State::Done;
      return Now::Stand;
    }
    if (state_ != State::Asked) return Now::Nothing;
    const double due = asked_ - ahead_;
    if (due < kLeast) {   // it stands, or a frame no script ran in has it there already
      ahead_ = -due;
      state_ = State::Made;
      told_ = 0;
      return Now::Make;
    }
    told_ = due;
    moved_ = 0;
    state_ = State::Told;
    return Now::Tell;
  }
  double step() const { return told_; }
  bool done() const { return state_ == State::Done; }
  double ahead() const { return ahead_; }   // how much more the world has moved than was asked: made up for in the next step

  static constexpr double kCreep = 1e-4;   // seconds: a standing world's step is far under it, any other far over
  static constexpr double kLeast = 1e-5;   // a step shorter than this is none

 private:
  enum class State { Idle, Asked, Told, Made, Done };
  State state_ = State::Idle;
  double asked_ = 0, told_ = 0, moved_ = 0, ahead_ = 0, last_ = 0;
  bool known_ = false;
};

// The world's longest step in one of the game's frames: a longer way from one picture to the next is made in this many.
inline int StepsFor(double seconds, double longest) {
  if (!(seconds > longest) || !(longest > 0)) return 1;
  const double parts = seconds / longest;
  const int whole = static_cast<int>(parts);
  return parts > whole + 1e-6 ? whole + 1 : whole;
}

}  // namespace gta6d
