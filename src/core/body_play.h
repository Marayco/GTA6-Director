#pragma once

// When and how much an actor's body moves as it was recorded (core/body_track.h), and where the body is then. All of it
// follows from the film's time, so the playhead can go anywhere and an export asks for the same twice.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/body_track.h"
#include "core/film.h"
#include "core/walk_plan.h"

namespace gta6d {

struct ActorPlan;   // core/performance_carry.h

// How long a body takes from the game's pose into the recorded one and back, at the ends of a take, in seconds.
inline constexpr double kBodyBlend = 0.25;
// A take whose body was first seen this much after it began, or last seen this much before it ended, holds the first or
// the last pose for that long.
inline constexpr double kBodyHolds = 0.3;
// Whether it was seen moving from the one second of its track to the other, but for kBodyHolds at each end.
bool SeenAllAlong(const BodyTrack& track, double from, double until);

// The track a take plays; null: its file is not there, or not read yet.
using BodyTrackFor = std::function<const BodyTrack*(const BodyUse&)>;

// A stretch of the film, in its frames, in which an actor's body moves as recorded.
struct BodySpan {
  double from = 0;
  double until = 0;
  int walk = -1;       // the walk whose take it is; -1: in a vehicle's seat
  BodyUse use;
  double at = 0;       // the track's second at `from`
  // Of the last take of one who dies: the recorded movement goes on past the take, through the fall, up to the track's
  // second `last`, whose pose is held from then on (HasTheFall).
  bool falls = false;
  double last = 0;
  // The track's seconds it keeps to. Where the game put them elsewhere (BodyTrack::leaps) one take ends and another begins,
  // a tick beside it perhaps: what is beyond belongs to the other.
  double reads_from = 0;
  double reads_until = 1e9;
  // Of somebody who stood there while nobody saw them (BodyUse::held_from): the pose at `at` all through, which `last` is too.
  bool holds = false;
  // ... and of somebody who lives and lay on the ground as their last take ended: they lie on (BodySpansOf).
  bool lies = false;
};
bool HasRealMovement(const Item& actor);   // whether any of its takes is switched to it
// Whether a track has the whole of the fall of somebody who died at its second `death`: it goes on past it, and they lie
// still at its end; or as much of it as there was before the recording stopped (BodyTrack::to_the_end), if they had come down by
// then. (One who was hurt and lay still at its end, however long before, is held so too: BodySpansOf.)
bool HasTheFall(const BodyTrack& track, double death);
// Of the actor's takes that are switched to their real movement: where the game moved the body at the time of the
// recording, no stretch shorter than kBodyShortest. In the order of time. Up to the next take where that goes right on with
// the same body (core/walk_plan.h GoesRightOn). One who lives and lies where such a take and their recording end, as somebody the
// person played and who was killed, lies there on, as they lay, until they walk or ride again or a performance takes them
// somewhere else (`plan`), unless the film has them do something underneath (Item::under). A passer-by is gone by then.
std::vector<BodySpan> BodySpansOf(const Item& actor, const std::vector<WalkBlock>& blocks, int fps, const BodyTrackFor& track_for,
                                  const ActorPlan* plan = nullptr);

struct BodyMoment {
  int span = -1;       // of BodySpansOf; -1: the body is all the game's
  double seconds = 0;  // of its track
  bool inside = false; // within the span: the body is where the recording has it (BodyPlace)
  // How much of it is the recording's, 0 to 1. A performance of the whole body has it all, one of the upper body the back
  // and the arms, a face of the film's the face; one who is shot dead falls as recorded (BodySpan::falls), or else as the
  // game has them.
  float body = 0;
  float upper = 0;
  float face = 0;
  bool fallen = false; // they are dead then, and the recording has their fall
  bool any() const { return span >= 0 && (body > 0 || upper > 0 || face > 0); }
};
// The second of a kept fall (plugin/kept_falls.h) to show at `time`, of one that lies still from `last` on. One who is dead
// in the film's first frame lay there before it began, and is never seen to fall.
double KeptFallSecond(int dies_at, double time, int fps, double last);
BodyMoment RealBodyAt(const Item& actor, const std::vector<BodySpan>& spans, double time, int fps);

// So many bodies can move as recorded at once. Those who have fallen lie there to the end of the film, and take no room of
// those who are still to come.
inline constexpr int kMostUpPlayed = 24;
inline constexpr int kMostFallenPlayed = 40;
// Who only holds a pose, for they stood there while nobody saw them (BodySpan::holds), takes no room of those who move: none of
// them has a place when all are taken, and one of them gives theirs to somebody who moves.
struct BodiesPlayed {
  int up = 0;      // who move
  int held = 0;    // who are up and hold a pose
  int lying = 0;
  int unseen = 0;  // who are up and go along out of the scene (RoomForOneUnseen)
};
inline bool RoomForABody(bool fallen, bool holds, const BodiesPlayed& others) {
  if (fallen) return others.lying < kMostFallenPlayed;
  return (holds ? others.up + others.held : others.up) < kMostUpPlayed;
}
inline bool NeedsAHeldPlace(bool fallen, bool holds, const BodiesPlayed& others) {
  return !fallen && !holds && others.up < kMostUpPlayed && others.up + others.held >= kMostUpPlayed;
}
// Whether a moment within that span is of somebody who takes the room of the fallen: the dead, and one who lives and lies where
// their take ended (BodySpan::lies). Among those who are up they would lose their place to whoever moves.
inline bool HasTheRoomOfTheFallen(const BodySpan& span, const BodyMoment& moment) { return moment.fallen || span.lies; }
// Who goes along unseen, to be in the scene in a moment (core/dress_times.h CastPart), has a place only while so many are left, and
// takes no room of anybody in the scene: when all are taken one of them gives theirs, before one who holds a pose does.
inline constexpr int kLeftByTheUnseen = 2;
inline bool RoomForOneUnseen(const BodiesPlayed& others) { return others.up + others.held + others.unseen + kLeftByTheUnseen <= kMostUpPlayed; }
inline bool NeedsAnUnseenPlace(bool fallen, const BodiesPlayed& others) {
  return !fallen && others.unseen > 0 && others.up + others.held + others.unseen >= kMostUpPlayed;
}

// Whether the body moves as recorded right up to the frame, or right from it on: one who then gets into a vehicle or out
// of it does so in the recording. `within`: RideReach of the ride. Not one who has lain there since their take ended.
bool RealUpTo(const std::vector<BodySpan>& spans, double frame, double within);
bool RealFrom(const std::vector<BodySpan>& spans, double frame, double within);
// How many frames a recorded walk may end before the actor's seat, or begin after it, and still be one movement with it. A
// recorded seat: kBodyHolds, for the walk ends with the recorder's last look before the seat and the ride begins with the
// next one, however long the game's frame was between them. One set by hand has to be right there.
double RideReach(const Item& actor, int fps);

// Where the body is in the film: the recorded place, moved and turned as the take is played from where its walk begins
// (`block`). `reader` reads the track; false when the recording has no place there.
bool BodyPlace(const BodyTrack& track, BodyReader* reader, const Walk& walk, const WalkBlock& block, const BodySpan& span, const BodyBone& body,
               WalkPoint* place, float* heading);

// Where a take and its body's track meet (BodyPlace): the same for every moment of a span.
struct BodyMeeting {
  bool found = false;           // false: the recording has no place there
  float first[3] = {};          // the body's middle there, as it was recorded
  double was[3] = {};           // and where its feet were
  WalkPoint film{};             // where the film has them
  bool there = false;           // it is played where it was recorded
  double turn = 0, cos_turn = 1, sin_turn = 0;
};
// BodyPlace for one body that is asked for tick by tick: where the two meet is worked out once, and anew when anything it
// follows from changes. A track is known by its use: a file's name is made of what is in it (core/body_file.h).
class KeptBodyPlace {
 public:
  bool Of(const Document& doc, const BodyTrack& track, BodyReader* reader, const Walk& walk, const WalkBlock& block, const BodySpan& span,
          const BodyBone& body, WalkPoint* place, float* heading);
  // How many times it was worked out (for tests).
  uint64_t made() const { return made_; }

 private:
  uint64_t serial_ = 0, revision_ = 0;
  int shot_ = -1;
  BodyUse played_, use_;        // the span's and the walk's
  double at_ = 0;               // the span's
  WalkPoint from_{};            // the block's
  float from_heading_ = 0;
  const BodyKey* take_ = nullptr;
  size_t keys_ = 0;
  BodyMeeting meeting_;
  uint64_t made_ = 0;
};

// A take's switch: whether the actor's takes and seats of the movement file `file` play it, in one undo step. False when
// nothing changed.
bool PlayRealMovement(Document* doc, int actor, const std::string& file, bool on);
// The files the film's actors use, each once, switched on or not.
std::vector<std::string> MovementFilesOf(const Film& film);

// How far the feet slide over the ground when each pose is taken for the moment `shift` ticks away from the one it is
// noted with: which moment the game's poses belong to is told by the standing foot, which stays where it is. Fed once a
// tick with where the body is, the way it faces and its feet within it.
class FootSlide {
 public:
  void Add(double seconds, const WalkPoint& body, float heading, const float left[3], const float right[3]);
  // The mean speed of the slower foot in metres a second, for -1, 0 and 1; below 0: too little was walked.
  float Speed(int shift) const;
  size_t steps() const { return steps_; }

 private:
  struct One {
    double seconds = 0;
    WalkPoint body{};
    float heading = 0;
    float feet[2][3] = {};
  };
  std::vector<One> last_;   // at most four
  double slid_[3] = {};
  double walked_ = 0;       // seconds
  size_t steps_ = 0;
};

}  // namespace gta6d
