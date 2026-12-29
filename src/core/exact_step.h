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

#include "core/stand_step.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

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
    made_ = true;
    return true;
  }
  bool told() const { return told_ >= 0; }
  // Whether a step was made since this was last asked: once a tick, and the step's own frame may have had none.
  bool Made() { return std::exchange(made_, false); }

 private:
  int64_t told_ = -1;
  bool made_ = false;
};

// One picture's step, from the video's thread asking for it to the world standing after it with everything in its place.
//
// Between two steps the world stands in frames of a ten-thousandth of a second (kStandStep): in those of a millionth what
// touched was given up to 150 m/s, and the next step threw it out of the picture. What they add up to is a share of the
// film's own time, so the next step is as much shorter, counted by the clock and not guessed from a frame's length.
class StepOrder {
 public:
  enum class Now {
    Nothing,   // no step is asked for, or all is done
    Tell,      // tell the world step() for the next frame, and the vehicles their speeds through it
    Make,      // the world has made it: the film moves on to the asked moment
    Stand,     // the world stands at that moment: what is a little off its plan is put on it, and the picture can come
  };

  // `on`: how far the world goes from the first picture to the next one it goes on to.
  void Begin(double on = 0) {
    *this = StepOrder{};
    most_ = kMostStands * on;
  }
  // A step of `seconds` of the world's (none in a freeze, or between two samples of one moment). `on`: to a picture's first
  // moment, how far the world goes from there to the next picture it goes on to, 0 when it stands to the end. Below 0 it is no
  // such moment: a part of the way, another sample, or a picture further on in a freeze. `open`: with it, how much of that way the
  // shutter takes, the rest is from the picture's last sample to the next one's first. 0 when its samples are of one moment, below 0
  // when it has one alone.
  void Ask(double seconds, double on = -1, double open = -1) {
    asked_ = seconds > 0 ? seconds : 0;
    on_ = on;
    open_ = open;
    state_ = State::Asked;
  }
  // Each tick of the director's that has the film. `world`: what the world has moved in all (GameClock::total).
  // `waits`: the world runs a moment for something else (a thing just made fades in): the step waits for it to end.
  // `aside`: it was told to run for that in the tick before, so what it moved since is not the film's.
  Now Tick(double world, bool waits, bool aside = false) {
    const double moved = known_ ? world - last_ : 0;
    known_ = true;
    last_ = world;
    if (state_ == State::Told) {
      moved_ += moved;
      // A frame of the game that counted no time (its own pause): told once more.
      if (moved_ < 0.5 * told_) return Now::Tell;
      ahead_ = missed_ = moved_ - told_;
      stood_ = 0;   // the step was as much shorter
      Come();
      return Now::Make;
    }
    if (aside) {
      aside_ += moved;
    } else {
      // The film begins where the world stands as its first step is told: what it stood before that is no way of the film's.
      if (begun_) ahead_ += moved;
      stood_ += moved;
      creeps_ = Stands() < kStandStep;
    }
    if (waits) return Now::Nothing;
    if (state_ == State::Made) {
      state_ = State::Done;
      return Now::Stand;
    }
    if (state_ != State::Asked) return Now::Nothing;
    begun_ = true;
    const double due = asked_ - ahead_;
    if (due < kLeast) {   // it stands, or a frame no script ran in has it there already
      ahead_ = missed_ = -due;
      stood_ = std::clamp(ahead_, 0.0, stood_);   // what is left of it
      told_ = 0;
      Come();
      return Now::Make;
    }
    told_ = due;
    moved_ = 0;
    state_ = State::Told;
    return Now::Tell;
  }
  double step() const { return told_; }
  // The world's seconds a vehicle's speed through the step is worked out from. It was held where the film is while the world stood, so
  // it has all of the asked way still to go, and only step() to go it in: over that alone it was told three to four times its speed
  // with eight samples at 60 pictures a second, and what it met or blew up in the step went on with that. It is told no more than a
  // twentieth too much, and put forward by the millimetres it then lacks (core/drive_hold.h DriveShownOff).
  double through() const { return std::max(told_, asked_ / kMostFaster); }
  bool done() const { return state_ == State::Done; }
  double ahead() const { return ahead_; }   // how much more the world has moved than was asked: made up for in the next step
  double missed() const { return missed_; }   // the same as the last step was made: how far the world is off the film
  double most_missed() const { return most_missed_; }   // the most of those, at any sample
  // The part of ahead() that is of the frames it stood in. The next step is as much shorter: what goes on by the world's time (a clip,
  // core/game_performances.h TellAgain) is right again with it by itself.
  double stood() const { return stood_; }
  double aside() const { return aside_; }   // what it ran for something else in all: a step that waits for that is no stall
  int crept() const { return crept_; }      // before how many pictures the world stood for longer than Stands() lets it at length

  // How long the world's next standing frame may be: long while the steps to come have room for it (Room). Past that (a slow PC, a
  // place that loads, slow motion) they creep, and until the next picture: their length never goes to and fro.
  float Stands() const { return !creeps_ && stood_ + kStandStep <= most_ ? kStandStep : kCreepStep; }

  // How far the world may go on in long frames before a step has taken that off again: a third of the way to the next picture, or
  // little was left of that step. A picture of several samples has no more than kMostApart and a quarter of what its shutter is open
  // for: what the game itself moves (traffic, smoke) is off by as much in the later ones, and is smeared by it. Nor more than the step
  // after its last sample has room for, or the next picture came late. Two samples of one moment take about 19 frames; eight take 60
  // and a lens 400, so those creep for most of a picture, and what lies loose may still be thrown in it until the game's physics rest.
  static double Room(double on, double open) {
    const double most = kMostStands * on;
    return open < 0 ? most : std::min({most, kMostApart + open / 4, 0.9 * (on - open)});
  }

  static constexpr double kMostStands = 1.0 / 3;
  static constexpr double kMostApart = 0.0025;   // seconds: 4 cm of a car in the city's traffic
  static constexpr double kMostFaster = 1.05;
  static constexpr double kLeast = 1e-5;   // a step shorter than this is none

 private:
  // At the asked moment. The frames of a picture count from its first one.
  void Come() {
    state_ = State::Made;
    most_missed_ = std::max(most_missed_, std::fabs(missed_));
    if (on_ < 0) return;
    if (most_ > 0 && creeps_) ++crept_;
    most_ = Room(on_, open_);
    creeps_ = false;
    on_ = -1;
  }

  enum class State { Idle, Asked, Told, Made, Done };
  State state_ = State::Idle;
  double asked_ = 0, told_ = 0, moved_ = 0, ahead_ = 0, missed_ = 0, most_missed_ = 0, last_ = 0;
  double on_ = -1, open_ = -1, most_ = 0, stood_ = 0, aside_ = 0;
  int crept_ = 0;
  bool known_ = false, begun_ = false, creeps_ = false;
};

// The world's longest step in one of the game's frames: a longer way from one picture to the next is made in this many.
inline int StepsFor(double seconds, double longest) {
  if (!(seconds > longest) || !(longest > 0)) return 1;
  const double parts = seconds / longest;
  const int whole = static_cast<int>(parts);
  return parts > whole + 1e-6 ? whole + 1 : whole;
}

}  // namespace gta6d
