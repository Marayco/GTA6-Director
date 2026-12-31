#pragma once

// An actor of a recording who has other clothes on for parts of the film (Item::dress_sets, Item::dress_at): which when, and what
// becomes of that as the film is edited. Both lists empty is one set of clothes for the whole film, and nothing here does anything then.
//
// Each take and each ride keeps what they have on in it, wherever the others go: a take takes it along, a ride keeps to its vehicle's
// drive. Where a ride lies over a take, that is what is seen. After a take, and out of a ride, they go on in what they had on last.
// A change in the last two frames before a ride is that ride's, for the recorder has it halfway between two looks at them.

#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <set>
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
// Changes to a set that is the same as one before it, or as the item's own, are to that one from now on, and SettleDress after this
// leaves it out. For a film that is opened: what two of its sets differed in may be no clothes any more (core/gun_strap.h).
void JoinSameDress(Item* actor);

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

// --- who is seen when: one body in the game for each set of clothes ---

// Off until it was looked at in the game. On, one who changes clothes is played by a body for each set, all of them in the game all along
// and one of them in the scene (CastPartsOf). Off, they have the item's own clothes on for the whole film.
inline constexpr bool kClothesChange = true;
// The most bodies there are beside the one every actor has: of one actor (as many as a recording gives sets, core/clothes_watch.h
// kMostSetsWorn), and in the open scene, where each is a whole person with all their clothes in memory. What one takes was never
// measured: with less than kPlentyOfMemory, where the game leaves some hundred megabytes, there are fewer, and FurtherBodiesFor says whose.
inline constexpr int kFurtherOfOne = 5, kFurtherOfAFilm = 14, kFurtherWithLittle = 8;
inline constexpr uint64_t kPlentyOfMemory = 24ull << 30;
inline constexpr int FurtherOfAFilm(uint64_t memory) { return memory >= kPlentyOfMemory ? kFurtherOfAFilm : kFurtherWithLittle; }

// From one change of clothes to the next, which is left out of it. The first begins before the film, the last never ends.
struct DressStretch {
  double from = 0, until = 0;
  int set = 0;
  bool Has(double frame) const { return frame >= from && frame < until; }
};
// Who is in a seat is so for whole frames: a change in a ride is at one here too, and beside the beginning or the end of a ride it is at
// that. The dead change no more.
std::vector<DressStretch> DressStretchesOf(const Item& actor);

// One of the bodies an actor is played by.
struct CastPart {
  int base = 0;                     // the film's item
  int set = 0;                      // whose clothes it has on, counted as DressSetAt does
  std::vector<DressStretch> seen;   // when it is the one in the scene
  // What it goes by: the film's item in this set's clothes, with this body's number. Of the rides, the shots, the aims and the death it
  // has those of its stretches.
  Item item;
  bool Has(double frame) const;
  bool Near(double frame, double frames) const;   // in one of its stretches, or no more than so many frames from one
  bool BeginsAt(int frame) const;                 // one of them does: a ride from there on is one the actor is in already
};
// The further body for each of the actor's sets has the number in `numbers`, 0 for none, and is `there` or not. While it is not, and where
// there is none, the first body, which has the item's own number, is seen in its place: at every moment exactly one is. The first one
// comes first. None for an actor who has no further one, a C Actor, and one fastened to a vehicle's hood or roof.
std::vector<CastPart> CastPartsOf(const Item& actor, const std::vector<int>& numbers, const std::vector<bool>& there);
// Those of everybody in the shot, in the order of its items, with the further bodies in `gets`; `there` is asked with a further body's
// number.
std::vector<CastPart> CastPartsOf(const Shot& shot, const std::set<int>& gets, const std::function<bool(int)>& there);
// The numbers of the further bodies the shot gets at `frame`, no more than `most`: those whose clothes are on then, those of the next
// `soon` frames, the soonest first, those in `has`, which are dressed already, and then those worn longest. When all have room they are
// the same at every moment.
std::set<int> FurtherBodiesFor(const Shot& shot, double frame, double soon, int most, const std::set<int>& has);

// The number of an actor's body for a further set: above 0, and no other actor's nor any item's. 0 when there can be none.
int BodyNumber(int item, int set);

// Whether an actor is in the scene with another of their bodies than before: its number, by the film's item. Who is not named has the
// one of the item's own number.
bool OtherBodies(const std::map<int, int>& was, const std::map<int, int>& now);
// The clothes an item goes by, to know them again: the same number of a body may be for other ones once the film was edited.
DressSet ClothesOf(const Item& item);
bool SameClothes(const DressSet& a, const DressSet& b);

// The changes of a recording of `seconds`, in place of every earlier one: `times` in seconds from its start, the first film's frame
// from `start` on. The item has the recording's main clothes on already (core/recording.cpp WearRecorded). A look somebody chose for
// the actor is under all of them, and so is the item's where a set's own was not read. Not for a C Actor.
void WearChanges(Item* actor, const std::vector<DressSet>& sets, const std::vector<DressTime>& times, int fps, double start,
                 double seconds);

}  // namespace gta6d
