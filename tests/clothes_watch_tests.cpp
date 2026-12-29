// What the people of a recording had on, and when (core/clothes_watch.h).

#include "core/clothes_watch.h"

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

}  // namespace

int main() {
  WhatChanged();
  ReadUntilItCanBe();
  TheClothesOfTheTimeTheyWerePlayed();
  ManyChanges();
  ACompanionsClothes();
  TheLookOfTheSet();
  OneSetOrNone();
  return test::Finish("clothes_watch_tests");
}
