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

// The world's own time, in milliseconds, as the director has let it run: real seconds at the world's speed while
// it runs, a revealing step's worth while it stands and is let run a moment (a step of the game's timer), nothing
// while it stands.
class WorldClock {
 public:
  void Step(double real_seconds, float speed, bool stands, double revealed_seconds) {
    if (real_seconds < 0) real_seconds = 0;
    if (real_seconds > kLongestStep) real_seconds = kLongestStep;   // a stall is not a stretch of the world's time
    if (!stands) {
      ms_ += real_seconds * (speed > 0 ? speed : 0) * 1000.0;
    } else if (revealed_seconds > 0) {
      ms_ += revealed_seconds * 1000.0;
    }
  }
  double ms() const { return ms_; }

  static constexpr double kLongestStep = 0.25;

 private:
  double ms_ = 0;
};

}  // namespace gta6d
