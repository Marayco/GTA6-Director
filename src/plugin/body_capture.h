#pragma once

// How the bodies of a recording move: the poses the game gives the person's character and the nearest people on foot,
// taken where it hands them from its animation to their skeletons (plugin/poser.h's routine), and made into tracks
// (core/body_track.h). The game's threads only copy numbers into memory that is ready for them: they never wait and never
// allocate. The script thread says who is followed and where they are in each tick, and a thread of its own makes the
// tracks. When the game's routine is not where it is known, nothing is taken and a recording is what it was without it.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/body_channels.h"
#include "core/body_file.h"
#include "plugin/natives.h"

namespace gta6d::body_capture {

inline constexpr size_t kMostOthers = 12;   // beside the person's character, at the same time

// Someone at one tick of the game's scripts.
struct Seen {
  natives::Entity ped;
  bool own = false;            // the person's character
  bool with = false;           // goes with them (core/recorded_scene.h OtherTrack::with): never without a place
  bool close = false;          // sampled as often as that one: the other lead
  float place[3] = {};         // its middle
  float heading = 0;           // radians
  bool seated = false;         // in a vehicle: it has no place of its own
  bool limp = false;           // the game's physics have it, not its animation
  bool dead = false;           // or dying
  bool matters = false;        // was fought, falls or died, or is in the picture while that is far off: their track is kept as the cast's
  float distance = 0;          // metres from the person's character
  float feet_below = 0;        // how far its middle is above its feet
  uint64_t model = 0;
};

struct Captured {
  std::shared_ptr<BodyFile> file;         // null: nobody's movement. Changed no more once a film keeps it (film_movement::Keep)
  double zero = 0;                        // the second (game_clock::FrameSeconds) the tracks count from
  struct Of {
    natives::Entity ped;
    int track = 0;
  };
  std::vector<Of> of;
  int own = -1;                           // the track of the person's character, the first they played; -1: none
  double until = -1;                      // from here on, on the tracks' clock, there was no more room; below 0: never
  std::string why;                        // why there is none
  int TrackOf(const natives::Entity& ped) const;   // -1 for none
};

void Begin();
// On the script thread, in every tick of a recording. `now`: game_clock::FrameSeconds.
void Tick(double now, const std::vector<Seen>& people);
Captured End();

// From the game's threads, as the game is about to pose a skeleton.
void AtThePose(uintptr_t skeleton, const float* frame, const BoneChannels* channels);

struct State {
  bool on = false;             // a recording runs and movement is taken
  bool allowed = true;         // `movement capture off` was not said
  std::string why;             // why nothing is taken
  size_t people = 0;           // followed now
  size_t tracks = 0;           // with anything taken in this recording, or in the last one
  uint64_t samples = 0;
  uint64_t from_skeleton = 0;  // of those: read from the skeleton itself, for want of a pose or while the body was limp
  uint64_t not_new = 0;        // poses of a moment that no tick was at
  uint64_t dropped = 0;        // too many waited
  uint64_t changed = 0;        // poses of a skeleton that had just changed
  uint64_t same_frame = 0, frame_before = 0;   // poses that belong to the tick's own frame, and to the one before it
  uint64_t bytes = 0, limit = 0;
  double seconds_left = -1;    // until the limit, as it goes now; below 0: not known, or far
  bool full = false;           // the limit was reached: the rest is walked again
  float slide[3] = {-1, -1, -1};   // core/body_play.h FootSlide of the person's character
};
State Get();
std::string Note();            // what the person has to know of it while they record: that nothing is taken, that its room runs out; else empty
void Allow(bool on);           // for checks in the game
void Shutdown();               // ends its thread

}  // namespace gta6d::body_capture
