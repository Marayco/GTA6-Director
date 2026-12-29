#pragma once

// One who lives and lies where their take and its movement end, as somebody the person played who was killed: in a film that
// goes on after that they lie there on, as they lay (core/body_play.h BodySpan::lies). Whether they do, and for how long: the
// same is asked of a film that plays, of an actor's plan and as a film is cut.

#include <vector>

#include "core/body_play.h"

namespace gta6d {

// Whether the actor lies on after that walk: a take that is switched to its movement, which ends with it and has them lying
// there (BodyTrack::lies_down). Not a passer-by, who is gone by then, nor one who dies in the film (BodySpan::falls) or whom
// it has do something underneath (Item::under).
bool LiesAfter(const Item& actor, size_t walk, const BodyTrackFor& track_for);
// ActorPlan::lies of the actor. Without a walk they lie on after it is empty.
std::vector<double> LiesAfterWalks(const Item& actor, const BodyTrackFor& track_for);

// The frames in which one who lies on after a walk (LiesAfter) does so: from the take's end until they walk or ride again, or
// a performance of the `plan` takes them somewhere else. None, `until` no later than `from`, for one who has a seat then.
struct LyingTime {
  double from = 0;
  double until = 0;
};
LyingTime LyingAfter(const Item& actor, const std::vector<WalkBlock>& blocks, size_t walk, int fps, const ActorPlan* plan);

}  // namespace gta6d
