#pragma once

// Performances that carry an actor over the ground (core/performance_ways.h) in the film's time: where the body is at every
// frame, and where the actor stands once a clip is over. Someone who storms off stays where they went: their next clip and
// their next walk go on from there. All of it is worked out from the film, so that a frame played, sought or exported is the
// same one, however long the frames before it took.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core/film.h"
#include "core/game_performances.h"
#include "core/walk_plan.h"

namespace gta6d {

struct BodyTrack;   // core/body_track.h

class Document;

// How much of its performance a clip is into at the film's `frame`: 1 its whole length, more for one that loops.
double PerformanceInto(const Clip& clip, double frame, int fps, float seconds, bool loops);

// A stretch of the film in which a clip has an actor's whole body and carries it: from the clip's start (or the end of the
// walk, the ride or the act for two it begins in) until its end, or until the actor walks off, gets in, is had by an act or
// dies. (Not an aim: under a clip none is played.)
struct Carried {
  int clip = -1;                          // among the actor's clips
  const GamePerformance* one = nullptr;   // what it plays: kept by whoever answers PerformanceFor
  bool loops = false;
  double from = 0, until = 0;             // the film's frames
  double into = 0, into_until = 0;        // how far into its performance the clip is then
  WalkPoint place{};                      // where the body stands and faces (radians) at `from`
  float heading = 0;
};
// How far the body has gone by `into` the performance, from where it stood at the carry's start.
WaySpot GoneSince(const Carried& carry, double into);
// Where the clip is told from for that: its own start, in its round `round` (from 0) of one that loops.
void StartOfRound(const Carried& carry, int round, float place[3], float* heading);

// The height of what the body stands on at `into` a carry's performance; false where that is not known, or the actor was not
// on the ground as it began: it keeps its height (core/way_ground.h).
using GroundAfter = std::function<bool(const Carried& carry, double into, float* height)>;

// Where the film has an actor all along: on foot again after its rides and after what carried it.
struct ActorPlan {
  WalkRestart restart;          // for WalkBlocksOf and StandOf (core/walk_plan.h)
  std::vector<Carried> carries;   // in the film's order
  GroundAfter ground;
  // The actor's walks with that restart, worked out once: every tick asks for them several times. `made_of`: what they
  // were worked out from, 0 for none (BlocksByPlan).
  std::vector<WalkBlock> blocks;
  uint64_t made_of = 0;
  // Of each of the actor's walks the second of its take at which they lie for good, when they lie on after it by their recorded
  // movement; below 0: they do not (core/lies_on.h). Empty: after none, or whoever made the plan has not the movement.
  std::vector<double> lies;
};
// `rides`: where the actor's rides leave them (core/ride.h RideRestart, or RestartOf where the places are not known).
// `track_for`: core/body_play.h BodyTrackFor.
ActorPlan PlanActor(const std::vector<Item>& items, const Item& actor, const WalkRestart& rides, int fps, const GaitTable& gaits,
                    const PerformanceFor& performance_for, const GroundAfter& ground = {},
                    const std::function<const BodyTrack*(const BodyUse&)>& track_for = {});
// The actor's walks going on as the plan's restart has it (WalkBlocksOf), and where they stand by them (StandOf): the plan's
// own blocks while the actor's walks, mark and heading are still those it was made of, else worked out.
std::vector<WalkBlock> BlocksByPlan(const Item& actor, const ActorPlan& plan, int fps, const GaitTable& gaits);
Stand StandByPlan(const Item& actor, const ActorPlan& plan, double frame, int fps, const GaitTable& gaits);
// The same plan for a copy of the actor with the same walks, mark and heading (core/dress_times.h CastPart): the blocks are its own too.
ActorPlan PlanOfACopy(const ActorPlan& plan, const Item& actor, const Item& copy, int fps);
// The carry the actor is in at `frame`; null for none.
const Carried* CarriedAt(const ActorPlan& plan, double frame);
// Where the actor's body is at `frame`, in the middle of a clip too.
Stand BodyAt(const Item& actor, const ActorPlan& plan, double frame, int fps, const GaitTable& gaits);
// The same for a camera that keeps to the actor (core/camera_rig.h): round a clip that carries them, the place is evened out
// over kSteadySeconds to either side and the heading goes over from the one the whole performance begins with to the one it
// ends with, so that a dancer's spins and steps do not throw the picture about. A clip that begins or ends in the middle of
// its performance has the same heading at the same moment of it, trimmed or not; what stands before and after goes over to it.
inline constexpr double kSteadySeconds = 0.3;
Stand SteadyAt(const Item& actor, const ActorPlan& plan, double frame, int fps, const GaitTable& gaits);

// The plan of an actor of the film, from whoever knows its vehicles' tracks and its performances.
using PlanFor = std::function<std::shared_ptr<const ActorPlan>(const Item& actor)>;

// The plans of a film's actors, each worked out once and kept until the film or the world it was worked out with changes.
class ActorPlans {
 public:
  // `actor`: one of the document's own, else (a copy with changes) it is worked out and not kept. `tracks`: what else this
  // actor's plan is made of, none for one who never rides; `world`: what else all are. Another of either and it is made anew.
  std::shared_ptr<const ActorPlan> Get(const Document& doc, const Item& actor, const void* tracks, uint64_t world,
                                       const std::function<ActorPlan(const Item&)>& make);
  uint64_t made() const;   // how many it worked out (for tests)

 private:
  struct Kept {
    const void* tracks = nullptr;
    std::shared_ptr<const ActorPlan> plan;
  };
  mutable std::mutex mutex_;
  std::map<int, Kept> plans_;
  uint64_t serial_ = 0, revision_ = 0, world_ = 0, made_ = 0;
  int shot_ = -1;
};

}  // namespace gta6d
