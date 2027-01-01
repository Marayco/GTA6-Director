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
#include "core/body_follow.h"
#include "plugin/natives.h"

namespace gta6d::body_capture {

// Beside the person's character, at the same time. What more of them cost is not measured yet: each takes some 60 KB a second.
inline constexpr size_t kMostOthers = 18;
inline constexpr size_t kMaxOthers = 40;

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
  bool down = false;           // fell and has not got up yet: the game may leave them lying without a pose
  bool animal = false;         // follows after all people (core/body_follow.h kFollowLast)
  bool rides = false;          // is or was in a vehicle: of the street's their track is the last to be given up
  bool matters = false;        // was fought, falls or died, or is in the picture while that is far off: their track is kept as the cast's
  float distance = 0;          // metres from the person's character
  float feet_below = 0;        // how far its middle is above its feet
  uint64_t model = 0;
  bool leans = false;          // `turn` was read: of one who is limp, dead or down, whose ped may lean
  float turn[3] = {};          // the ped's rise, lean and heading as the game has them, radians (core/body_lean.h)
};

struct Captured {
  // Null: nobody's movement. All who were followed, which may be more than a film keeps: it is left with those the film has
  // (core/film_tracks.h) before it is kept (film_movement::Keep), and changed no more then.
  std::shared_ptr<BodyFile> file;
  std::vector<uint8_t> cast;              // of each track, 1: the person's character, one who goes with them, or one who matters
  double zero = 0;                        // the second (game_clock::FrameSeconds) the tracks count from
  struct Of {
    natives::Entity ped;
    int track = 0;
  };
  std::vector<Of> of;
  std::vector<natives::Entity> given_up;  // whose track went for somebody else's while the recording ran
  int own = -1;                           // the track of the person's character, the first they played; -1: none
  // From here on, on the tracks' clock, there was no more room, for anybody and before that for one of those around; below 0: never.
  double until = -1, others_until = -1;
  std::string why;                        // why there is none
  int TrackOf(const natives::Entity& ped) const;   // -1 for none
  bool GaveUp(const natives::Entity& ped) const;   // had one, and has none any more
};

void Begin(int max_others = static_cast<int>(kMostOthers));
// Prunes finalized body blocks strictly older than `cutoff_abs_s` (game_clock::FrameSeconds) from the active recording,
// keeping live tracking uninterrupted. Writes remaining track bytes into `out_bytes` if non-null.
void PruneBefore(double cutoff_abs_s, size_t* out_bytes = nullptr);
// Non-destructive snapshot of all active body tracks from `from_abs_s` onward without stopping capture.
Captured Snapshot(double from_abs_s);
// On the script thread, in every tick of a recording. `now`: game_clock::FrameSeconds.
void Tick(double now, const std::vector<Seen>& people);
// On the script thread during an active recording: samples a rigged CObject's skeleton (e.g. a duffel bag
// or animated mission prop with >= 2 bones) at 20 Hz into a dedicated prop BodyTrack in the same .g6move file.
void FollowProp(const natives::Entity& obj, uint64_t model, const float place[3]);
// On the script thread, before Tick: every thing of the scene that is on somebody now. Who has one more or one less than before is
// looked at first (core/hand_looks.h): the thing is gone from where it lay by then.
struct ThingOn {
  natives::Entity ped;
  uint32_t number = 0;   // the object's (plugin/pools.h)
};
void ThingsOnPeople(const std::vector<ThingOn>& things);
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
  double seconds_left = -1;    // until the limit, as it goes now; below 0: not known
  int says_left = 0;           // ... as the person is told it (core/body_follow.h LeftSaid); 0: nothing
  bool full = false;           // the limit was reached: the rest is walked again
  bool compact = false;        // Option B (Compact) capture mode active for this recording
  float slide[3] = {-1, -1, -1};   // core/body_play.h FootSlide of the person's character
};
State Get();
std::string Note();            // what the person has to know of it while they record: that nothing is taken, that its room runs out; else empty
void Allow(bool on);           // for checks in the game
void Shutdown();               // ends its thread

}  // namespace gta6d::body_capture
