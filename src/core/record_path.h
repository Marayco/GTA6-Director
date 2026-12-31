#pragma once

// A path that is recorded rather than drawn: the person plays the actor from the playhead on, and the take of that (core/walk.h
// Walk::take) is where the actor goes in that time. What the actor did in that time before gives way to it, and only in that time:
// what comes before and after stays, all in the one step of undo that puts the take there. Nothing here knows the game.

#include <string>
#include <vector>

#include "core/film.h"
#include "core/walk_plan.h"

namespace gta6d {

// Why nobody can record a path for the actor at the frame of the scene, to be read by the person; empty when they can. One who is
// dead by then does nothing any more; one who sits in a vehicle there is not on foot. At the film's start they may be in one: what
// is recorded there can be its drive.
std::string WhyNoPath(const Shot& shot, const Item& actor, int frame);

// Where the actor stands as a path recorded from `frame` on begins, when a drawn walk is under way there: that walk is cut short so
// that they come to a stand by then (ClearForPath). False when there is none, and they are where the film has them.
bool PathBegins(const Item& actor, int frame, int fps, const GaitTable& gaits, const WalkRestart* restart, OnPath* at);

// Ties a take to where in the world it was recorded, whatever the actor does before it. It goes along with the actor's mark.
void SetAtItsPlace(Walk* take, const Item& actor);

// Clears the actor's row for `path`, a take at its frame that is SetAtItsPlace and not among the walks yet: the walks and the
// performances are cut out of its time.
// - A drawn walk under way as it begins comes to a stand by then; what was still ahead of it as the path ends is walked from there,
//   up to what the actor does next.
// - A take begun before it keeps its beginning, and its rest when the path ends where the actor was in it by then: they would be
//   put elsewhere from one frame to the next. One begun in the path's time is recorded anew with it.
// - A later take stays where it is in the world, and all that is later keeps its time: a drawn walk that sets off from elsewhere now
//   and would be longer than there is time for is cut short.
void ClearForPath(Item* actor, const Walk& path, int fps, const GaitTable& gaits, const WalkRestart* restart = nullptr);
// The same in a film, with all that was done in the takes there, in the step of undo of `gesture`.
void ClearForPath(Document* doc, int actor, const Walk& path, const GaitTable& gaits, const WalkRestart* restart, const char* label,
                  const char* gesture);

// The actor's walks with the take `index` cut to the timeline's frames from `first` up to `end`, which is left out: it stays where it
// is, in time and in the world, and so do the takes after it. The frames are held to the ones it has, and to a tenth of a second at
// least. Empty when it is no take or nothing of it would go.
std::vector<Walk> TrimmedTake(const Item& actor, int index, int first, int end, int fps, const GaitTable& gaits,
                              const WalkRestart* restart = nullptr);

}  // namespace gta6d
