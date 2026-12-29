// An actor of a recording who has other clothes on for parts of the film (core/dress_times.h): the right ones at each moment, and the
// same ones with the same moments however the film is edited.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/actor_copy.h"
#include "core/dress_times.h"
#include "core/film.h"
#include "core/first_look.h"
#include "core/take_gun.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr int kFps = 10;
constexpr uint32_t kOwn = 0x601, kNight = 0x702, kSwim = 0x803;   // a piece each of the item's own clothes and of two further sets

Walk Take(int start, float seconds) {
  Walk walk;
  walk.start = start;
  walk.name = "Recording 1";
  walk.take.resize(2);
  walk.take[1].seconds = seconds;
  walk.take[1].place = {seconds, 0, static_cast<float>(start)};   // no two are the same
  return walk;
}
DressSet In(uint32_t piece) {
  DressSet set;
  set.dress = {DressPiece{piece}};
  return set;
}
Item Dressed(const std::vector<DressTime>& at) {
  Item they;
  they.id = 8;
  they.kind = ItemKind::Actor;
  they.marked = they.faced = true;
  they.kit = "player_story000_01";
  they.dress = {DressPiece{kOwn}};
  they.dress_sets = {In(kNight), In(kSwim)};
  they.dress_at = at;
  return they;
}
// On foot up to 100, in a car from there to 300, and on foot up to 500. They change on foot, in the middle of the ride, as they get
// out, and on foot again.
Item Rider() {
  Item they = Dressed({{45.25, 1}, {200.5, 2}, {300, 0}, {420.25, 1}});
  they.walks = {Take(0, 10), Take(300, 20)};
  they.rides = 7;
  they.rides_from = 100;
  they.rides_until = 300;
  return they;
}
// Which clothes they have on, whatever number those have in the film.
uint32_t Wears(const Item& they, double frame) {
  const int set = DressSetAt(they, frame);
  CHECK(set >= 0 && static_cast<size_t>(set) <= they.dress_sets.size());
  const std::vector<DressPiece>& dress = set == 0 ? they.dress : they.dress_sets[static_cast<size_t>(set - 1)].dress;
  return dress.size() == 1 ? dress[0].item : 0;
}
// At every quarter of a frame.
std::vector<uint32_t> AllOf(const Item& they, int from = 0, int until = 700) {
  std::vector<uint32_t> worn;
  for (int quarter = 4 * from; quarter < 4 * until; ++quarter) worn.push_back(Wears(they, quarter / 4.0));
  return worn;
}
bool None(const Item& they) { return they.dress_sets.empty() && they.dress_at.empty(); }

void TheRightOnesAtEachMoment() {
  const Item they = Rider();
  CHECK(Wears(they, 0) == kOwn && Wears(they, 45.2) == kOwn && Wears(they, 45.25) == kNight && Wears(they, 200.4) == kNight);
  CHECK(Wears(they, 200.5) == kSwim && Wears(they, 299.99) == kSwim && Wears(they, 300) == kOwn && Wears(they, 1e6) == kNight);
  const std::vector<uint32_t> forwards = AllOf(they);
  for (int quarter = 4 * 700; quarter-- > 0;) CHECK(Wears(they, quarter / 4.0) == forwards[static_cast<size_t>(quarter)]);
  std::mt19937 random(7);
  for (int i = 0; i < 2000; ++i) {
    const size_t quarter = random() % forwards.size();
    CHECK(Wears(they, static_cast<double>(quarter) / 4) == forwards[quarter]);
  }
  Item never;
  never.dress = {DressPiece{kOwn}};
  CHECK(DressSetAt(never, 0) == 0 && DressSetAt(never, 1000) == 0 && DressTimesOf(never).empty());
}

void WhatTheFilmHasNoUseForGoes() {
  // Twice the same, a set there is none of, and one more that nobody has on.
  Item they = Dressed({{0, 0}, {10, 1}, {20, 1}, {30, 9}, {40, -1}, {50, 0}});
  const std::vector<uint32_t> was = AllOf(they);
  SettleDress(&they);
  CHECK(they.dress_at.size() == 2 && they.dress_sets.size() == 1 && AllOf(they) == was);
  // Their own are not worn: the ones worn longest are their own then.
  they = Dressed({{0, 1}, {100, 2}, {130, 1}});
  they.dress_sets[0].outfit = they.dress_sets[0].outfit_given = 5;
  const std::vector<uint32_t> two = AllOf(they);
  SettleDress(&they, 200);
  CHECK(they.dress == In(kNight).dress && they.outfit == 5 && they.outfit_given == 5);
  CHECK(they.dress_sets.size() == 1 && they.dress_at.size() == 2 && they.dress_at[0].frame == 100 && AllOf(they) == two);
  // One left.
  they = Dressed({{0, 2}});
  SettleDress(&they);
  CHECK(None(they) && Wears(they, 5) == kSwim);
  they = Dressed({{250, 1}});
  SettleDress(&they, 250);
  CHECK(None(they) && Wears(they, 5) == kOwn);
  they = Rider();
  they.custom = true;
  SettleDress(&they);
  CHECK(None(they) && they.dress == In(kOwn).dress);
}

// All they do is moved in time, by the actor's menu.
void AShiftTakesThemAlong() {
  const Item rider = Rider();
  Item later = rider;
  CHECK(ShiftWithGun(&later, 90, kFps) == 90);
  CHECK(Wears(later, 135) == kOwn && Wears(later, 135.25) == kNight);
  // In the middle of the ride, which keeps to its car's drive.
  CHECK(Wears(later, 200.25) == kNight && Wears(later, 200.5) == kSwim && Wears(later, 389.75) == kSwim && Wears(later, 390) == kOwn);
  CHECK(Wears(later, 510) == kOwn && Wears(later, 510.25) == kNight);
  Item put = rider;
  PutShifted(&put, later);
  CHECK(AllOf(put) == AllOf(later));
  // From the film's start on, or it is a change like any other.
  Item from_the_start = Dressed({{0, 1}, {150, 0}}), first = Dressed({{3, 1}, {150, 0}});
  for (Item* they : {&from_the_start, &first}) they->walks = {Take(20, 10), Take(140, 10)};
  Item moved = from_the_start;
  CHECK(ShiftWithGun(&moved, 40, kFps) == 40 && Wears(moved, 0) == kNight && Wears(moved, 189) == kNight && Wears(moved, 190) == kOwn);
  moved = first;
  CHECK(ShiftWithGun(&moved, -20, kFps) == -20 && Wears(moved, 0) == kNight && Wears(moved, 130) == kOwn);
  // Dragged there and back a frame at a time, past the ride and all, they are what they were.
  for (const Item& one : {rider, from_the_start, first}) {
    for (const int by : {1, -1}) {
      Item drawn = one;
      int went = 0;
      for (int i = 0; i < 350; ++i) went += ShiftWithGun(&drawn, by, kFps);
      for (int i = 0; i < std::abs(went); ++i) ShiftWithGun(&drawn, -by, kFps);
      CHECK(drawn.walks[0].start == one.walks[0].start && AllOf(drawn) == AllOf(one));
    }
  }
}

Item Carried(Item they, std::vector<Walk> now) {
  CarryDress(&they, now, kFps);
  they.walks = std::move(now);
  return they;
}

// One take moved by itself along the timeline, put before another, or taken away.
void ATakeMovedByItself() {
  const Item rider = Rider();
  std::vector<Walk> now = rider.walks;
  now[1].start = 340;
  Item they = Carried(rider, now);
  CHECK(Wears(they, 45) == kOwn && Wears(they, 45.25) == kNight && Wears(they, 200.5) == kSwim);
  CHECK(Wears(they, 339.75) == kSwim && Wears(they, 340) == kOwn && Wears(they, 460) == kOwn && Wears(they, 460.25) == kNight);
  CHECK(AllOf(Carried(they, rider.walks)) == AllOf(rider));
  now.erase(now.begin());
  they = Carried(they, now);
  CHECK(Wears(they, 340) == kOwn && Wears(they, 460.25) == kNight);

  // A part of a frame beside where the take begins it goes with it as well.
  for (const double beside : {-0.4, 0.4}) {
    Item near_it = rider;
    near_it.dress_at[2].frame += beside;
    now = rider.walks;
    now[1].start = 350;
    near_it = Carried(near_it, now);
    CHECK(Wears(near_it, 350 + beside - 0.1) == kSwim && Wears(near_it, 350 + beside + 0.1) == kOwn);
  }

  // The second before the first: each keeps its own clothes.
  Item walker = Dressed({{150, 1}});
  walker.walks = {Take(0, 10), Take(100, 10)};
  now = {walker.walks[1], walker.walks[0]};
  now[0].start = 0;
  now[1].start = 100;
  they = Carried(walker, now);
  CHECK(Wears(they, 49.75) == kOwn && Wears(they, 50) == kNight && Wears(they, 99.75) == kNight && Wears(they, 100) == kOwn && Wears(they, 199) == kOwn);
  CHECK(AllOf(Carried(they, walker.walks)) == AllOf(walker));

  // Over a change where they do nothing: it was not in that take, and is not.
  Item idle = Dressed({{150, 1}, {450, 0}});
  idle.walks = {Take(0, 10), Take(300, 10), Take(500, 10)};
  now = idle.walks;
  now[1].start = 120;
  they = Carried(idle, now);
  CHECK(Wears(they, 119.75) == kOwn && Wears(they, 120) == kNight && Wears(they, 449) == kNight && Wears(they, 450) == kOwn);

  // Nothing of it for who has one set.
  Item one = rider;
  ForgetDress(&one);
  CHECK(None(Carried(one, now)));
}

void AFilmIsCut() {
  const Item rider = Rider();
  const std::vector<uint32_t> was = AllOf(rider);
  const std::pair<int, int> cuts[] = {{0, 700}, {0, 400}, {30, 600}, {46, 700}, {100, 400}, {50, 250}, {150, 320}, {200, 201}, {300, 500}};
  for (const auto& [first, end] : cuts) {
    Item they = rider;
    TrimDress(&they, first, end);
    CHECK(AllOf(they, 0, end - first) == std::vector<uint32_t>(was.begin() + 4 * first, was.begin() + 4 * end));
    CHECK(!None(they));
  }
  // Down to one set: the film says nothing of a change any more.
  const std::pair<std::pair<int, int>, uint32_t> single[] = {{{0, 45}, kOwn}, {{46, 200}, kNight}, {{210, 300}, kSwim}, {{300, 420}, kOwn}, {{430, 700}, kNight}};
  for (const auto& [cut, worn] : single) {
    Item they = rider;
    TrimDress(&they, cut.first, cut.second);
    CHECK(None(they) && Wears(they, 0) == worn && Wears(they, 1000) == worn);
  }
}

void AtAnotherRate() {
  const Item rider = Rider();
  Item they = rider;
  ToFrameRate(&they, 30, 60);
  CHECK(they.dress_at[0].frame == 90.5 && they.dress_at[1].frame == 401 && they.dress_at[2].frame == 600 && they.walks[1].start == 600);
  ToFrameRate(&they, 60, 30);
  CHECK(AllOf(they) == AllOf(rider));
}

// A take recorded for them in the middle of the film: one set all through it, and then what there was.
void ATakeOverAChange() {
  Item idle = Dressed({{200, 1}, {450, 0}});
  idle.walks = {Take(0, 10), Take(400, 10)};
  const auto with = [](Item they, const Walk& take) {
    const std::vector<Walk> was = they.walks;
    DressTheTake(&they, was, PlaceTake(&they, take, {}, kFps, MeasuredGaits()), kFps);
    return they;
  };
  Item they = with(idle, Take(150, 10));
  CHECK(they.walks.size() == 3 && they.walks[1].start == 150);
  CHECK(Wears(they, 150) == kOwn && Wears(they, 249.75) == kOwn && Wears(they, 250) == kNight && Wears(they, 449) == kNight && Wears(they, 450) == kOwn);
  // Beside one: nothing changes.
  CHECK(AllOf(with(idle, Take(210, 5))) == AllOf(idle) && AllOf(with(idle, Take(110, 5))) == AllOf(idle));
  // Round two of them: the clothes in between are gone from the film.
  Item twice = Dressed({{200, 1}, {230, 2}, {450, 0}});
  twice.walks = idle.walks;
  they = with(twice, Take(150, 10));
  CHECK(Wears(they, 249.75) == kOwn && Wears(they, 250) == kSwim && Wears(they, 450) == kOwn && they.dress_sets.size() == 1);
  // The take after it is pushed along, and with it what they change into in it.
  they = with(idle, Take(380, 5));
  CHECK(they.walks[2].start == 430 && Wears(they, 380) == kNight && Wears(they, 479.75) == kNight && Wears(they, 480) == kOwn);
  // From the film's start on, over the first change.
  Item bare = Dressed({{0, 2}, {20, 0}});
  they = with(bare, Take(0, 5));
  CHECK(Wears(they, 0) == kSwim && Wears(they, 49.75) == kSwim && Wears(they, 50) == kOwn);
}

// The game's look for one of the sets, or what sticks out of it, is found while the film is on: it is written to that set in every
// step of undo, where it may have another number.
void OnlyTheSetThatIsMeant() {
  Item now = Rider();
  Item before = now;
  std::swap(before.dress_sets[0], before.dress_sets[1]);
  int asked = 0;
  for (Item* they : {&now, &before}) {
    EachDress(they, [&](Item* one) {
      ++asked;
      CHECK(one->id == 8 && one->kit == "player_story000_01" && one->kind == ItemKind::Actor && !one->custom);
      if (one->dress != In(kSwim).dress) return;
      one->undress = {77};
      GiveLook(one, 4);
    });
  }
  CHECK(asked == 6 && now.undress.empty() && now.outfit == 0 && before.undress.empty());
  CHECK(now.dress_sets[0].undress.empty() && now.dress_sets[1].undress == std::vector<uint32_t>{77} && now.dress_sets[1].outfit == 4 &&
        now.dress_sets[1].outfit_given == 4 && now.dress_sets[1].dress == In(kSwim).dress);
  CHECK(before.dress_sets[1].undress.empty() && before.dress_sets[0].undress == std::vector<uint32_t>{77} && before.dress_sets[1].outfit == 0);
}

void ARecordingBringsThem() {
  std::vector<DressSet> sets = {In(kNight), In(kSwim)};
  sets[1].outfit = 9;
  const std::vector<DressTime> times = {{0.2, 1}, {45.62, 0}, {60, 2}};
  Item they = Dressed({{10, 1}, {20, 2}});
  GiveLook(&they, 5);
  WearChanges(&they, sets, times, 60, 0.25);
  CHECK(they.dress_at.size() == 3 && they.dress_at[0].frame == 0 && they.dress_at[0].set == 1 && std::fabs(they.dress_at[1].frame - 2737.2) < 1e-6 &&
        they.dress_at[1].set == 0 && they.dress_at[2].frame == 3600);
  // The look each was read with, or the one the actor has.
  CHECK(they.dress_sets[0].outfit == 5 && they.dress_sets[0].outfit_given == 5 && they.dress_sets[1].outfit == 9 && they.dress_sets[1].outfit_given == 9);
  // One somebody chose is under them all.
  they.outfit = 7;
  WearChanges(&they, sets, times, 60, 0.25);
  CHECK(they.dress_sets[0].outfit == 7 && they.dress_sets[0].outfit_given == 5 && they.dress_sets[1].outfit == 7);
  // Recorded again without a change: those of before are gone.
  WearChanges(&they, {}, {}, 60, 0.25);
  CHECK(None(they) && they.dress == In(kOwn).dress);
  they.custom = true;
  WearChanges(&they, sets, times, 60, 0.25);
  CHECK(None(they));
}

}  // namespace

int main() {
  TheRightOnesAtEachMoment();
  WhatTheFilmHasNoUseForGoes();
  AShiftTakesThemAlong();
  ATakeMovedByItself();
  AFilmIsCut();
  AtAnotherRate();
  ATakeOverAChange();
  OnlyTheSetThatIsMeant();
  ARecordingBringsThem();
  return test::Finish("dress_times_tests");
}
