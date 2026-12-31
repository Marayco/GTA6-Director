// An actor of a recording who has other clothes on for parts of the film (core/dress_times.h): the right ones at each moment, and the
// same ones with the same moments however the film is edited.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/actor_copy.h"
#include "core/dress_times.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/first_look.h"
#include "core/ride.h"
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
  SettleDress(&they, 700);
  CHECK(they.dress_at.size() == 2 && they.dress_sets.size() == 1 && AllOf(they) == was);
  // Their own are not worn: the ones worn longest are their own then.
  they = Dressed({{0, 1}, {100, 2}, {130, 1}});
  they.dress_sets[0].outfit = they.dress_sets[0].outfit_given = 5;
  const std::vector<uint32_t> two = AllOf(they);
  SettleDress(&they, 200);
  CHECK(they.dress == In(kNight).dress && they.outfit == 5 && they.outfit_given == 5);
  CHECK(they.dress_sets.size() == 1 && they.dress_at.size() == 2 && they.dress_at[0].frame == 100 && AllOf(they) == two);
  // Longest in the film, and not the last ones, which are on to its end: nor is a change after it thrown away.
  they = Dressed({{0, 1}, {100, 2}, {130, 1}, {190, 2}, {500, 1}});
  const std::vector<uint32_t> at_the_end = AllOf(they);
  SettleDress(&they, 200);
  CHECK(they.dress == In(kNight).dress && they.dress_at.size() == 4 && AllOf(they) == at_the_end);
  they = Dressed({{0, 1}, {190, 2}});
  SettleDress(&they, 200);
  CHECK(they.dress == In(kNight).dress && they.dress_at.size() == 1 && Wears(they, 190) == kSwim);
  // One left.
  they = Dressed({{0, 2}});
  SettleDress(&they, 700);
  CHECK(None(they) && Wears(they, 5) == kSwim);
  they = Dressed({{250, 1}});
  SettleDress(&they, 250, 250);
  CHECK(None(they) && Wears(they, 5) == kOwn);
  they = Rider();
  they.custom = true;
  SettleDress(&they, 700);
  CHECK(None(they) && they.dress == In(kOwn).dress);
}

// All they do is moved in time, by the actor's menu.
void AShiftTakesThemAlong() {
  const Item rider = Rider();
  Item later = rider;
  CHECK(ShiftWithGun(&later, 90, kFps) == 90);
  // The ride keeps to its car's drive, and they are in it in what they were in it, though they change on foot later now.
  CHECK(Wears(later, 99.75) == kOwn && Wears(later, 100) == kNight);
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
    DressTheTake(&they, was, PlaceTake(&they, take, {}, kFps, MeasuredGaits()), kFps, 700);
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
  // Nobody is in their own any more: of the others the ones worn longest are their own, not those the film ends in.
  Item ends = Dressed({{0, 1}, {500, 0}, {900, 1}, {1190, 2}});
  ends.walks = {Take(0, 10), Take(1000, 20)};
  const std::vector<Walk> was = ends.walks;
  DressTheTake(&ends, was, PlaceTake(&ends, Take(499, 45), {}, kFps, MeasuredGaits()), kFps, 1200);
  CHECK(ends.dress == In(kNight).dress && ends.dress_sets.size() == 1 && Wears(ends, 700) == kNight && Wears(ends, 1190) == kSwim);
  // Over a ride, which is seen in place of it: there they are in what they were in there, and after it in the take's.
  const Item rider = Rider();
  they = rider;
  they.walks.erase(they.walks.begin() + 1);
  they = with(they, Take(180, 15));
  CHECK(AllOf(they, 100, 300) == AllOf(rider, 100, 300) && Wears(they, 300) == kNight && Wears(they, 329.75) == kNight && Wears(they, 330) == kOwn);
}

// They change and get into a car. The recorder has the change halfway between the last look at them on foot and the first in the seat.
Item GetsIn(double change, int into, int after) {
  Item they = Dressed({{change, into}});
  if (after != into) they.dress_at.push_back({215, after});
  they.walks = {Take(0, 15.35f), Take(215, 6.15f)};
  they.rides = 7;
  they.rides_from = 154;
  they.rides_until = 215;
  return they;
}

// A ride stays with its car's drive while the walks go elsewhere: what they have on in it stays as well.
void ARideKeepsItsClothes() {
  for (const double change : {152.5, 153.6, 154.0, 154.4, 140.0}) {   // the last: on foot, some time before
    const Item rode = GetsIn(change, 1, 1);
    const std::vector<uint32_t> was = AllOf(rode);
    const std::vector<uint32_t> ride = AllOf(rode, 154, 215);
    CHECK(Wears(rode, 155) == kNight);
    for (const int by : {90, 30, 1}) {
      Item later = rode;
      CHECK(ShiftWithGun(&later, by, kFps) == by && AllOf(later, 154, 215) == ride);
      CHECK(Wears(later, by) == kOwn && Wears(later, 215 + by) == kNight);
      CHECK(by != 90 || Wears(later, 229.75) == kOwn);   // the rest of the first take, out of the car again
      ShiftWithGun(&later, -by, kFps);
      CHECK(AllOf(later) == was);
    }
    // The bar of the take after the ride drawn to the left, over the first take: it is pushed to where that one ends. And back.
    for (const int step : {61, 1}) {
      Item drawn = rode;
      std::vector<Walk> now = rode.walks;
      for (int start = 215 - step; start >= 154; start -= step) {
        now[1].start = start;
        drawn = Carried(drawn, now);
        CHECK(AllOf(drawn, 154, 215) == ride && Wears(drawn, 216) == kNight);
      }
      for (int start = 154 + step; start <= 215; start += step) {
        now[1].start = start;
        drawn = Carried(drawn, now);
        CHECK(AllOf(drawn, 154, 215) == ride);
      }
      CHECK(AllOf(drawn) == was);
    }
  }
  // They have on something else again once they are out: under the ride nothing is seen of it, and it is there when it comes out.
  const Item other = GetsIn(153.6, 1, 2);
  Item drawn = other;
  std::vector<Walk> now = other.walks;
  for (const int start : {200, 154, 180, 150, 153, 154, 160}) {
    now[1].start = start;
    now[0].start = start < 154 ? 400 : 0;
    drawn = Carried(drawn, now);
    CHECK(AllOf(drawn, 154, 215) == AllOf(other, 154, 215));
    const int end = start + 62;
    CHECK(end <= 215 || (Wears(drawn, 215) == kSwim && Wears(drawn, end - 0.25) == kSwim));
    CHECK(start >= 153 || Wears(drawn, start) == kSwim);
  }
  CHECK(AllOf(Carried(drawn, other.walks)) == AllOf(other));
}

// Before the frame a take begins at, and from the one it ends at on, nothing is in it.
void WhatIsBesideATake() {
  Item idle = Dressed({{201.5, 1}});
  idle.walks = {Take(100, 10), Take(400, 10)};
  std::vector<Walk> now = idle.walks;
  now[0].start = 105;
  Item they = Carried(idle, now);
  CHECK(Wears(they, 201.5) == kOwn && Wears(they, 204.75) == kOwn && Wears(they, 400) == kNight);
  CHECK(AllOf(Carried(they, idle.walks)) == AllOf(idle));
  // One at the very end of a take: the next one is drawn up to there, and away again.
  Item ends = Dressed({{200, 1}, {230, 2}});
  ends.walks = {Take(100, 10), Take(260, 10)};
  now = ends.walks;
  they = ends;
  for (const int start : {240, 200, 201, 200, 220}) {
    now[1].start = start;
    they = Carried(they, now);
    CHECK(Wears(they, 100) == kOwn && Wears(they, 199.75) == kOwn && Wears(they, start) == kSwim && Wears(they, start + 99.75) == kSwim);
  }
  CHECK(AllOf(Carried(they, ends.walks)) == AllOf(ends));
  // And it goes with that take's end.
  now[0].start = 90;
  CHECK(Wears(Carried(ends, now), 190) == kNight && Wears(Carried(ends, now), 189.75) == kOwn);
}

// When a ride itself is moved, with all they do from there on (the bar of its car's drive).
void ARideMovedWithTheRest() {
  const Item rode = GetsIn(153.6, 1, 2);
  Item they = rode;
  they.dress_at.insert(they.dress_at.begin() + 1, {180, 0});
  const Item was = they;
  DressLaterFrom(&they, 154, 100);
  CHECK(Wears(they, 153.75) == kOwn && Wears(they, 253) == kOwn && Wears(they, 254) == kNight && Wears(they, 279) == kNight && Wears(they, 280) == kOwn &&
        Wears(they, 314.75) == kOwn && Wears(they, 315) == kSwim);
  // Earlier, over a change on foot.
  they = was;
  they.dress_at.insert(they.dress_at.begin(), {120, 2});
  DressLaterFrom(&they, 154, -50);
  CHECK(Wears(they, 103.75) == kOwn && Wears(they, 104) == kNight && Wears(they, 129.75) == kNight && Wears(they, 130) == kOwn && Wears(they, 165) == kSwim);
  Item from_the_start = Dressed({{0, 1}, {30, 0}});
  DressLaterFrom(&from_the_start, 1, 20);
  CHECK(Wears(from_the_start, 0) == kNight && Wears(from_the_start, 49) == kNight && Wears(from_the_start, 50) == kOwn);
}

// Any film, its takes moved about at will: each take and each ride stays in its clothes at each quarter of a frame, and with the bars
// where they were everything is as it was.
void HoweverTheTakesAreMoved() {
  std::mt19937 random(11);
  const auto any = [&](int from, int to) { return from + static_cast<int>(random() % static_cast<unsigned>(to - from + 1)); };
  const auto as_long = [](int start, int frames) { return Take(start, (static_cast<float>(frames) - 0.5f) / 10.0f); };
  int wrong_ride = 0, wrong_take = 0, wrong_back = 0, wrong_recorded = 0;
  for (int film = 0; film < 400; ++film) {
    Item they = Dressed({});
    std::vector<int> lengths;
    std::vector<Ride> rides;
    int end = any(0, 1) * any(1, 20);
    for (int part = any(2, 5); part-- > 0;) {
      const int frames = any(12, 60);
      if (any(0, 2) > 0) {
        they.walks.push_back(as_long(end, frames));
        lengths.push_back(frames);
      } else {
        rides.push_back({7, 0, end, end + frames});
      }
      end += frames + (any(0, 1) ? 0 : any(1, 25));
    }
    if (they.walks.empty()) continue;
    if (!rides.empty()) {
      they.rides = 7;
      they.rides_from = rides[0].from;
      they.rides_until = rides[0].until;
      they.later_rides.assign(rides.begin() + 1, rides.end());
    }
    for (int i = any(1, 6), frame = 0; i-- > 0;) {
      they.dress_at.push_back({any(0, 1) ? frame : frame + any(0, 3) / 4.0, any(0, 2)});
      const int next = any(0, 4);   // now and then where something begins or ends
      frame = next == 0 && !rides.empty() ? std::max(frame + 1, rides[0].from) :
              next == 1                   ? std::max(frame + 1, they.walks.back().start) : frame + any(1, end / 3);
    }
    const Item first = they;
    const std::vector<uint32_t> was = AllOf(first);
    const auto worn = [&](double frame) { return was[static_cast<size_t>(frame * 4)]; };
    const auto rides_at = [&](double frame, double before) {
      return std::any_of(rides.begin(), rides.end(), [&](const Ride& ride) { return frame >= ride.from - before && frame < ride.until; });
    };
    const auto keep_theirs = [&](const Item& now) {
      for (const Ride& ride : rides) {
        for (double frame = ride.from; frame < ride.until - 1; frame += 0.25) wrong_ride += Wears(now, frame) != worn(frame);
      }
      for (size_t i = 0; i < first.walks.size(); ++i) {
        const auto same = [&](const Walk& walk) { return walk.take[1].place == first.walks[i].take[1].place; };
        const auto at = std::find_if(now.walks.begin(), now.walks.end(), same);
        for (double frame = 0; frame < lengths[i]; frame += 0.25) {
          // Where a ride is over it, or was about to begin.
          if (rides_at(at->start + frame, 2) || rides_at(first.walks[i].start + frame, 2)) continue;
          wrong_take += Wears(now, at->start + frame) != worn(first.walks[i].start + frame);
        }
      }
    };
    int moved = 0;
    for (int step = any(1, 8); step-- > 0;) {
      if (any(0, 3) == 0) {
        moved += ShiftWithGun(&they, any(-40, 60), kFps);
      } else {
        std::vector<Walk> now = they.walks;
        const size_t which = random() % now.size();
        now[which].start = any(0, end + 100);
        bool room = true;
        for (size_t i = 0; i < now.size(); ++i) {
          room = room && (i == which || now[which].start >= now[i].start + lengths[i] || now[which].start + lengths[which] <= now[i].start);
        }
        if (!room) continue;
        they = Carried(they, now);
      }
      keep_theirs(they);
    }
    std::vector<Walk> back = first.walks;
    for (Walk& walk : back) walk.start += std::max(moved, 0);
    they = Carried(they, back);
    // The film begins where it does: what went before that is moved back from there.
    if (moved > 0) ShiftWithGun(&they, -moved, kFps);
    if (moved >= 0) wrong_back += AllOf(they) != was;

    // A take recorded anywhere over it.
    Item with = first;
    Walk take = as_long(any(0, end), any(10, 80));
    take.take[1].place[0] += 1000;   // no other one is this
    const int index = PlaceTake(&with, take, {}, kFps, MeasuredGaits());
    const int start = with.walks[static_cast<size_t>(index)].start, until = start + static_cast<int>(std::ceil(take.take[1].seconds * kFps));
    DressTheTake(&with, first.walks, index, kFps, end);
    keep_theirs(with);
    for (double frame = start; frame < until; frame += 0.25) {
      if (!rides_at(frame, 2)) wrong_recorded += Wears(with, frame) != worn(start);
    }
  }
  CHECK(wrong_ride == 0);
  CHECK(wrong_take == 0);
  CHECK(wrong_back == 0);
  CHECK(wrong_recorded == 0);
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
  WearChanges(&they, sets, times, 60, 0.25, 70);
  CHECK(they.dress_at.size() == 3 && they.dress_at[0].frame == 0 && they.dress_at[0].set == 1 && std::fabs(they.dress_at[1].frame - 2737.2) < 1e-6 &&
        they.dress_at[1].set == 0 && they.dress_at[2].frame == 3600);
  // The look each was read with, or the one the actor has.
  CHECK(they.dress_sets[0].outfit == 5 && they.dress_sets[0].outfit_given == 5 && they.dress_sets[1].outfit == 9 && they.dress_sets[1].outfit_given == 9);
  // One somebody chose is under them all.
  they.outfit = 7;
  WearChanges(&they, sets, times, 60, 0.25, 70);
  CHECK(they.dress_sets[0].outfit == 7 && they.dress_sets[0].outfit_given == 5 && they.dress_sets[1].outfit == 7);
  // Recorded again without a change: those of before are gone.
  WearChanges(&they, {}, {}, 60, 0.25, 70);
  CHECK(None(they) && they.dress == In(kOwn).dress);
  // The main ones were on in what was cut off before the start: of the rest the ones on longest, not the last ones.
  WearChanges(&they, sets, {{0, 0}, {0, 1}, {60, 2}}, 60, 0.25, 65);
  CHECK(they.dress == In(kNight).dress && they.dress_sets.size() == 1 && they.dress_at.size() == 1 && they.dress_at[0].frame == 3600);
  they = Dressed({});
  they.custom = true;
  WearChanges(&they, sets, times, 60, 0.25, 70);
  CHECK(None(they));
}

// --- the bodies that play them ---

// Which of the parts have the moment.
std::vector<size_t> Seen(const std::vector<CastPart>& parts, double frame) {
  std::vector<size_t> seen;
  for (size_t i = 0; i < parts.size(); ++i) {
    if (parts[i].Has(frame)) seen.push_back(i);
  }
  return seen;
}
std::string TextOf(const Item& item) {
  Film film;
  film.shots.resize(1);
  film.shots[0].items = {item};
  return FilmToText(film);
}
const std::vector<int> kNumbers = {BodyNumber(8, 1), BodyNumber(8, 2)};
// With the car they ride in.
Shot WithACar(const Item& they) {
  Shot shot;
  shot.length = 600;
  shot.items.resize(2);
  shot.items[0].id = 7;
  shot.items[0].kind = ItemKind::Vehicle;
  shot.items[1] = they;
  return shot;
}

// All there is to say of an actor's parts, whoever of them is there.
void OneAtEachMoment(const Item& they, const std::vector<bool>& there) {
  const std::vector<CastPart> parts = CastPartsOf(they, kNumbers, there);
  CHECK(parts.size() == they.dress_sets.size() + 1);
  if (parts.size() != they.dress_sets.size() + 1) return;
  const Shot film = WithACar(they);
  std::vector<Shot> each;
  for (const CastPart& part : parts) each.push_back(WithACar(part.item));
  for (size_t i = 0; i < parts.size(); ++i) {
    CHECK(parts[i].base == 8 && parts[i].set == static_cast<int>(i) && parts[i].item.id == (i == 0 ? 8 : kNumbers[i - 1]) && None(parts[i].item));
    CHECK(parts[i].item.dress == (i == 0 ? they.dress : they.dress_sets[i - 1].dress) && parts[i].item.outfit == (i == 0 ? they.outfit : they.dress_sets[i - 1].outfit));
    CHECK(parts[i].item.seat_body_at == they.seat_body_at && parts[i].item.seat_body.file == they.seat_body.file);
    if (i > 0 && !there[i - 1]) CHECK(parts[i].seen.empty() && RidesOf(parts[i].item).empty() && parts[i].item.gun.shots.empty() && parts[i].item.dies_at < 0);
  }
  int wrong_count = 0, wrong_set = 0, wrong_seat = 0, wrong_door = 0;
  // Found on their seat where the film's own ride does not begin: no door is opened for it.
  const std::vector<Ride> rides_had = RidesOf(they);
  for (const CastPart& part : parts) {
    for (const Ride& ride : RidesOf(part.item)) {
      const bool gets_in = std::any_of(rides_had.begin(), rides_had.end(), [&](const Ride& one) { return one.from == ride.from; });
      wrong_door += !gets_in && !part.BeginsAt(ride.from);
    }
  }
  for (int quarter = -40; quarter < 4 * 700; ++quarter) {
    const double frame = quarter / 4.0;
    const std::vector<size_t> seen = Seen(parts, frame);
    wrong_count += seen.size() != 1;
    if (seen.size() != 1) continue;
    // Their clothes, but for the frame a change is moved by beside a ride.
    const int on = DressSetAt(they, frame);
    const bool changes = DressSetAt(they, frame - 1) != on || DressSetAt(they, frame + 1) != on;
    const size_t wanted = on > 0 && there[static_cast<size_t>(on - 1)] ? static_cast<size_t>(on) : 0;
    wrong_set += frame >= 0 && !changes && seen[0] != wanted;   // no scene is anywhere before its first frame
    // Who has the moment sits where the film has them, and nobody else does.
    Riding of_the_film, of_the_part;
    const int whole = static_cast<int>(std::floor(frame));
    const bool rides = RidesAt(film, they, whole, &of_the_film);
    for (size_t i = 0; i < parts.size(); ++i) {
      const bool his = RidesAt(each[i], parts[i].item, whole, &of_the_part);
      wrong_seat += his != (rides && i == seen[0]) || (his && (of_the_part.vehicle != of_the_film.vehicle || of_the_part.seat != of_the_film.seat));
    }
  }
  CHECK(wrong_count == 0);
  CHECK(wrong_set == 0);
  CHECK(wrong_seat == 0);
  CHECK(wrong_door == 0);
}
void WhoeverIsThere(const Item& they) {
  for (const bool night : {false, true}) {
    for (const bool swim : {false, true}) OneAtEachMoment(they, {night, swim});
  }
}

void OneBodyIsSeen() {
  // Standing, on foot, and in a seat: they change in the middle of a ride, at its edges, and beside them.
  WhoeverIsThere(Dressed({{45.25, 1}, {200.5, 2}, {300.75, 0}}));
  WhoeverIsThere(Dressed({{0, 1}, {100, 2}}));
  WhoeverIsThere(Rider());
  for (const double at : {99.6, 100.0, 100.4, 101.0, 180.0, 180.5, 299.0, 299.6, 300.4, 301.0, 301.5}) {
    Item they = Rider();
    they.seat_body.file = "a.g6m";
    they.seat_body_at = 40;
    they.dress_at = {{45.25, 1}, {at, 2}};
    WhoeverIsThere(they);
    they.dress_at = {{at, 2}, {420, 1}};
    WhoeverIsThere(they);
    // From one seat to another without a frame on foot, and into the first again.
    they.later_rides = {{7, 1, 300, 340}, {7, 0, 341, -1}};
    they.dress_at = {{at, 1}, {at + 40.3, 2}, {470.7, 0}};
    WhoeverIsThere(they);
    they.dress_sets.pop_back();
    they.dress_at = {{at, 1}};
    OneAtEachMoment(they, {true});
    OneAtEachMoment(they, {false});
  }
  // A change of a body there is none of is no end of a ride.
  const Item they = Rider();
  const std::vector<CastPart> parts = CastPartsOf(they, kNumbers, {true, false});
  CHECK(parts.size() == 3 && RidesOf(parts[0].item).size() == 1 && RidesOf(parts[0].item)[0].from == 201 && RidesOf(parts[1].item)[0].until == 201);
  CHECK(parts[0].seen.size() == 2 && parts[0].seen[1].from == 201 && parts[0].seen[1].until == 420.25);
  CHECK(parts[0].BeginsAt(201) && !parts[0].BeginsAt(200) && !parts[1].BeginsAt(100) && !parts[1].BeginsAt(45));
  CHECK(parts[0].Near(43, 0) && parts[0].Near(47, 2) && !parts[0].Near(48, 2) && !parts[0].Near(198, 2) && parts[0].Near(199.5, 2) && !parts[2].Near(250, 1000));
  // A third set in a film from elsewhere has no body, and nor has one without a number.
  Item more = they;
  more.dress_sets.push_back(In(0x904));
  more.dress_at.push_back({500, 3});
  CHECK(CastPartsOf(more, kNumbers, {true, true}).size() == 3 && Seen(CastPartsOf(more, kNumbers, {true, true}), 510) == std::vector<size_t>{0});
  CHECK(CastPartsOf(they, {0, kNumbers[1]}, {true, true}).size() == 2 && Seen(CastPartsOf(they, {0, kNumbers[1]}, {true, true}), 100) == std::vector<size_t>{0});
}

void WhatAPartHas() {
  Item they = Rider();
  they.gun.held = {{0, 0x11}, {250, 0x12}};
  they.gun.aims = {{40, 45, 3}, {46, 60, 3}, {190, 210, 3}, {410, 420, 3}};
  for (const int frame : {45, 46, 150, 200, 201, 299, 300, 420, 421}) they.gun.shots.push_back({frame, 3});
  they.gun.reloads = {10, 46, 201, 420, 421};
  they.dies_at = 480;
  they.killed_by = 3;
  they.hold_right = "phone";
  they.hidden = true;
  const std::vector<CastPart> parts = CastPartsOf(they, kNumbers, {true, true});
  CHECK(parts.size() == 3);
  if (parts.size() != 3) return;
  size_t shots = 0, reloads = 0, deaths = 0;
  for (const CastPart& part : parts) {
    shots += part.item.gun.shots.size();
    reloads += part.item.gun.reloads.size();
    deaths += part.item.dies_at == 480 && part.item.killed_by == 3 && part.Has(480);
    CHECK(part.item.dies_at == 480 || (part.item.dies_at == -1 && part.item.killed_by == 0));
    for (const GunShot& shot : part.item.gun.shots) CHECK(part.Has(shot.frame));
    for (const int frame : part.item.gun.reloads) CHECK(part.Has(frame));
    // All else is the film's.
    Item same = part.item;
    same.id = they.id;
    same.outfit = they.outfit;
    same.outfit_given = they.outfit_given;
    same.dress = they.dress;
    same.undress = they.undress;
    same.dress_parts = they.dress_parts;
    same.dress_sets = they.dress_sets;
    same.dress_at = they.dress_at;
    same.rides = they.rides;
    same.seat = they.seat;
    same.rides_from = they.rides_from;
    same.rides_until = they.rides_until;
    same.later_rides = they.later_rides;
    same.gun.shots = they.gun.shots;
    same.gun.reloads = they.gun.reloads;
    same.gun.aims = they.gun.aims;
    same.dies_at = they.dies_at;
    same.killed_by = they.killed_by;
    CHECK(TextOf(same) == TextOf(they));
  }
  CHECK(shots == they.gun.shots.size() && reloads == they.gun.reloads.size() && deaths == 1);
  // An aim over a change is in both; the frame it ends at is of it.
  CHECK(parts[0].item.gun.aims.size() == 2 && parts[1].item.gun.aims.size() == 2 && parts[2].item.gun.aims.size() == 1 && parts[1].item.gun.aims[0].from == 46);
  // The dead change no more, but one who is dead as the film begins has on what they had.
  they.dies_at = 400;
  CHECK(Seen(CastPartsOf(they, kNumbers, {true, true}), 430) == std::vector<size_t>{0});
  they = Dressed({{0, 1}, {30, 2}});
  they.dies_at = 0;
  const std::vector<CastPart> dead = CastPartsOf(they, kNumbers, {true, true});
  CHECK(dead.size() == 2 && Seen(dead, 0) == std::vector<size_t>{1} && Seen(dead, 50) == std::vector<size_t>{1} && dead[1].item.dies_at == 0 && dead[0].item.dies_at == -1);
}

void WhoHasSuchBodies() {
  const auto all = [](int) { return true; };
  Item never = Dressed({});
  never.dress_sets.clear();
  Item custom = Rider(), perched = Rider();
  custom.custom = true;
  perched.perch = 7;
  for (const Item& one : {never, custom, perched, Dressed({}), Dressed({{40, 9}})}) CHECK(CastPartsOf(one, kNumbers, {true, true}).empty());
  const std::set<int> everyone = {BodyNumber(8, 1), BodyNumber(8, 2), BodyNumber(20, 1), BodyNumber(21, 1), BodyNumber(21, 2)};
  Shot shot = WithACar(never);
  CHECK(CastPartsOf(shot, everyone, all).empty());
  // Those that have a place, and nobody else.
  shot = WithACar(Rider());
  for (int i = 0; i < 3; ++i) {
    Item more = Rider();
    more.id = 20 + i;
    shot.items.push_back(more);
  }
  shot.items[2].dress_sets.pop_back();   // one body more
  shot.items[2].dress_at = {{45, 1}};
  std::vector<int> asked;
  const std::vector<CastPart> parts = CastPartsOf(shot, {BodyNumber(8, 1), BodyNumber(8, 2), BodyNumber(20, 1), BodyNumber(21, 2)}, [&](int number) {
    asked.push_back(number);
    return number != BodyNumber(8, 2);
  });
  std::vector<int> numbers;
  for (const CastPart& part : parts) numbers.push_back(part.item.id);
  CHECK((numbers == std::vector<int>{8, BodyNumber(8, 1), BodyNumber(8, 2), 20, BodyNumber(20, 1), 21, BodyNumber(21, 2)}));
  CHECK(asked.size() == 4 && parts[2].seen.empty() && parts[1].seen.size() == 2);
  // One of the film's has a number these bodies would have: none of it.
  shot.items[0].id = BodyNumber(8, 1);
  CHECK(CastPartsOf(shot, everyone, all).empty() && FurtherBodiesFor(shot, 0, 100, kFurtherOfAFilm, {}).empty());
}

Item InClothes(int id, int sets, std::vector<DressTime> at) {
  Item they = Dressed(std::move(at));
  they.id = id;
  they.dress_sets.resize(static_cast<size_t>(sets));
  for (size_t i = 0; i < they.dress_sets.size(); ++i) they.dress_sets[i].dress = {DressPiece{0x900 + static_cast<uint32_t>(i)}};
  return they;
}

// A bank robbery of twelve minutes with seven people, six of whom have two sets beside their own: the first ones in the film's order took
// all the places there were, and everybody after them had the wrong clothes on for minutes.
void EverybodyInTheirClothes() {
  const auto all = [](int) { return true; };
  Shot shot;
  shot.length = 22000;
  for (int i = 0; i < 7; ++i) shot.items.push_back(i == 6 ? InClothes(16, 0, {}) : InClothes(10 + i, 2, {{i % 2 == 0 ? 0.0 : 760.0, 1}, {8000.0 + 30 * i, 2}, {i < 3 ? 19000.0 : 21000.0, 1}}));
  const auto right = [&](double frame, const std::set<int>& gets) {
    size_t in_theirs = 0;
    const std::vector<CastPart> parts = CastPartsOf(shot, gets, all);
    for (const Item& item : shot.items) {
      size_t seen = 0;
      bool theirs = false;
      for (const CastPart& part : parts) {
        if (part.base != item.id || !part.Has(frame)) continue;
        ++seen;
        theirs = part.set == DressSetAt(item, frame);
      }
      CHECK(seen <= 1);
      if (seen == 0) theirs = DressSetAt(item, frame) == 0;
      in_theirs += theirs ? 1 : 0;
    }
    return in_theirs;
  };
  // With room for all, all have one, whatever the moment.
  const std::set<int> whole = FurtherBodiesFor(shot, 0, 600, kFurtherOfAFilm, {});
  CHECK(whole.size() == 12 && whole == FurtherBodiesFor(shot, 20000, 600, kFurtherOfAFilm, {BodyNumber(10, 1)}));
  for (double frame = 0; frame < shot.length; frame += 97) CHECK(right(frame, whole) == 7);
  // With less, whoever is in the scene has theirs at every moment, and it is there before their turn.
  std::set<int> has;
  int made = 0;
  for (double frame = 0; frame < shot.length; frame += 10) {
    const std::set<int> next = FurtherBodiesFor(shot, frame, 600, kFurtherWithLittle, has);
    CHECK(next.size() <= static_cast<size_t>(kFurtherWithLittle));
    for (const int one : next) made += has.count(one) == 0 ? 1 : 0;
    has = next;
    CHECK(right(frame, has) == 7);
  }
  CHECK(made <= 24);   // twelve would be all of them once: who had to make room comes again for their next turn, and nobody more often
  // One that has a place keeps it until another is worth more: nobody is dressed twice for nothing.
  const std::set<int> later = FurtherBodiesFor(shot, 12000, 600, kFurtherWithLittle, {BodyNumber(12, 1)});
  CHECK(later.count(BodyNumber(12, 1)) == 1);
}

void WhoIsWorthAPlace() {
  Shot shot;
  shot.length = 3000;
  shot.items = {InClothes(10, 1, {{1000, 1}, {1100, 0}}), InClothes(11, 1, {{2000, 1}}), InClothes(12, 2, {{100, 1}, {200, 0}, {2900, 2}})};
  const int a = BodyNumber(10, 1), b = BodyNumber(11, 1), c = BodyNumber(12, 1), d = BodyNumber(12, 2);
  CHECK((FurtherBodiesFor(shot, 0, 50, 4, {}) == std::set<int>{a, b, c, d}));
  CHECK((FurtherBodiesFor(shot, 0, 50, 1, {}) == std::set<int>{b}));          // nothing is near: the one worn longest
  CHECK((FurtherBodiesFor(shot, 0, 150, 1, {}) == std::set<int>{c}));         // soon
  CHECK((FurtherBodiesFor(shot, 150, 1900, 1, {}) == std::set<int>{c}));      // on now goes before soon,
  CHECK((FurtherBodiesFor(shot, 250, 1900, 1, {}) == std::set<int>{a}));      // the sooner before the later
  CHECK((FurtherBodiesFor(shot, 2500, 50, 2, {}) == std::set<int>{b, a}));    // as long as another: the film's order
  CHECK((FurtherBodiesFor(shot, 2500, 50, 2, {d}) == std::set<int>{b, d}));
  CHECK(FurtherBodiesFor(shot, 0, 50, 0, {}).empty());
  shot.items[1].custom = true;   // a C Actor has one body, and so has one fastened to a car
  shot.items[2].perch = 7;
  CHECK((FurtherBodiesFor(shot, 0, 50, 4, {}) == std::set<int>{a}));
  // How many there may be goes by the PC's memory.
  CHECK(FurtherOfAFilm(16ull << 30) == kFurtherWithLittle && FurtherOfAFilm((16ull << 30) - (200ull << 20)) == kFurtherWithLittle);
  CHECK(FurtherOfAFilm((32ull << 30) - (400ull << 20)) == kFurtherOfAFilm && FurtherOfAFilm(0) == kFurtherWithLittle);
}

// An old film has the strap of a bag among somebody's clothes in one set and not in the other (core/gun_strap.h): without it two are one.
void SetsThatAreTheSame() {
  Item they = InClothes(8, 3, {{100, 1}, {200, 2}, {300, 3}, {400, 0}});
  they.dress_sets[1] = {they.outfit, they.outfit_given, they.dress, they.undress, they.dress_parts};
  std::reverse(they.dress_sets[1].dress.begin(), they.dress_sets[1].dress.end());   // the order says nothing
  they.dress_sets[2] = they.dress_sets[0];
  JoinSameDress(&they);
  SettleDress(&they, 600);
  CHECK(they.dress_sets.size() == 1);
  CHECK(they.dress_at.size() == 4 && they.dress_at[0].set == 1 && they.dress_at[1].set == 0 && they.dress_at[2].set == 1 && they.dress_at[3].set == 0);
  they.dress_sets[0] = {they.outfit, they.outfit_given, they.dress, they.undress, they.dress_parts};
  JoinSameDress(&they);
  SettleDress(&they, 600);
  CHECK(they.dress_sets.empty() && they.dress_at.empty());
  // Another look under the same pieces is another set.
  Item look = InClothes(8, 2, {{100, 1}, {200, 2}});
  look.dress_sets[1] = look.dress_sets[0];
  look.dress_sets[1].outfit = look.dress_sets[0].outfit + 1;
  JoinSameDress(&look);
  SettleDress(&look, 600);
  CHECK(look.dress_sets.size() == 2 && look.dress_at.size() == 2);
}

// A film that is held has nobody put anywhere, so it has to be told when another body of somebody is the one in the scene.
void AnotherBodyOfTheirs() {
  const int night = BodyNumber(8, 1), swim = BodyNumber(8, 2);
  const auto same = [](const std::map<int, int>& was, const std::map<int, int>& now) { return !OtherBodies(was, now) && !OtherBodies(now, was); };
  CHECK(same({}, {}) && same({{8, night}}, {{8, night}}) && same({}, {{8, 8}}) && same({{8, swim}, {9, 9}}, {{8, swim}}));
  const auto other = [](const std::map<int, int>& was, const std::map<int, int>& now) { return OtherBodies(was, now) && OtherBodies(now, was); };
  CHECK(other({{8, 8}}, {{8, night}}) && other({{8, night}}, {{8, swim}}) && other({{9, 9}, {8, swim}}, {{9, 9}, {8, night}}));
  CHECK(other({{8, night}}, {}));   // the changes undone, or another outfit chosen for the whole film
}

// The body with a number has on what the film had for that number. Cut, the film may have other clothes for it.
void TheClothesOfANumber() {
  Item they = Dressed({{45, 1}, {200, 2}, {300, 0}});
  they.dress_sets[1].outfit = 4;
  const auto clothes = [](const Item& actor, int set) {
    for (const CastPart& part : CastPartsOf(actor, kNumbers, {true, true})) {
      if (part.set == set) return ClothesOf(part.item);
    }
    return DressSet{};
  };
  const DressSet first = clothes(they, 1), second = clothes(they, 2);
  CHECK(!first.dress.empty() && first.dress[0].item == kNight && second.outfit == 4 && !SameClothes(first, second) && SameClothes(first, clothes(they, 1)));
  Item cut = they;
  TrimDress(&cut, 220, 500);
  SettleDress(&cut, 280);
  CHECK(cut.dress_sets.size() == 1 && !SameClothes(clothes(cut, 1), first) && SameClothes(clothes(cut, 1), second));
  // Each field counts.
  for (int field = 0; field < 5; ++field) {
    DressSet other = second;
    if (field == 0) other.outfit = 5;
    if (field == 1) other.outfit_given = 5;
    if (field == 2) other.dress.push_back(DressPiece{kOwn});
    if (field == 3) other.undress = {kOwn};
    if (field == 4) other.dress_parts = {DressPart{kSwim, 2}};
    CHECK(!SameClothes(other, second) && !SameClothes(second, other));
  }
}

void TheirNumbers() {
  std::vector<int> numbers;
  for (const int item : {1, 2, 3, 4, 8, 4095, (1 << 27) - 2, (1 << 27) - 1}) {
    for (int set = 1; set <= kFurtherOfOne; ++set) numbers.push_back(BodyNumber(item, set));
    CHECK(BodyNumber(item, 0) == 0 && BodyNumber(item, kFurtherOfOne + 1) == 0 && BodyNumber(item, -1) == 0);
  }
  CHECK(std::all_of(numbers.begin(), numbers.end(), [](int number) { return number > 1 << 30; }));
  std::sort(numbers.begin(), numbers.end());
  CHECK(std::adjacent_find(numbers.begin(), numbers.end()) == numbers.end());
  CHECK(kFurtherOfOne == 5 && BodyNumber(1 << 27, 1) == 0 && BodyNumber(0, 1) == 0 && BodyNumber(-3, 1) == 0);
  CHECK(kClothesChange);   // on in this beta alone, for its trial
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
  ARideKeepsItsClothes();
  WhatIsBesideATake();
  ARideMovedWithTheRest();
  HoweverTheTakesAreMoved();
  OnlyTheSetThatIsMeant();
  ARecordingBringsThem();
  OneBodyIsSeen();
  WhatAPartHas();
  WhoHasSuchBodies();
  EverybodyInTheirClothes();
  WhoIsWorthAPlace();
  SetsThatAreTheSame();
  TheirNumbers();
  AnotherBodyOfTheirs();
  TheClothesOfANumber();
  return test::Finish("dress_times_tests");
}
