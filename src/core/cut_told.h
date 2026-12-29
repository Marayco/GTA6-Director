#pragma once

// When the game is told that its camera has cut, and when that the light of its picture is to begin anew.
//
// The two calls that put the game's script camera somewhere (SET_CAM_COORD, SET_CAM_ROT) end with a switch for a cut. Told
// of one, the game begins the picture's exposure anew with the new picture; not told, the exposure goes over from the old
// place's in the world's time, and stays white or black for as long as the world stands. Until 2026-12-28 every jump of the
// view was given as a camera that goes on. Measured that day, a world that stands, from a dark hall to a yard in the sun: the
// brightness of the picture was 252 of 255 and 231 still after 8 s; told of the cut 88 from the first picture on, and it stays.
//
// From the game's code (1.0.2.1): a cut counts for the one update of its cameras that follows, which clears it for all of
// them (0x55BAEF0). Before that it takes the cut back where the camera has moved less than 1 cm, and that of the turn where
// it has turned less than half a degree, since the last picture (0xF603F0): told to a camera that rests it does nothing, and
// one too many does no harm. Another camera shown is a cut by itself. About eighty places of the game ask whether one was.
//
// For a camera that rests, or goes on through a world that stands, there is the game's own order to begin its exposure anew
// (plugin/exposure.h). It throws away nothing else, as a cut does with all that the game keeps of the pictures before. After a
// jump the edges of the last one are seen for a picture or two: at a cut the cut is better.

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/fly_camera.h"

namespace gta6d {

// Off: every view goes on from the one before, as it was. `fly cuts on|off` switches it for a measurement.
inline constexpr bool kTellsCuts = true;

// Seconds by the clock on the wall, whether the world stands or runs, until a light that was begun anew is right: from the
// dark into the sun it is with the next pictures, out of the sun into a dark hall it comes down slowly, told of a cut as by
// the game's own order (plugin/exposure.h). What is taken of a view waits for it by what is seen of it, and no longer than this
// (core/light_rest.h).
inline constexpr double kLightComes = 3.0;

// Of each tick's view whether it is told as a cut. A view that is put somewhere says so itself (the film's: core/view_cuts.h
// CutsTo); the views one picture is made of say nothing, or each would have its own light. A flight is no cut, but through a
// world that stands the light stays that of where it began, by hand as on the film's own path through a freeze of its shot:
// there it is begun anew every so often, and what is left of it is made up for as soon as the camera rests.
class CutsTold {
 public:
  static constexpr float kLeast = 0.01f;          // metres: the game takes back a cut told for less ...
  static constexpr float kLeastTurn = 0.0087266f; // ... and one for less of a turn than this (radians)
  static constexpr float kEach = 1.75f;           // metres flown from one light to the next: a door is no wider
  static constexpr float kEachTurn = 0.7853982f;  // ... or turned (45 degrees)
  static constexpr float kElsewhere = 0.001f;     // metres or radians a hand flew it from where the light was begun: it owes,
                                                  // however slowly the camera came there
  static constexpr float kBeside = 0.3f;          // metres a view of the film's may be from there. One on somebody goes along
  static constexpr float kBesideTurn = 0.2617994f;   // with them while the world creeps to a stand: none for that (15 degrees)
  static constexpr float kStirs = 0.0001f;        // metres or radians in a tick: less is rest
  static constexpr int kRests = 3;                // ticks of rest before the light is begun anew
  static constexpr float kRuns = 0.002f;          // seconds of the world's time in a tick: more than a world creeps that stands
  static constexpr float kFollows = 1.5f;         // seconds of that on end, the camera at rest: the light has followed by itself

  struct Given {
    FlyPose pose;           // the camera's own, without a hand's shake
    bool placed = false;    // the film, an export or a command put it there
    bool cut = false;       // ... and says that the view cuts to it
    bool stands = false;    // the world does
    float ran = 0;          // seconds of the world's time since the last tick: one that stands is let run a moment now and then
    bool changed = false;   // what it looks at did, as when its place has come in
    bool taken = false;     // a picture is being taken of it: none of its views has a light of its own. What is owed stays so
    bool opens = false;     // ... but this is the first view of one of a video's: it may have that of a way flown up to here
  };
  struct Told {
    bool cut = false;     // tell the game of a cut, in the call that puts the camera there
    bool anew = false;    // have it begin the light anew
  };

  // Each tick.
  Told Step(const Given& now) {
    const bool first = !std::exchange(known_, true), stood = std::exchange(stood_, now.stands);
    if (first) last_ = lit_at_ = now.pose;
    const float metres = Apart(now.pose, last_), turned = Turned(now.pose, last_);
    last_ = now.pose;
    const bool moves = metres >= kLeast || turned >= kLeastTurn;
    const bool rests = metres < kStirs && turned < kStirs;
    rested_ = rests ? rested_ + 1 : 0;
    Told told;
    told.cut = now.placed && now.cut && (first || moves);
    if (told.cut) {
      Begun(now.pose);
      return told;
    }
    if (!now.stands || !stood) {
      // Its light follows in the world's time. The tick a world comes to stand in has the last frame that ran still, and no
      // light is begun for a pause: it has what the film showed there. Only behind a flight by hand it may be late.
      late_ = moves && !now.placed ? kFollows : std::max(0.0f, late_ - now.ran);
      Lit(now.pose);
      owes_ = now.stands && (now.changed || late_ > 0);
      ran_ = 0;
      return told;
    }
    // A step of the film's may be less than the game takes for a cut.
    owes_ = owes_ || now.changed || (!rests && (now.placed ? now.cut : Beyond(now.pose, kElsewhere, kElsewhere)));
    if ((!now.taken || now.opens) && Beyond(now.pose, kEach, kEachTurn)) {
      told.anew = true;
      Begun(now.pose);
      return told;
    }
    if (now.taken) return told;
    if (now.ran >= kRuns) {
      ran_ = rests ? ran_ + now.ran : now.ran;
      return told;
    }
    // A moment's run is over: what it moved, somebody posed or a car on its wheels, has another light. A long one had time.
    if (const float ran = std::exchange(ran_, 0.0f); ran >= kFollows) Begun(now.pose);
    else if (ran > 0) owes_ = true;
    if (rested_ < kRests || !(owes_ || Beyond(now.pose, kBeside, kBesideTurn))) return told;
    told.anew = true;
    Begun(now.pose);
    return told;
  }

 private:
  void Lit(const FlyPose& pose) {
    lit_at_ = pose;
    owes_ = false;
  }
  void Begun(const FlyPose& pose) {
    Lit(pose);
    ran_ = late_ = 0;
  }
  // From where the light was begun.
  bool Beyond(const FlyPose& pose, float metres, float turn) const {
    return Apart(pose, lit_at_) >= metres || Turned(pose, lit_at_) >= turn;
  }
  static float Apart(const FlyPose& a, const FlyPose& b) {
    return std::hypot(a.position[0] - b.position[0], a.position[1] - b.position[1], a.position[2] - b.position[2]);
  }
  static float Turned(const FlyPose& a, const FlyPose& b) {
    const double up = a.pitch, up_before = b.pitch, across = std::cos(static_cast<double>(a.yaw) - b.yaw);
    const double along = std::sin(up) * std::sin(up_before) + std::cos(up) * std::cos(up_before) * across;
    const double rolled = std::fabs(std::remainder(static_cast<double>(a.roll) - b.roll, 6.283185307179586));
    return static_cast<float>(std::max(std::acos(std::clamp(along, -1.0, 1.0)), rolled));
  }

  FlyPose last_;
  FlyPose lit_at_;      // the view the light was begun for last, or followed to
  int rested_ = 0;      // ticks
  float ran_ = 0;       // of the world's time, in the run under way
  float late_ = 0;      // ... and what the light still needs of it to follow a flight by hand through a world that runs
  bool owes_ = false;   // the light is not that of what is seen
  bool stood_ = false;  // the world did in the last tick
  bool known_ = false;
};

}  // namespace gta6d
