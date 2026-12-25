#pragma once

// When the game's world runs while the director's camera is on, and the clock of the world's own time.
//
// A pause stood the world only at the very moment the game had played the film to
// (core/held_moment.h); paused after a seek, a scrub or a click on the ruler, and with the film stopped, the world
// ran on, and a scene under the playhead played on at the game's pace. So the world now runs only while the film
// plays (or is made into a video), as a paused frame is a still in any editor and in the game's photo mode. It
// runs while the film stands for what the person asked to see move: a scene played by hand from the animation
// browser, two actors in an act, a trip to a place (the world loads around the camera), and with `film idle run`.
//
// A scene's start is timed by the world's own time (core/scene_start.h gives the game seconds to take a scene
// before another way is tried): timed by the wall clock, a scene told while the world stood was never taken in
// time, was told again at a seat, then given up, which looked like several animations in one clip.

#include <algorithm>
#include <cmath>

namespace gta6d {

struct WorldWants {
  bool frozen = false;       // Freeze at Frame, or the World page's freeze
  bool held = false;         // paused or frozen at the moment the game played the film to (HeldMoment)
  bool scrubbing = false;    // the playhead is dragged along the ruler
  bool playing = false;      // the film plays
  bool exporting = false;    // a video is being made: its frames move the film
  bool previewing = false;   // a scene by hand, an act, a trip: the person wants to see the world move
  bool audition = false;     // explicit performance preview at a paused playhead
  bool idle_runs = false;    // `film idle run`: the world runs whenever the film is not frozen or held
};

// Whether the world's time stands now (the game's time scale 0, its smallest step lowered).
inline bool WorldStandsFor(const WorldWants& w) {
  if (w.audition && !w.exporting && !w.playing && !w.scrubbing) return false;
  if (w.frozen || w.held) return true;
  if (w.scrubbing && !w.playing) return true;
  if (w.playing || w.exporting) return false;
  return !w.previewing && !w.idle_runs;
}

// The world's own time, in milliseconds, since the director's camera came on: what the game's timer counted
// (core/game_timer.h), whatever let it run: the film, a preview, a moment's run of a world that stands.
class WorldClock {
 public:
  void Ran(double world_seconds) {
    if (world_seconds > 0) ms_ += world_seconds * 1000.0;
  }
  double ms() const { return ms_; }

 private:
  double ms_ = 0;
};

// The view after the camera is put elsewhere while the world stands. The game's exposure follows the picture in the
// world's time only (measured 2026-12-21: 90 m further on, a lit actor was burnt out for as long as the world stood,
// and right after 1.5 to 2 s of it): so where the camera comes to rest, the world runs a moment.
class ViewSettle {
 public:
  static constexpr float kSeconds = 2.0f;       // of the world's time
  static constexpr float kElsewhere = 8.0f;     // metres from where it last settled
  static constexpr float kCut = 5.0f;           // metres in one tick: not a flight
  static constexpr double kRest = 0.3;          // real seconds the camera stays where it is

  // Each tick. `runs`: the world's time does, by `world_seconds`; `may`: it can be let run (no frozen or held moment).
  // The seconds to let the world run now, or 0.
  float Step(double real_seconds, double world_seconds, const float at[3], bool runs, bool may) {
    if (!known_) {
      Put(home_, at);
      Put(last_, at);
      Put(landed_at_, at);
      known_ = true;
    }
    const float step = Apart(at, last_);
    Put(last_, at);
    landed_ = step > kCut;
    if (landed_) Put(landed_at_, at);
    rest_ = step > 0.02f ? 0 : rest_ + real_seconds;
    if (runs) {
      if (owed_) left_ = kSeconds;   // what it waited for begins now
      owed_ = false;
      left_ = step > kCut ? kSeconds : std::max(0.0f, left_ - static_cast<float>(world_seconds));
      Put(home_, at);
      Put(landed_at_, at);   // from wherever it was taken meanwhile, a flight back to its last landing is one too
      return 0;
    }
    const float wanted = Apart(at, home_) > kElsewhere ? kSeconds : left_;
    owed_ = wanted > 0.05f;
    if (!owed_ || !may || rest_ < kRest) return 0;
    landed_ = Apart(at, landed_at_) > kElsewhere;   // a cut there was told already, and what is left of a run is no arrival
    if (landed_) Put(landed_at_, at);
    Put(home_, at);
    left_ = 0;
    owed_ = false;
    return wanted;
  }
  // The last Step found the camera somewhere else: a cut, or a flight that came to rest.
  bool landed() const { return landed_; }
  // The world still has to run for this view.
  bool owed() const { return owed_; }

 private:
  static void Put(float to[3], const float from[3]) {
    for (int i = 0; i < 3; ++i) to[i] = from[i];
  }
  static float Apart(const float a[3], const float b[3]) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
  }
  float home_[3] = {}, last_[3] = {};
  float landed_at_[3] = {};   // where it was last told to have landed
  float left_ = 0;
  double rest_ = 0;
  bool known_ = false, owed_ = false, landed_ = false;
};

}  // namespace gta6d
