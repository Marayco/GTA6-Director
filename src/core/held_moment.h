#pragma once

// A paused film shows the moment the game played it to. The game's walk of a recording runs
// a few metres behind the recording's plan (7 m at the start of a run, measured that day), and a film that stopped
// playing had its people stood on the plan at once: they jumped there, standing. Held, nobody is put anywhere and
// the world's time stands (the game's time scale 0), so a running actor stays mid-stride where the game had it.
//
// Held while the film stands paused (Document::TogglePlay) or frozen (Freeze at Frame) at the very moment the game
// last played it to, or where it ran into a freeze of its shot (Shot::freezes) and its scene stands while the cameras go
// on. Moved anywhere else by hand (a seek, Freeze let go after the playhead ran on, another film),
// the film's people are where its plan has them again, and the world runs, until the film plays once more. A film
// stopped (Stop, or played to its end) is not held: the world goes on.

#include <cmath>
#include <cstdint>

namespace gta6d {

class HeldMoment {
 public:
  // Before the film's people are kept, each tick. `game_plays`: the game plays the film now (its world at its own
  // pace, the film playing or made into a video); `scene_time`: the film's moment (Document::scene_time, frames);
  // `paused_or_frozen`: it stands paused or frozen; `film`: the document's serial (another film, another moment).
  // `runs_into`: above 0 when it is in a freeze of its shot while it runs, the most frames it ran on since the moment
  // played (the freeze begins between the two). True while its people are held as the game has them.
  bool Holds(bool game_plays, double scene_time, bool paused_or_frozen, uint64_t film, double runs_into = 0) {
    if (game_plays) {
      holding_ = false;
      return false;
    }
    if (played_ && !holding_ && film == film_ && scene_time >= at_ && scene_time - at_ <= runs_into) at_ = scene_time;
    holding_ = played_ && film == film_ && paused_or_frozen && std::fabs(scene_time - at_) < kSame;
    if (!holding_) played_ = false;   // moved elsewhere: not held again until it plays
    return holding_;
  }
  // After the film moved on in a tick the game played it: the moment it played it to.
  void Played(double scene_time, uint64_t film) {
    played_ = true;
    holding_ = false;
    at_ = scene_time;
    film_ = film;
  }
  // The game had one more step to make when the film was paused, and the film went on by it (Document::RunOn).
  void RanOn(double scene_time) {
    if (played_) at_ = scene_time;
  }
  // Something else had the game's people since (a recording): the moment is gone.
  void Forget() {
    played_ = false;
    holding_ = false;
  }
  bool holding() const { return holding_; }

  static constexpr double kSame = 1e-3;   // frames: the same moment

 private:
  bool played_ = false;
  bool holding_ = false;
  double at_ = 0;
  uint64_t film_ = 0;
};

}  // namespace gta6d
