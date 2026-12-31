#pragma once

// What the people of a recording had on, and when: the reads of the recorder (plugin/record.h), what changed between two of
// them, and which of somebody's sets of clothes the film has them in. An actor of a film has one set (Item::dress), and the
// two leads change in the middle of a recording: a mask goes on, a vest, or a story dresses them.

#include <cstdint>
#include <vector>

#include "core/played_people.h"

namespace gta6d {

// A piece somebody was seen in: its item, and the pack it is of where the game said so (0: not known).
struct SeenPiece {
  uint32_t item = 0;
  uint32_t pack = 0;
};

// What came on and what went off between two reads. The order the game has the pieces in says nothing, and a pack that
// only one of the reads knows is no other piece.
struct ClothesChange {
  std::vector<SeenPiece> on, off;
  bool any() const { return !on.empty() || !off.empty(); }
};
ClothesChange ClothesChanged(const std::vector<SeenPiece>& before, const std::vector<SeenPiece>& now);

// When what somebody has on is read: twice a second until it could be, and after twenty tries every ten seconds, as long as
// the recording lasts (a lead whose look the game had not built yet had no clothes in the film). Then a lead's once a
// second, for they change; nobody else's again.
struct ClothesReads {
  int tries = 0;       // in a row that said nothing
  double next = 0;     // not before this second
  bool done = false;   // read, and not to be read again
  bool once = false;   // read before
  double soon = -1;    // the reads after this second are close together; below 0: they are not
  bool Due(double now) const { return !done && now >= next; }
  void NotThere(double now);   // the game has them not just now
  // It said nothing. True the one time that is to be told.
  bool Failed(double now);
  void Read(double now, bool again);
  // A story may have dressed them anew just now, as it does where the view cuts and where it puts them elsewhere: they are read
  // at once, and 0.1, 0.3, 0.6 and 1.0 s after that. Nothing for one who is not read again, nor for one not read yet.
  void Soon(double now);

 private:
  double After(double now, double otherwise);
};

// All the sets of clothes somebody was seen in, each kept once, and which they had on from when. After kMostSets of them a new
// one is not kept, and the time in it is no other set's.
inline constexpr size_t kMostSets = 32;
struct WornSets {
  struct Since {
    double second = 0;
    int set = -1;      // its place in `sets`; below 0: one that is not kept
    double until = 0;  // the last second they were read in it
  };
  std::vector<std::vector<SeenPiece>> sets;
  std::vector<int> looks;        // the look of their model under each of `sets` (core/look_worn.h), from 0; -1: not read
  std::vector<Since> times;
  std::vector<SeenPiece> last;   // on at the last read
  // They were read in `pieces`, over `look` of their model's: what changed since the last read, and nothing the first time.
  ClothesChange Read(double second, const std::vector<SeenPiece>& pieces, int look = -1);
};

// One set of clothes, and the second it was first seen. No pieces: one that was not kept.
struct ClothesSet {
  double from = 0;
  std::vector<SeenPiece> pieces;
  int look = -1;      // the look of their model under it, from 0; -1: not read
  double until = 0;   // the last second they were read in it (WornSets::Since::until)
};
// Which of somebody's sets the film has them in, by its place in `sets` (in the order of their seconds): the one they wore
// longest while the person played them, `who` in `spells`, until `end`; the first one on, of several as long. Of somebody who
// was never played all the time from the first set counts. A set worn twice counts together, as the first; one that was not
// kept is never the film's. -1 when there is none. `worn` gets the seconds each was worn while they were played. A set that
// another body of theirs had on beside one that was read on after it is worn no longer than it was read, here and below.
int FilmsClothes(const std::vector<ClothesSet>& sets, const std::vector<PlayedSpell>& spells, int who, double end,
                 std::vector<double>* worn = nullptr);
// The look somebody had under the clothes the film has them in, `film` of `sets`; -1 when it was never read with those on.
int LookUnder(const std::vector<ClothesSet>& sets, int film);

// The clothes somebody changes into in the middle of the film. They are read about once a second, so where the change was is
// told by what else happened between the last read in the old ones and the first in the new: the game put them elsewhere, it
// made their body anew or they were seen again, the view cut. Seconds of the reads' clock, ascending.
struct ClothesMoments {
  std::vector<double> leaps, anew, cuts;
};
// Those on somebody's way: halfway between the two looks a leap is between (core/leaps.h), as their body goes there
// (core/body_track.cpp MomentOf), and where they were seen again after kOtherMostGap or more.
ClothesMoments MomentsOn(const std::vector<OtherSample>& way);
// And those where what the person saw cuts (core/view_cuts.h): `views` with seconds from `first` on for frames.
std::vector<double> CutsOf(const std::vector<PlayedView>& views, double first);

enum class ChangedBy { Start, Leap, Anew, Cut, Read };
struct ClothesTime {
  double second = 0;
  int set = 0;   // the first of `sets` with these pieces
  ChangedBy by = ChangedBy::Read;
};
// Which of `sets` (in the order of their seconds) somebody has on in the film from when, from their second `from` up to `end`;
// `died`: below 0, they live. The first is from `from` on; one alone: they never change. A set worn for less than
// kLeastWorn in all is the game in the middle of it, and is left out where there is one worn for longer; of more than
// kMostSetsWorn the one worn shortest is taken for the one most like it. A change is as far back as the last leap since the last
// read in the clothes before it, less kReadLate, for the game dresses somebody some ticks after the cut; else the last time
// their body was made anew; else the last cut; else it is where they were read in the new ones. `shown`: of each of `sets`
// the one the film has them in for it, -1 for none.
inline constexpr double kLeastWorn = 3.0;   // seconds
inline constexpr size_t kMostSetsWorn = 6;   // their own and kFurtherOfOne of core/dress_times.h
inline constexpr double kReadLate = 0.15;   // seconds
std::vector<ClothesTime> ClothesChanges(const std::vector<ClothesSet>& sets, const ClothesMoments& moments, double from, double end,
                                        double died, std::vector<int>* shown = nullptr);
// The one of those they have on where the film shows but one (an older version does): `film` (FilmsClothes) or what it was taken
// for (`shown`), else the one worn longest up to `end`; -1 for none.
int MainClothes(const std::vector<ClothesTime>& changes, const std::vector<int>& shown, int film, double end);

}  // namespace gta6d
