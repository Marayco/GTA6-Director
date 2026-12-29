#pragma once

// A wreck goes as it was recorded. The rows of a recording do not end with the blast of a vehicle: they have its whole flight and
// the place it came to rest in. Left to the game's physics each play ended somewhere else, up to two metres off and once on
// another side, and in a video the wreck went on over the forecourt to the last picture (2026-12-28). So the rows lead it on,
// from where the game's own blast has thrown it by the time it is a wreck. One the person blew up has no such rows: it is
// the game's, as is one whose drive is over or that went under water.

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/drive_plan.h"
#include "core/vehicle_cue.h"
#include "core/vehicle_kinds.h"

namespace gta6d {

// Whether wrecks are led at all: the one switch for it.
inline constexpr bool kWrecksAreLed = true;
// Seconds of the scene in which a wreck comes from where its blast has it onto its rows.
inline constexpr double kWreckComesOver = 0.15;
// Fewer seconds of rows than this after the blast say nothing of the wreck: it left the scene as it went up.
inline constexpr double kWreckRowsAtLeast = 0.2;
// So far under water, metres over its origin, it is the game's: it sinks.
inline constexpr float kWreckDeep = 1.0f;

// The frames of a track whose rows are its wreck's.
struct WreckRows {
  double from = -1, last = -1;
  bool before = false;   // BlewUpBefore
  bool any() const { return from >= 0; }
};

// Whether it blew up before the film begins, which was cut after its blast: it is a wreck from the first frame on, and nobody
// sees or hears it go up. `cues`: its explosions as they are played; the one that was cut off is at frame 0.
inline bool BlewUpBefore(const DriveTrack* track, const std::vector<VehicleCue>& cues) {
  return track && track->blown == 0 && FirstExplodeFrame(cues) == 0;
}

// Whether its explosion at the frame `cue` is the one its recording saw at the frame `blown`, however that was rounded.
inline bool IsItsOwnBlast(int cue, double blown) { return cue >= 0 && blown >= 0 && std::fabs(cue - blown) < 1.01; }

// `cues`: its explosions as they are played. The first of them is to be the recording's own: with one the person put anywhere else
// the rows are those of a vehicle that was whole.
inline WreckRows RowsOfWreck(const DriveTrack& track, const std::vector<VehicleCue>& cues) {
  const int blast = FirstExplodeFrame(cues);
  if (!kWrecksAreLed || !IsItsOwnBlast(blast, track.blown)) return {};
  const bool before = BlewUpBefore(&track, cues);   // it lies there, however short that drive is
  if (track.blown_last - blast < (before ? 0.0 : kWreckRowsAtLeast * std::max(1, track.fps))) return {};
  return {static_cast<double>(blast), static_cast<double>(track.blown_last), before};
}

// How the explosion of a vehicle of the film is told to the game (plugin/director.cpp KeepWrecks), once a tick.
struct BlastNow {
  bool before = false;       // BlewUpBefore
  bool plays = false;        // the film plays through its frames, or a video's pictures move it on
  double time = 0;           // the film's moment, and the one to show: a video that gets ready holds back what its first frame has
  double shown = 0;
  bool here = false;         // the vehicle is made, in the scene and not hidden
  bool wrecked = false;      // it is a wreck already ...
  bool of_before = false;    // ... from before this video, or its pass for the sound, began to get ready
};
struct BlastTold {
  double moment = 0;    // its explosions are asked for this one
  bool seen = false;    // it goes up seen and heard, or is a wreck without that
  bool waits = false;   // a video, and a scene that opens, wait for it to be one
  bool anew = false;    // the wreck goes and another is made: it burns in each pass of a video for as long as in any other
};
inline BlastTold TellBlast(const BlastNow& now) {
  BlastTold told;
  told.moment = now.before ? now.time : now.shown;
  told.seen = now.plays && !now.before;
  told.anew = now.before && now.here && now.wrecked && now.of_before;
  told.waits = now.before && now.here && (!now.wrecked || told.anew);
  return told;
}

// Where a wreck is: its origin, and its rise, lean and heading.
struct WreckPose {
  float place[3] = {0, 0, 0};
  float turn[3] = {0, 0, 0};
};

enum class WreckDoes {
  Falls,   // the game's physics have it
  Led,     // it is where pose() says
  Stays,   // ... and is held there: the film is before its blast again, and another is made in its place in a moment
  LetGo,   // it was led until now: the physics have it from here on
};

class WreckLead {
 public:
  struct Now {
    double frame = 0;
    bool burnt = false;   // the game says that it is a wreck
    bool goes = false;    // the film goes on by itself, and was not put here
    bool deep = false;    // its row is under water
    bool rests = false;   // it has come to rest in its rows
    bool flies = false;   // it is of the kind that is blown up in the air
    WreckPose row, is;    // where its row has it (before the blast: that of the blast), and where it is (needed while asks())
  };

  // Once a tick for a wreck.
  WreckDoes Tick(const WreckRows& rows, const Now& now, int fps) {
    burnt_ = burnt_ || now.burnt;
    if (!rows.any() || !burnt_) return Off();   // the blast is not led away from
    if (now.frame < rows.from) {
      if (!led_) return WreckDoes::Falls;
      if (!rests_) pose_ = now.row;   // the film went back in its flight: it is not in the air, but where it went up
      rests_ = rests_ || !now.flies;
      return WreckDoes::Stays;
    }
    if (now.frame < sank_at_) sank_at_ = kNever;
    if (now.deep) sank_at_ = std::min(sank_at_, now.frame);
    if (now.frame >= sank_at_) return Off();
    // Its drive is over. Put there by the playhead it is at its last row first, and so is one that blew up before the film and
    // is made only now: what made a wreck of it threw it.
    const bool over = now.frame > rows.last;
    if (over && ((now.goes && !(rows.before && !was_led_)) || over_)) {
      over_ = true;
      return Off();
    }
    over_ = over;
    rests_ = now.rests;
    if (!now.goes || rows.before) {   // nobody saw where a blast had it
      apart_ = false;
    } else if (!led_) {
      apart_ = true;
      since_ = now.frame;
      for (int i = 0; i < 3; ++i) off_[i] = now.is.place[i] - now.row.place[i];
      TurnBetween(now.row.turn, now.is.turn, turned_);
    }
    led_ = was_led_ = true;
    pose_ = now.row;
    const double share = apart_ ? Apart((now.frame - since_) / std::max(1, fps)) : 0.0;
    if (share <= 0) {
      apart_ = false;
      return WreckDoes::Led;
    }
    float turn[3];
    for (int i = 0; i < 3; ++i) {
      pose_.place[i] += static_cast<float>(share * off_[i]);
      turn[i] = static_cast<float>(share * turned_[i]);
    }
    TurnedBy(now.row.turn, turn, pose_.turn);
    return WreckDoes::Led;
  }

  const WreckPose& pose() const { return pose_; }
  bool burnt() const { return burnt_; }
  bool led() const { return led_; }
  // Led, it lies: it has come to rest, or stands where it went up. If not it hangs in the air.
  bool rests() const { return rests_; }
  // Whether Tick is to be told where the wreck is.
  bool asks() const { return !led_; }

  // How much of what it was off its rows is left after so many seconds: 1, and evenly down to 0.
  static double Apart(double seconds) {
    const double way = std::clamp(seconds / kWreckComesOver, 0.0, 1.0);
    return 1.0 - way * way * (3.0 - 2.0 * way);
  }

 private:
  static constexpr double kNever = 1e18;

  WreckDoes Off() {
    const bool led = led_;
    led_ = apart_ = false;
    return led ? WreckDoes::LetGo : WreckDoes::Falls;
  }

  bool burnt_ = false, led_ = false, was_led_ = false, over_ = false;
  bool apart_ = false;       // still on its way onto its rows ...
  double since_ = 0;         // ... from this frame on, so far off them
  float off_[3] = {0, 0, 0}, turned_[3] = {0, 0, 0};
  double sank_at_ = kNever;
  bool rests_ = false;
  WreckPose pose_;
};

}  // namespace gta6d
