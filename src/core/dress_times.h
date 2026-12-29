#pragma once

// An actor of a recording who has other clothes on for parts of the film (Item::dress_sets, Item::dress_at): which when, and what
// becomes of that as the film is edited. Both lists empty is one set of clothes for the whole film, and nothing here does anything then.
//
// Each take and each ride keeps what they have on in it, wherever the others go: a take takes it along, a ride keeps to its vehicle's
// drive. Where a ride lies over a take, that is what is seen. After a take, and out of a ride, they go on in what they had on last.
// A change in the last two frames before a ride is that ride's, for the recorder has it halfway between two looks at them.

#include <functional>
#include <limits>
#include <vector>

#include "core/film.h"

namespace gta6d {

// What the actor has on at the scene frame `frame`: 0 the item's own clothes, n those of `dress_sets[n - 1]`.
int DressSetAt(const Item& actor, double frame);
// The changes as they count: in the order of their frames, none before the film's start, none to a set there is none of, and
// none to the clothes they have on already.
std::vector<DressTime> DressTimesOf(const Item& actor);

// Leaves of both lists what the film up to the frame `end` has a use for. A set nobody wears goes; is that the item's own, the one
// worn longest in the film's `length` frames is its own from now on. With one set left both lists are empty, as they are for a C Actor.
void SettleDress(Item* actor, double length, double end = std::numeric_limits<double>::infinity());
// The item's own clothes for the whole film.
void ForgetDress(Item* actor);

// Everything the actor does, still where it was, is about to be moved by so many frames (core/actor_copy.h ShiftPerformances).
void ShiftDress(Item* actor, int by, int fps);
// The actor's walks, still as they were, are about to be `now`.
void CarryDress(Item* actor, const std::vector<Walk>& now, int fps);
// All they do from the frame `from` on, where a ride begins, that ride with it, comes `by` frames later. What they changed into on
// foot in the frames they ride now goes.
void DressLaterFrom(Item* actor, int from, int by);
// The film is cut to its frames from `first` up to `end`, which is left out.
void TrimDress(Item* actor, int first, int end);
void DressToFrameRate(Item* actor, int from_fps, int to_fps);
// A take was put on the actor's track (core/take_gun.h PlaceTake) of a film of `length` frames: the walks were `was`, and it is the
// one at `index` of those there now. What they had on where it begins they have on all through it; after it they have on what they
// had on there.
void DressTheTake(Item* actor, const std::vector<Walk>& was, int index, int fps, double length);

// Does `change` to the item, and to each of its further sets as if that were an item's own clothes: an Item with the actor's kind, id,
// kit and custom, and nothing else. `change` looks at the clothes to know which are meant: what number a set has is another matter in
// each step of undo.
void EachDress(Item* actor, const std::function<void(Item*)>& change);

// The changes of a recording of `seconds`, in place of every earlier one: `times` in seconds from its start, the first film's frame
// from `start` on. The item has the recording's main clothes on already (core/recording.cpp WearRecorded). A look somebody chose for
// the actor is under all of them, and so is the item's where a set's own was not read. Not for a C Actor.
void WearChanges(Item* actor, const std::vector<DressSet>& sets, const std::vector<DressTime>& times, int fps, double start,
                 double seconds);

}  // namespace gta6d
