#pragma once

// An actor copied, and an actor's performances copied, moved in time and put on another: a second soldier
// who does what the first does a metre beside him, a run of performances made once and given to
// three actors, the whole of a part played a second later. Nothing here knows the game or the
// editor: the editor makes each of these one undo step (core/film.h Document).

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/film.h"
#include "core/walk.h"

namespace gta6d {

// How far from an actor his copy is set down: far enough that the two soldiers do not stand in
// each other, near enough that the copy is in the same picture.
inline constexpr float kCopyApart = 1.0f;   // metres

// Where his copy stands from him: kCopyApart to his right, square to the way he faces (he looks
// along (-sin h, 0, -cos h), core/walk.h), so a row of copies stands abreast as a squad does.
WalkPoint BesideOffset(const Item& actor);

// A copy of an actor: the same kind of soldier (Item::kit), the same facing, his performances and
// his walks, with his mark and the points of his walks moved by `offset`; a take's keys are where
// he went from where he stood, so they go with him as they are. Not hidden even when he is, so the
// copy is seen where it is put. The id, the name and the tape colour are the caller's to give
// (Document::AddCopy).
Item CopyOfActor(const Item& actor, const WalkPoint& offset);
// "Actor N": the first such name no actor of the shot has, as + names a new one and a copy is named.
std::string FreeActorName(const Shot& shot);

// Actors copied to be pasted later, in the same shot, another one or another film. Each is whole: its clothes, its
// performances, walks, faces and poses.
struct CopiedActors {
  std::vector<Item> actors;
  std::vector<Item> around;   // the shot's other items they name (aimed at, in an act with...): id, kind, name and kit only
  int fps = 24;               // the film's they come from
  int length = 0;             // and their shot's, in its frames
  bool empty() const { return actors.empty(); }
};
CopiedActors CopyActorsOut(const Shot& shot, std::vector<Item> actors, int fps);
// An actor's frames on another film's rate: what it does begins at the same seconds.
void ToFrameRate(Item* actor, int from_fps, int to_fps);
// Every item the actor names (whom it aims at or shoots, who shot it, its partner in an act) is `now(id)` instead; 0:
// it is not there, and what needs it goes.
void Relink(Item* actor, const std::function<int(int)>& now);
// `offset`, or as many steps of kCopyApart to the first one's right past it as it takes for none of them to stand in an
// actor or a vehicle of the shot.
WalkPoint FreeOffset(const Shot& shot, const std::vector<Item>& actors, WalkPoint offset);
// Puts them in the open shot, moved by `offset`, each named by `name`; those pasted together keep what they do with each
// other. The shot grows to hold what they do, up to the length of the one they come from. Returns the new items; the
// caller ends the gesture.
std::vector<int> PasteActors(Document* doc, const CopiedActors& copied, const WalkPoint& offset,
                             const std::function<std::string(const Shot&, const Item&)>& name, std::string_view label,
                             std::string_view gesture);

// The frame after an actor's last performance ends; 0 when he has none.
int ClipsEnd(const std::vector<Clip>& clips);

// Moves all of an actor's performances and walks `delta` frames later (earlier for less than 0),
// together, so what he does keeps its own timing. None goes before the film's start: a delta that
// would take the first of them there is cut to it, and one that would take his death on foot onto a
// seat he got out of before, to the end of that ride. Returns the frames they moved by. `fps` is the film's: what he changes
// into goes by how long a take is.
int ShiftPerformances(Item* actor, int delta, int fps = 60);
// All that ShiftPerformances and ShiftWithGun (core/take_gun.h) move, out of `shifted`, a copy of the actor that was moved.
void PutShifted(Item* actor, Item shifted);
// The frame his first performance or walk begins at; -1 when he has none.
int FirstStart(const Item& actor);

// A run of an actor's performances, copied to be put on him or another elsewhere: clips `first` to
// `last` (both kept, in either order), each start counted from the first one's. None for a run
// that is not his.
std::vector<Clip> CopyClips(const std::vector<Clip>& clips, int first, int last);
// The frames a copied run lasts, from its first start to its last end.
int CopiedSpan(const std::vector<Clip>& copied);
// Puts a copied run on `clips` from frame `at`, each where it was from the first, by the rules of
// PlaceClip (core/performance.h): one that would begin inside another begins where that one ends,
// and one is cut short where the next begins or the shot ends. Returns how many found room; the
// index each one went to, in the copied order, goes to *placed (-1 for one that found none).
int PasteClips(std::vector<Clip>* clips, const std::vector<Clip>& copied, int at, int shot_length,
               std::vector<int>* placed = nullptr);

}  // namespace gta6d
