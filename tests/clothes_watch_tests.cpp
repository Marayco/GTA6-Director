// What the people of a recording had on, and when (core/clothes_watch.h).

#include "core/clothes_watch.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

constexpr uint32_t kPack = 0x44E21C90;
const SeenPiece kTee{0x601, kPack}, kJeans{0x604, kPack}, kBoots{0x607, kPack}, kMask{0xAC5C6AB0, kPack}, kVest{0x611, kPack};

bool Same(const std::vector<SeenPiece>& a, const std::vector<SeenPiece>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i].item != b[i].item || a[i].pack != b[i].pack) return false;
  }
  return true;
}

// What changed between two reads: the pieces on and off, and nothing when the game has them in another order or says a
// pack one time only.
void WhatChanged() {
  const std::vector<SeenPiece> before = {kTee, kJeans, kBoots};
  CHECK(!ClothesChanged(before, before).any());
  CHECK(!ClothesChanged(before, {kBoots, kTee, kJeans}).any());
  CHECK(!ClothesChanged(before, {kBoots, {kTee.item, 0}, kJeans}).any());
  const ClothesChange masked = ClothesChanged(before, {kMask, kJeans, kBoots, kTee, kVest});
  CHECK(masked.any() && Same(masked.on, {kMask, kVest}) && masked.off.empty());
  const ClothesChange bare = ClothesChanged(before, {kBoots, kJeans});
  CHECK(bare.any() && bare.on.empty() && Same(bare.off, {kTee}));
  // Another colour of it: the same item of another pack.
  const SeenPiece other{kTee.item, 0x1234};
  const ClothesChange swapped = ClothesChanged(before, {other, kJeans, kBoots});
  CHECK(Same(swapped.on, {other}) && Same(swapped.off, {kTee}));
}

// The game says nothing for twenty reads and more: it is asked on, more slowly, and told once.
void ReadUntilItCanBe() {
  ClothesReads reads;
  int asked = 0, told = 0;
  double read_at = -1;
  for (double now = 0; now < 60 && read_at < 0; now += 0.1) {
    if (!reads.Due(now)) continue;
    ++asked;
    if (now >= 25) {   // only now is there anything to be read
      reads.Read(now, false);
      read_at = now;
    } else if (reads.Failed(now)) {
      ++told;
    }
  }
  CHECK(told == 1);
  CHECK(read_at >= 25 && read_at < 36);
  CHECK(asked >= 21 && asked <= 24);
  // Read: nobody but a lead is read again.
  CHECK(!reads.Due(1000));
  ClothesReads lead;
  lead.Read(5, true);
  CHECK(!lead.Due(5.5) && lead.Due(6.1));
  // Not there for a while is no failed read.
  ClothesReads away;
  for (double now = 0; now < 60; now += 0.5) {
    CHECK(away.Due(now));
    away.NotThere(now - 0.01);
  }
  CHECK(away.tries == 0);
}

// Jason goes along from the start in what he has on, and is played from 400 s in his mask: the film has the mask, which he
// wore while he was played, and not what he had on as the recording began.
void TheClothesOfTheTimeTheyWerePlayed() {
  const std::vector<SeenPiece> casual = {kTee, kJeans, kBoots}, robbery = {kTee, kJeans, kBoots, kMask, kVest};
  const std::vector<PlayedSpell> spells = {{0, 0}, {400, 1}};
  std::vector<double> worn;
  CHECK(FilmsClothes({{0.3, casual}, {390, robbery}}, spells, 1, 700, &worn) == 1);
  CHECK(worn.size() == 2 && worn[0] == 0 && worn[1] == 300);
  // Changed only in the middle of it: the longer of the two.
  CHECK(FilmsClothes({{0.3, casual}, {500, robbery}}, spells, 1, 700, &worn) == 1);
  CHECK(worn[0] == 100 && worn[1] == 200);
  CHECK(FilmsClothes({{0.3, casual}, {600, robbery}}, spells, 1, 700) == 0);
  // The mask on, off, and on again counts together, and is the first of them.
  CHECK(FilmsClothes({{0.3, casual}, {450, robbery}, {500, casual}, {550, robbery}, {600, casual}}, spells, 1, 640, &worn) == 0);
  CHECK(worn[0] == 140 && worn[1] == 100 && worn[2] == 0 && worn[3] == 0 && worn[4] == 0);
  CHECK(FilmsClothes({{0.3, casual}, {410, robbery}, {500, casual}, {550, robbery}, {600, casual}}, spells, 1, 640, &worn) == 1);
  // Played twice, the other lead between: both times count.
  const std::vector<PlayedSpell> there_and_back = {{0, 0}, {100, 1}, {200, 0}, {260, 1}};
  CHECK(FilmsClothes({{1, casual}, {190, robbery}}, there_and_back, 0, 300, &worn) == 0);
  CHECK(worn[0] == 100 && worn[1] == 60);
}

// A helmet on and off with every ride of a long recording: two sets, however often they change, and a change told only when
// there is one. More sets than are kept: the time in one that is not is nobody's, and one that is known counts on.
void ManyChanges() {
  const std::vector<SeenPiece> bare = {kTee, kJeans}, helmet = {kTee, kJeans, kMask};
  WornSets rides;
  int told = 0;
  for (int second = 0; second < 600; ++second) {
    // Half a minute without it and ten seconds with it.
    if (rides.Read(second, second % 40 < 30 ? bare : helmet).any()) ++told;
  }
  CHECK(rides.sets.size() == 2 && rides.times.size() == 30 && told == 29);
  CHECK(rides.times[0].set == 0 && rides.times[1].set == 1 && rides.times[2].set == 0 && rides.times[1].second == 30);

  WornSets wardrobe;
  told = 0;
  double second = 0;
  const auto wear = [&](uint32_t item, int seconds) {
    for (int i = 0; i < seconds; ++i) told += wardrobe.Read(second++, {{item, kPack}, kJeans}).any() ? 1 : 0;
  };
  for (uint32_t i = 0; i < 40; ++i) wear(0x1000 + i, i == 20 ? 50 : 10);
  CHECK(wardrobe.sets.size() == kMostSets && told == 39);
  CHECK(wardrobe.times[31].set == 31 && wardrobe.times[32].set == -1 && wardrobe.times[39].set == -1);
  wear(0x2000, 300);   // five minutes in one that is not kept
  CHECK(told == 40 && wardrobe.times.size() == 41);
  wear(0x1003, 45);
  CHECK(told == 41 && wardrobe.times.back().set == 3);
  // What the film has them in: the set of fifty seconds or the one of 55 in two parts, and not the last that was kept.
  std::vector<ClothesSet> sets;
  for (const WornSets::Since& since : wardrobe.times) {
    sets.push_back({since.second, since.set < 0 ? std::vector<SeenPiece>{} : wardrobe.sets[static_cast<size_t>(since.set)]});
  }
  std::vector<double> worn;
  CHECK(FilmsClothes(sets, {{0, 0}}, 0, second, &worn) == 3);
  CHECK(worn[3] == 55 && worn[20] == 50 && worn[31] == 10);
  for (size_t i = 32; i < worn.size(); ++i) CHECK(worn[i] == 0);
}

// Somebody nobody played, one of the two leads beside the person: what they had on longest from the first read on, not what
// they had on first. A story dressed them five seconds in.
void ACompanionsClothes() {
  const std::vector<SeenPiece> casual = {kTee, kJeans}, uniform = {kVest, kBoots};
  std::vector<double> worn;
  CHECK(FilmsClothes({{0, casual}, {5, uniform}}, {{0, 0}}, -1, 65, &worn) == 1);
  CHECK(worn[0] == 5 && worn[1] == 60);
  CHECK(FilmsClothes({{0, casual}, {60, uniform}}, {{0, 0}}, -1, 65) == 0);
  // As the plugin asks it: from the second they were first there, which counts for the first set though it was read later.
  CHECK(FilmsClothes({{4, casual}, {5, uniform}}, {{0, -1}}, -1, 8, &worn) == 0);
  CHECK(worn[0] == 5 && worn[1] == 3);
  // Gone before the second one was read: the first is what the film saw.
  CHECK(FilmsClothes({{4, casual}, {9, uniform}}, {{0, -1}}, -1, 8) == 0);
}

// Each set of clothes has the look it was worn over, read with it: the film has the look of the set it takes, not the one that
// was read first. A story's uniform is a look of its own.
void TheLookOfTheSet() {
  const std::vector<SeenPiece> casual = {kTee, kJeans}, uniform = {kVest, kBoots}, masked = {kTee, kJeans, kMask};
  WornSets seen;
  for (int second = 0; second < 5; ++second) seen.Read(second, casual, 1);
  for (int second = 5; second < 65; ++second) seen.Read(second, uniform, second < 8 ? -1 : 5);   // the game puts it together yet
  for (int second = 65; second < 70; ++second) seen.Read(second, casual, 7);
  CHECK(seen.sets.size() == 2 && seen.looks == (std::vector<int>{1, 5}));
  // From when to when they were read in each: what a change of clothes in the film goes by.
  CHECK(seen.times.size() == 3 && seen.times[0].until == 4 && seen.times[1].second == 5 && seen.times[1].until == 64 &&
        seen.times[2].until == 69);
  std::vector<ClothesSet> sets;
  for (const WornSets::Since& since : seen.times) {
    sets.push_back({since.second, seen.sets[static_cast<size_t>(since.set)], seen.looks[static_cast<size_t>(since.set)]});
  }
  CHECK(LookUnder(sets, FilmsClothes(sets, {{0, 0}}, 0, 70)) == 5);
  CHECK(LookUnder(sets, FilmsClothes(sets, {{0, 0}, {5, 1}, {65, 0}}, 0, 70)) == 1);
  // Never read with those clothes on: another set's is not theirs. Read in the same clothes another time, as the one played: it is.
  CHECK(LookUnder({{0, casual, 1}, {5, uniform}}, 1) == -1);
  CHECK(LookUnder({{0, casual, 1}, {5, uniform}, {9, masked, 2}, {12, uniform, 5}}, 1) == 5);
  CHECK(LookUnder({}, -1) == -1);
  // More sets than are kept: no look is kept for the time in one that is not.
  WornSets many;
  for (uint32_t i = 0; i < 40; ++i) many.Read(i, {{0x1000 + i, kPack}}, static_cast<int>(i));
  many.Read(40, {{0x1027, kPack}}, 39);
  CHECK(many.looks.size() == kMostSets && many.looks.back() == static_cast<int>(kMostSets) - 1 && many.times.back().set == -1);
}

// One set alone is the film's, whenever it was read; and with nobody known to be played the one of the longest time.
void OneSetOrNone() {
  const std::vector<SeenPiece> casual = {kTee, kJeans};
  CHECK(FilmsClothes({}, {{0, 0}}, 0, 100) == -1);
  CHECK(FilmsClothes({{434.9, casual}}, {{0, 0}, {434, 1}}, 1, 500) == 0);
  CHECK(FilmsClothes({{0, casual}, {50, {kTee, kJeans, kMask}}}, {}, 0, 100) == 0);
  CHECK(FilmsClothes({{0, casual}, {50, {kTee, kJeans, kMask}}}, {{0, 0}}, 3, 100) == 0);   // one who was never played
  // Read late, it is what they had on before too.
  std::vector<double> worn;
  CHECK(FilmsClothes({{10, casual}, {15, {kTee, kJeans, kMask}}}, {{0, 0}}, 0, 29, &worn) == 0);
  CHECK(worn[0] == 15 && worn[1] == 14);
}

// The seconds a lead is read at, asked every tick of 0.01 s from `from` to `until`; each read says what they have on.
std::vector<double> ReadsOf(ClothesReads* reads, int from, int until, const std::vector<int>& soon) {
  std::vector<double> at;
  for (int tick = from; tick <= until; ++tick) {
    const double now = tick * 0.01;
    if (std::find(soon.begin(), soon.end(), tick) != soon.end()) reads->Soon(now);
    if (!reads->Due(now)) continue;
    reads->Read(now, true);
    at.push_back(now);
  }
  return at;
}
bool At(const std::vector<double>& reads, const std::vector<double>& wanted) {
  return reads.size() == wanted.size() &&
         std::equal(reads.begin(), reads.end(), wanted.begin(), [](double a, double b) { return std::fabs(a - b) < 0.0151; });
}

// Where the view cuts a story may have dressed them anew: they are read close together then, and after a second as before.
void ReadSoonAfterACut() {
  ClothesReads lead;
  CHECK(At(ReadsOf(&lead, 0, 950, {550}), {0, 1, 2, 3, 4, 5, 5.5, 5.6, 5.8, 6.1, 6.5, 7.5, 8.5, 9.5}));
  // Another cut in the middle of that begins it anew.
  ClothesReads twice;
  CHECK(At(ReadsOf(&twice, 0, 700, {150, 185}), {0, 1, 1.5, 1.6, 1.8, 1.85, 1.95, 2.15, 2.45, 2.85, 3.85, 4.85, 5.85, 6.85}));
  // The game has nothing to say right then: asked again as close together, not half a second later.
  ClothesReads dressing;
  dressing.Read(1, true);
  dressing.Soon(1.5);
  CHECK(dressing.Due(1.5));
  dressing.Failed(1.5);
  CHECK(!dressing.Due(1.55) && dressing.Due(1.61));
  dressing.NotThere(1.61);
  CHECK(!dressing.Due(1.7) && dressing.Due(1.81));
  // One who is no lead is read once, and nobody before there was anything to read.
  ClothesReads other, new_one;
  other.Read(1, false);
  other.Soon(2);
  CHECK(!other.Due(1000));
  new_one.Failed(1);
  new_one.Soon(1.1);
  CHECK(!new_one.Due(1.2) && new_one.Due(1.51));
}

const std::vector<SeenPiece> kStreet = {kTee, kJeans, kBoots}, kHalf = {kJeans}, kBed = {{0x701, kPack}, {0x702, kPack}};
bool Is(const ClothesTime& one, double second, int set, ChangedBy by) {
  return std::fabs(one.second - second) < 1e-9 && one.set == set && one.by == by;
}

// A lead in the bed scene: in street clothes until the story puts them into bed in other ones. The game is seen dressing them.
void TheClothesOfTheBedScene() {
  const std::vector<ClothesSet> sets = {{0, kStreet, 0, 45.2}, {45.3, kHalf, -1, 45.3}, {46.4, kBed, 4, 119.8}};
  std::vector<int> shown;
  std::vector<ClothesTime> film = ClothesChanges(sets, {{12.0, 45.62}, {}, {45.55}}, 0, 120, -1, &shown);
  CHECK(film.size() == 2 && Is(film[0], 0, 0, ChangedBy::Start) && Is(film[1], 45.62, 2, ChangedBy::Leap));
  CHECK(shown == (std::vector<int>{0, -1, 2}));
  film = ClothesChanges(sets, {{12.0}, {}, {45.55, 60}}, 0, 120, -1);
  CHECK(film.size() == 2 && Is(film[1], 45.55, 2, ChangedBy::Cut));
  film = ClothesChanges(sets, {}, 0, 120, -1);
  CHECK(film.size() == 2 && Is(film[1], 46.4, 2, ChangedBy::Read));
  // The body made anew says it better than the view, and less well than a leap.
  film = ClothesChanges(sets, {{}, {0, 45.4}, {45.55}}, 0, 120, -1);
  CHECK(film.size() == 2 && Is(film[1], 45.4, 2, ChangedBy::Anew));
  // Two cuts between the two reads: the last one. And the game dresses them some ticks after a cut: the read right after it still
  // saw the old clothes. A cut long before is another one.
  film = ClothesChanges(sets, {{}, {}, {45.3, 45.9}}, 0, 120, -1);
  CHECK(film.size() == 2 && Is(film[1], 45.9, 2, ChangedBy::Cut));
  film = ClothesChanges(sets, {{45.1}, {}, {}}, 0, 120, -1);
  CHECK(film.size() == 2 && Is(film[1], 45.1, 2, ChangedBy::Leap));
  film = ClothesChanges(sets, {{45.0}, {}, {}}, 0, 120, -1);
  CHECK(film.size() == 2 && Is(film[1], 46.4, 2, ChangedBy::Read));
}

void WhichSetsTheFilmHas() {
  const std::vector<SeenPiece> masked = {kTee, kJeans, kBoots, kMask}, vest = {kTee, kJeans, kBoots, kVest}, both = {kTee, kJeans, kBoots, kMask, kVest};
  // On, off and on again: two sets, three spells.
  std::vector<ClothesTime> film = ClothesChanges({{0, kStreet, 0, 9.5}, {10, kBed, 0, 19.5}, {20, kStreet, 0, 29.5}}, {}, 0, 30, -1);
  CHECK(film.size() == 3 && Is(film[0], 0, 0, ChangedBy::Start) && Is(film[1], 10, 1, ChangedBy::Read) && Is(film[2], 20, 0, ChangedBy::Read));
  // For two seconds in all it goes, and what is on both sides of it is one.
  CHECK(ClothesChanges({{0, kStreet, 0, 9.5}, {10, kBed, 0, 11.5}, {12, kStreet, 0, 29.5}}, {}, 0, 30, -1).size() == 1);
  CHECK(ClothesChanges({{0, kStreet, 0, 9.5}, {10, kBed, 0, 11}, {11.5, kStreet, 0, 19}, {20, kBed, 0, 29.5}}, {}, 0, 21, -1).size() == 1);
  CHECK(ClothesChanges({{0, kStreet, 0, 9.5}, {10, kBed, 0, 11}, {11.5, kStreet, 0, 19}, {20, kBed, 0, 29.5}}, {}, 0, 22, -1).size() == 4);
  // Nothing worn for longer: they stay.
  film = ClothesChanges({{0, kStreet, 0, 1}, {1.5, kBed, 0, 2.5}}, {}, 0, 3, -1);
  CHECK(film.size() == 2 && Is(film[1], 1.5, 1, ChangedBy::Read));
  // Five sets stay five: a robbery has that many, the street clothes, the suit, both with the mask, and what they flee in.
  std::vector<ClothesSet> many = {{0, kStreet, 0, 9}, {10, masked, 0, 13}, {14, kBed, 0, 39}, {40, both, 0, 59}, {60, vest, 0, 64}};
  std::vector<int> shown;
  film = ClothesChanges(many, {}, 0, 65, -1, &shown);
  CHECK(shown == (std::vector<int>{0, 1, 2, 3, 4}) && film.size() == 5);
  // Eight are six: the one worn shortest is taken for the one most like it.
  const std::vector<SeenPiece> robe = {{0x801, kPack}, {0x802, kPack}}, suit = {{0x901, kPack}, {0x902, kPack}}, swim = {{0xA01, kPack}, {0xA02, kPack}};
  many.push_back({65, robe, 0, 79});
  many.push_back({80, suit, 0, 99});
  many.push_back({100, swim, 0, 119});
  film = ClothesChanges(many, {}, 0, 120, -1, &shown);
  // The mask alone is the street clothes with one piece more, and the vest alone those too.
  CHECK(shown == (std::vector<int>{0, 0, 2, 3, 0, 5, 6, 7}));
  CHECK(film.size() == 7 && Is(film[0], 0, 0, ChangedBy::Start) && Is(film[1], 14, 2, ChangedBy::Read) && Is(film[2], 40, 3, ChangedBy::Read) &&
        Is(film[3], 60, 0, ChangedBy::Read) && Is(film[6], 100, 7, ChangedBy::Read));
  // One that was not kept is no set: its time is that of the one before it.
  film = ClothesChanges({{0, {}, -1, 1}, {2, kStreet, 0, 9}, {10, {}, -1, 19}, {20, kBed, 0, 29}}, {{15}, {}, {}}, 0, 30, -1, &shown);
  CHECK(film.size() == 2 && Is(film[0], 0, 1, ChangedBy::Start) && Is(film[1], 15, 3, ChangedBy::Leap));
  CHECK(shown == (std::vector<int>{-1, 1, -1, 3}));
  CHECK(ClothesChanges({}, {}, 0, 30, -1).empty() && ClothesChanges({{0, {}, -1, 1}}, {}, 0, 30, -1).empty());
  // One set, whenever it was read: from the start on, and never another.
  film = ClothesChanges({{8, kStreet, 0, 20}}, {{9}, {}, {9}}, 1, 30, -1);
  CHECK(film.size() == 1 && Is(film[0], 1, 0, ChangedBy::Start));
}

void WhereTheFilmBeginsAndEnds() {
  // Changed before the recording's first moment of them: that is what they have on from there.
  std::vector<ClothesTime> film = ClothesChanges({{0, kStreet, 0, 4}, {4.5, kBed, 0, 29}}, {{4.2}, {}, {}}, 4.3, 30, -1);
  CHECK(film.size() == 1 && Is(film[0], 4.3, 1, ChangedBy::Start));
  // Dressed anew after they died, as a lead who comes from the hospital: the film ends their life before it.
  const std::vector<ClothesSet> died = {{0, kStreet, 0, 9.8}, {10, kBed, 0, 19}, {20, kHalf, 0, 60}};
  film = ClothesChanges(died, {}, 0, 60, 19.5);
  CHECK(film.size() == 2 && film[1].set == 1);
  film = ClothesChanges(died, {}, 0, 60, 18);
  CHECK(film.size() == 2 && film[1].set == 1);
  CHECK(ClothesChanges(died, {}, 0, 60, 10).size() == 1 && ClothesChanges(died, {}, 0, 60, 9).size() == 1);
  CHECK(ClothesChanges(died, {{9.9}, {}, {}}, 0, 60, 10).size() == 2);   // they leapt into them before
  CHECK(ClothesChanges(died, {}, 0, 60, -1).size() == 3);
  // Another body of theirs is there still, and is read on in the old clothes: the moment is looked for a second back.
  film = ClothesChanges({{0, kStreet, 0, 60}, {46.4, kBed, 0, 60}}, {{45.62}, {}, {20}}, 0, 60, -1);
  CHECK(film.size() == 2 && Is(film[1], 45.62, 1, ChangedBy::Leap));
  // The same second read twice, as the one played and as one of the others.
  film = ClothesChanges({{0, kStreet, 0, 5}, {0, kStreet, 0, 9}, {10, kBed, 0, 19}, {10, kBed, 0, 19}}, {}, 0, 20, -1);
  CHECK(film.size() == 2 && Is(film[1], 10, 2, ChangedBy::Read));
}

// The game has a second body of the lead there for a moment, a scene's, in other clothes. The one that stayed is read on in what it had
// on, which is no change of its own.
void AnotherBodyThatWasThereForAWhile() {
  std::vector<ClothesSet> sets = {{0, kStreet, 0, 499}, {41, kBed, 0, 41.8}};
  std::vector<double> worn;
  CHECK(ClothesChanges(sets, {{}, {41}, {41}}, 0, 500, -1).size() == 1);
  CHECK(FilmsClothes(sets, {{0, 0}}, 0, 500, &worn) == 0 && std::fabs(worn[0] - 499.2) < 1e-9 && std::fabs(worn[1] - 0.8) < 1e-9);
  sets[1].until = 41;   // read once
  CHECK(ClothesChanges(sets, {}, 0, 500, -1).size() == 1 && FilmsClothes(sets, {{0, 0}}, 0, 500) == 0);
  // For longer: they are in both, and in the first ones again at the first thing that happens after the other's last read.
  sets[1].until = 60;
  std::vector<ClothesTime> film = ClothesChanges(sets, {{}, {41}, {59.9, 60.6, 60.9}}, 0, 500, -1);
  CHECK(film.size() == 3 && Is(film[1], 41, 1, ChangedBy::Anew) && Is(film[2], 60.6, 0, ChangedBy::Cut));
  film = ClothesChanges(sets, {{}, {41}, {59.9, 61.1}}, 0, 500, -1);
  CHECK(film.size() == 3 && Is(film[2], 60, 0, ChangedBy::Read));
  CHECK(FilmsClothes(sets, {{0, 0}}, 0, 500) == 0);
  // The other one is dressed once more meanwhile, and the first one much later.
  film = ClothesChanges({{0, kStreet, 0, 299}, {41, kBed, 0, 49}, {50, kHalf, 0, 60}, {300, kBed, 0, 499}}, {}, 0, 500, -1);
  CHECK(film.size() == 5 && Is(film[2], 50, 2, ChangedBy::Read) && Is(film[3], 60, 0, ChangedBy::Read) && Is(film[4], 300, 1, ChangedBy::Read));
  // An old body that lies there is read on beside the new one, which stays: they are in the new one's.
  film = ClothesChanges({{0, kStreet, 0, 100}, {50, kBed, 0, 300}}, {}, 0, 301, -1);
  CHECK(film.size() == 2 && Is(film[1], 50, 1, ChangedBy::Read));
  film = ClothesChanges({{0, kStreet, 0, 300}, {50, kBed, 0, 299}}, {}, 0, 301, -1);
  CHECK(film.size() == 2);
  // One body changes and is not read for two seconds: nobody goes back to the old one's.
  film = ClothesChanges({{0, kStreet, 0, 100}, {50, kBed, 0, 60}, {62, kHalf, 0, 300}}, {}, 0, 301, -1);
  CHECK(film.size() == 3 && Is(film[2], 62, 2, ChangedBy::Read));
}

// The set of the film where it shows but one is among those it has.
void TheMainSet() {
  const std::vector<ClothesTime> film = {{0, 0}, {10, 2}, {40, 3}, {60, 0}};
  CHECK(MainClothes(film, {0, 0, 2, 3, 0}, 2, 65) == 2);
  CHECK(MainClothes(film, {0, 0, 2, 3, 0}, 4, 65) == 0);        // taken for the first
  CHECK(MainClothes(film, {0, -1, 2, 3, 0}, 1, 65) == 2);       // left out: the one worn longest
  CHECK(MainClothes(film, {0, 1, 2, 3, 0}, 1, 200) == 0);       // changed into after they died
  CHECK(MainClothes({}, {}, 0, 65) == -1);
}

// Where the game put somebody elsewhere, and where they were seen again.
void TheMomentsOfAWay() {
  std::vector<OtherSample> way;
  for (int i = 0; i < 400; ++i) {
    if (i >= 200 && i < 260) continue;   // two seconds nobody sees them
    OtherSample& one = way.emplace_back();
    one.body.seconds = 100 + i / 30.0;
    one.body.place = {i * 0.05f + (i >= 100 ? 40.0f : 0.0f), 1, 2};
  }
  const ClothesMoments moments = MomentsOn(way);
  CHECK(moments.leaps.size() == 1 && std::fabs(moments.leaps[0] - (100 + 99.5 / 30)) < 1e-9);
  CHECK(moments.anew.size() == 1 && std::fabs(moments.anew[0] - (100 + 260 / 30.0)) < 1e-9 && moments.cuts.empty());
  std::vector<PlayedView> views;
  for (int i = 0; i < 90; ++i) {
    PlayedView& view = views.emplace_back();
    view.frame = i / 30.0;
    view.position[0] = i * 0.1f + (i >= 45 ? 12.0f : 0.0f);
  }
  const std::vector<double> cuts = CutsOf(views, 100);
  CHECK(cuts.size() == 1 && std::fabs(cuts[0] - 101.5) < 1e-9);
  CHECK(MomentsOn({}).leaps.empty() && CutsOf({}, 5).empty());
}

}  // namespace

int main() {
  WhatChanged();
  ReadUntilItCanBe();
  TheClothesOfTheTimeTheyWerePlayed();
  ManyChanges();
  ACompanionsClothes();
  TheLookOfTheSet();
  OneSetOrNone();
  ReadSoonAfterACut();
  TheClothesOfTheBedScene();
  WhichSetsTheFilmHas();
  WhereTheFilmBeginsAndEnds();
  AnotherBodyThatWasThereForAWhile();
  TheMainSet();
  TheMomentsOfAWay();
  return test::Finish("clothes_watch_tests");
}
