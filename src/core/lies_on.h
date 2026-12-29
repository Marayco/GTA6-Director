#pragma once

// One who lives and lies where their take and its movement end, as somebody the person played who was killed: in a film that
// goes on after that they lie there on, as they lay (core/body_play.h BodySpan::lies). Whether they do, and for how long: the
// same is asked of a film that plays, of an actor's plan and as a film is cut.

#include <vector>

#include "core/body_play.h"

namespace gta6d {

struct OtherSample;   // core/recorded_scene.h

// Whether the actor lies on after that walk: a take that is switched to its movement, which ends with it and has them lying
// there (BodyTrack::lies_down). Not a passer-by, who is gone by then, nor one who dies in the film (BodySpan::falls) or whom
// it has do something underneath (Item::under).
bool LiesAfter(const Item& actor, size_t walk, const BodyTrackFor& track_for);
// The second of such a take from which on they lie there for good: its last. As a recording stops the recorder may have one look
// more at them than their body had, and the game takes one who was killed away, hundreds of metres, from one look to the
// next: what the take has after that of somebody elsewhere is not of the one who lies there.
double LiesFrom(const Walk& walk, const BodyTrack& track);
// The same looks are left out of what the recorder saw of somebody whose body has the `track`, before a film has it. `zero`:
// the second of `way` the track counts from.
void EndWhereTheyLie(std::vector<OtherSample>* way, const BodyTrack& track, double zero);
// ActorPlan::lies of the actor. Without a walk they lie on after it is empty. A film made with those looks in it has its take
// end elsewhere: there they go on from where they lie, which is one more of the places in `restart` then.
std::vector<double> LiesAfterWalks(const Item& actor, const BodyTrackFor& track_for, int fps, const GaitTable& gaits, WalkRestart* restart);

// The frames in which one who lies on after a walk (LiesAfter) does so: from the take's end until they walk or ride again, or
// a performance of the `plan` takes them somewhere else. None, `until` no later than `from`, for one who has a seat then.
struct LyingTime {
  double from = 0;
  double until = 0;
};
LyingTime LyingAfter(const Item& actor, const std::vector<WalkBlock>& blocks, size_t walk, int fps, const ActorPlan* plan);

}  // namespace gta6d
