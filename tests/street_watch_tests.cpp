// Whom of those the game's stores have a recording asks about, and where each was before it was followed (core/street_watch.h).
#include "core/street_watch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

#include "check.h"
#include "core/drive_plan.h"
#include "core/parked_before.h"
#include "core/recorded_scene.h"

using namespace gta6d;

namespace {

using Which = StreetWatch::Which;
constexpr double kLook = 1.0 / 12;   // seconds from one look to the next
constexpr uint64_t kAgain = 60;      // ticks, 5 a look

Placed Car(uint32_t number, float x, float z, bool somebody = false) {
  return {number, {x, 2, z}, std::hypot(x, z), somebody, false};
}

std::vector<uint32_t> Numbers(const std::vector<StreetWatch::Due>& due) {
  std::vector<uint32_t> numbers;
  for (const StreetWatch::Due& one : due) numbers.push_back(one.number);
  return numbers;
}

// Of a street with 300 parked cars, one of which shakes and one of which rolls a hand's breadth, only what drives is asked for: from
// the second look on. Fails when all within reach are asked for.
void OnlyWhatDrives() {
  StreetWatch street;
  std::vector<uint32_t> asked;
  for (int look = 0; look < 24; ++look) {
    std::vector<Placed> all;
    for (uint32_t i = 0; i < 300; ++i) all.push_back(Car(1000 + i, static_cast<float>(i % 60) * 4 - 120, static_cast<float>(i / 60) * 30));
    all[7].at[0] += look % 2 ? 0.1f : 0.0f;
    all[8].at[0] += 0.02f * static_cast<float>(look);
    all.push_back(Car(1, 0, 240 - static_cast<float>(look * kLook) * 12));   // 240 m off, at 12 m/s
    all.push_back(Car(2, 60, static_cast<float>(look * kLook) * 4));         // with nobody at its wheel or somebody: the same
    street.Look(look * kLook, all);
    const std::vector<uint32_t> now = Numbers(street.Whom(Which::Driving, static_cast<uint64_t>(look) * 5, kAgain, {}, 250, 10));
    if (look == 0) CHECK(now.empty());
    if (look == 1) CHECK((now == std::vector<uint32_t>{2, 1}));   // the nearest first
    if (look > 1 && look < 13) CHECK(now.empty());                 // and not again at once
    if (look == 13) CHECK(now.size() == 2);
    CHECK(street.Whom(Which::Occupied, static_cast<uint64_t>(look) * 5, kAgain, {}, 80, 10).empty());
    asked.insert(asked.end(), now.begin(), now.end());
  }
  CHECK(std::all_of(asked.begin(), asked.end(), [](uint32_t number) { return number < 1000; }));
  CHECK(street.told().drove == 2);
}

// No more than there is room for in one look; those it was not the turn of are asked for at the next.
void SoManyALook() {
  StreetWatch street;
  for (int look = 0; look < 2; ++look) {
    std::vector<Placed> all;
    for (uint32_t i = 1; i <= 25; ++i) all.push_back(Car(i, static_cast<float>(i) * 8, static_cast<float>(look)));
    street.Look(look * kLook, all);
  }
  CHECK(Numbers(street.Whom(Which::Driving, 5, kAgain, {}, 250, 10)).size() == 10);
  const std::vector<uint32_t> second = Numbers(street.Whom(Which::Driving, 6, kAgain, {}, 250, 10));
  CHECK(second.size() == 10 && second.front() == 11);
  street.Soon(12);   // there was no more room for a new one in that look
  const std::vector<uint32_t> third = Numbers(street.Whom(Which::Driving, 7, kAgain, {}, 250, 10));
  CHECK(third.size() == 6 && third.front() == 12);
}

// One that waits with somebody at its wheel is asked for when it is near, and not with each look. Who walks by a parked car makes it one
// of those, a lorry's driver is too far from its middle.
void WhoWaitsAtALight() {
  std::vector<Placed> all = {Car(1, 30, 0), Car(2, 50, 0), Car(3, 120, 0), Car(4, 70, 0)};
  const std::vector<Placed> people = {Car(101, 30.4f, 0.3f), Car(102, 120.4f, 0.3f), Car(103, 50, 4.5f), Car(104, 71, -2)};
  SomebodyIn(&all, people, 80);
  CHECK(all[0].somebody && !all[1].somebody && !all[2].somebody && all[3].somebody);
  std::vector<Placed> above = {Car(1, 30, 0)};
  above[0].at[1] += 6;   // on the bridge over them
  SomebodyIn(&above, people, 80);
  CHECK(!above[0].somebody);
  StreetWatch street;
  street.Look(0, all);
  CHECK((Numbers(street.Whom(Which::Occupied, 0, kAgain, {}, 80, 1)) == std::vector<uint32_t>{1}));
  CHECK((Numbers(street.Whom(Which::Occupied, 20, kAgain, {}, 80, 1)) == std::vector<uint32_t>{4}));
  CHECK(street.Whom(Which::Occupied, 40, kAgain, {}, 80, 1).empty());
  CHECK((Numbers(street.Whom(Which::Occupied, 100, kAgain, {}, 80, 1)) == std::vector<uint32_t>{1}));   // asked for longest ago
  CHECK(street.Whom(Which::Driving, 200, kAgain, {}, 250, 10).empty());
  CHECK(street.told().drove == 0);
}

// One that is followed is not asked about any more, by its name; nor the person's own and a trailer.
void NotAskedAgain() {
  StreetWatch street;
  for (int look = 0; look < 2; ++look) {
    street.Look(look * kLook, {Car(1, 20, static_cast<float>(look)), Car(2, 30, static_cast<float>(look)), Car(3, 40, static_cast<float>(look))});
  }
  CHECK(street.Whom(Which::Driving, 5, kAgain, {}, 250, 10).size() == 3);
  street.Named(1, {7, 1});
  street.Named(2, {7, 2});
  street.Never(3);
  const float at_three[3] = {40, 2, 1}, at_two[3] = {30, 2, 1};
  CHECK(!street.DrivesAt(at_three) && street.DrivesAt(at_two));
  // Of the time the person was in it the recording has their own ticks: places among them had its radio off for a moment, again and again.
  CHECK(street.Before(3, kLook, 0).empty() && !street.Before(2, kLook, 0).empty());
  const std::vector<StreetWatch::Due> due = street.Whom(Which::Driving, 100, kAgain, {{7, 1}, {9, 9}}, 250, 10);
  CHECK(due.size() == 1 && due[0].number == 2 && due[0].name == StreetWatch::Name(7, 2) && due[0].drives);
  street.NoRoom(2);
  const StreetWatch::Told told = street.told();
  CHECK(told.drove == 2 && told.followed == 1 && told.no_room == 1);
}

// One that stops drives on for a while, a light is short; one that stands is a parked one again.
void AStop() {
  StreetWatch street;
  double now = 0;
  float at = 0;
  const auto go = [&](double seconds, float speed) {
    for (const double until = now + seconds; now < until; now += kLook) {
      at += speed * static_cast<float>(kLook);
      street.Look(now, {Car(1, 50, at)});
    }
  };
  const auto drives = [&] { return !street.Whom(Which::Driving, 0, 0, {}, 250, 10).empty(); };
  go(2, 8);
  CHECK(drives());
  go(1, 0);
  CHECK(drives());
  go(3, 0);
  CHECK(!drives());
  go(1, 8);
  CHECK(drives());
  CHECK(street.told().drove == 1);
}

// A parked car that is hit is no traffic: what is done for those has it, until it is well away from there. One that drove when it was
// first seen is, though nobody is at its wheel.
void AHitOne() {
  StreetWatch street;
  for (int look = 0; look < 60; ++look) street.Look(look * kLook, {Car(1, 20, 0), Car(2, 30, static_cast<float>(look))});
  const auto hit = [&](uint32_t number) {
    for (const StreetWatch::Due& one : street.Whom(Which::Driving, 0, 0, {}, 250, 10)) {
      if (one.number == number) return one.hit ? 1 : 0;
    }
    return -1;
  };
  CHECK(hit(1) == -1 && hit(2) == 0);
  street.Look(60 * kLook, {Car(1, 20, 0.6f), Car(2, 30, 60)});
  CHECK(hit(1) == 1 && hit(2) == 0);
  const float pushed[3] = {20, 2, 0.6f}, driven[3] = {30, 2, 60};
  CHECK(!street.DrivesAt(pushed) && street.DrivesAt(driven));
  for (int look = 61; look < 70; ++look) street.Look(look * kLook, {Car(1, 20, 0.6f * static_cast<float>(look - 59)), Car(2, 30, static_cast<float>(look))});
  CHECK(hit(1) == 0);
}

// A parked car is hit and slides for thirteen metres. Nobody had room for it until a second and a half later: what was seen of it while
// it stood goes up to the look at which it was still there, and the looks after that have it from there on. Fails if it is said to stand
// there until it is followed: it leaps to where it is by then. One that came down the road to a light did not stand there before.
void AWatchedOneThatWentOff() {
  StreetWatch street;
  double now = 0;
  const auto pushed = [](double seconds) { return 14 * std::min(seconds, 2.0) - 3.5 * std::min(seconds, 2.0) * std::min(seconds, 2.0); };   // metres
  constexpr double kHit = 20.02;
  for (int look = 0; now < kHit + 1.5; ++look) {
    now = look * kLook;
    const float shakes = look > 100 && look < 110 && look % 2 ? 0.1f : 0.0f;   // somebody bumps into it
    const float went = static_cast<float>(pushed(std::max(0.0, now - kHit)));
    const float waits = static_cast<float>(std::min(now, 5.0) * 10 + std::max(0.0, now - kHit) * 5);
    street.Look(now, {Car(1, 100, 50 + shakes + went), Car(2, 60, -waits), Car(3, 30, 0)});
    if (now < kHit) CHECK(street.WentOff(1).gone < 0);
  }
  CHECK(street.WentOff(2).gone < 0 && street.WentOff(3).gone < 0 && street.WentOff(9).gone < 0);
  const StreetWatch::Off off = street.WentOff(1);
  CHECK(off.stood <= kHit && off.stood > kHit - 1.01 * kLook && off.gone > kHit && off.gone < kHit + 1.01 * kLook);
  // Joined as the recorder does it.
  struct At {
    double seconds;
    float z;
  };
  ParkedBefore before;
  before.first_seen = 2;
  before.seen = off.stood;
  std::vector<At> all;
  for (const double seconds : StoodThere(&before, off.gone, true)) all.push_back({seconds, 50});
  for (const WasThere& was : street.Before(1, now, 0)) {
    if (was.seconds > all.back().seconds) all.push_back({was.seconds, was.at[2]});
  }
  all.push_back({now, 50 + static_cast<float>(pushed(now - kHit))});
  float fastest = 0;
  double gap = 0;
  for (size_t i = 1; i < all.size(); ++i) {
    gap = std::max(gap, all[i].seconds - all[i - 1].seconds);
    fastest = std::max(fastest, (all[i].z - all[i - 1].z) / static_cast<float>(all[i].seconds - all[i - 1].seconds));
  }
  CHECK(all.front().seconds == 2 && gap <= kPlaceEvery + 1e-6 && gap < kOtherMostGap);
  CHECK(all.back().z > 62 && fastest < 16);
}

float Between(float a, float b) { return std::fabs(std::remainder(a - b, 6.28318531f)); }

// What the looks had of it before it is followed goes in front of its samples: it stood at a light for 40 s and went off, and then
// begins where it stood, from when it was first seen on, without a gap that would end its drive. Fails when it begins where it is
// followed, in the middle of the road.
void WhereItWasBefore() {
  StreetWatch street;
  int look = 0;
  for (; look < 480; ++look) street.Look(look * kLook, {Car(1, 100, 50)});
  float z = 50;
  for (; look < 486; ++look) street.Look(look * kLook, {Car(1, 100, z -= 0.5f)});
  const double now = (look - 1) * kLook;
  const float heading = 0;   // toward -z
  const std::vector<WasThere> was = street.Before(1, now, heading);
  CHECK(was.size() > 80 && was.front().seconds == 0.0 && was.front().at[2] == 50.0f && was.front().stands);
  if (was.empty()) return;
  CHECK(!was.back().stands && std::fabs(was.back().at[2] - 47.5f) < 0.01f);
  bool in_order = true, no_gap = now - was.back().seconds < kOtherMostGap, faces = true;
  for (size_t i = 0; i < was.size(); ++i) {
    if (i > 0) {
      in_order = in_order && was[i].seconds > was[i - 1].seconds;
      no_gap = no_gap && was[i].seconds - was[i - 1].seconds < kOtherMostGap;
    }
    faces = faces && Between(was[i].heading, heading) < 0.01f;
  }
  CHECK(in_order && no_gap && faces && was.back().seconds < now);
  const float at[3] = {100, 2, z};
  CHECK(street.At(at) == 1);
  const float elsewhere[3] = {100, 2, z + 1};
  CHECK(street.At(elsewhere) == 0);
  CHECK(street.Before(2, now, 0).empty());
  // First seen at this look: there is nothing before it.
  street.Look(now + kLook, {Car(1, 100, z), Car(3, 10, 10)});
  CHECK(street.Before(3, now + kLook, 0).empty());
}

// One that waited for room for eight seconds, or had given its place away, begins where it was first seen; one that waited for longer some
// eight seconds back at least, and the log has it as one that comes late. Fails when no more than three seconds are kept.
void WhereItWaitedForRoom() {
  for (const double waited : {8.0, 20.0}) {
    StreetWatch street;
    double now = 0;
    float z = 245;
    for (; now < waited; now += kLook) {
      z = 245 - static_cast<float>(now) * 10;
      street.Look(now, {Car(1, 0, z)});
    }
    now -= kLook;
    const std::vector<WasThere> was = street.Before(1, now, 0);
    CHECK(!was.empty());
    if (was.empty()) continue;
    if (waited > 10) CHECK(was.front().seconds > 0 && now - was.front().seconds > 7.5);
    else CHECK(was.front().seconds == 0 && was.front().away == 245.0f);
    street.Follows(1, was.front().away);
    street.Look(now + kLook, {Car(1, 0, z)});
    const StreetWatch::Told told = street.told();
    CHECK(told.followed == 1 && told.late == (waited > 10 ? 1u : 0u) && told.farthest == was.front().away);
  }
}

// The way it faced is the way it went: round a bend, and the other way when it goes backwards.
void TheWayItFaced() {
  constexpr float kRadius = 30;
  for (const bool backwards : {false, true}) {
    StreetWatch street;
    float facing = 0;
    double now = 0;
    for (int look = 0; look < 20; ++look) {
      const float turned = static_cast<float>(look) * 0.03f;
      // Round (0, 0) at 11 m/s: the way it goes is across the line from there to it.
      now = look * kLook;
      street.Look(now, {Car(1, kRadius * std::cos(turned), kRadius * std::sin(turned))});
      const float x = -std::sin(turned), z = std::cos(turned);
      facing = backwards ? std::atan2(x, z) : std::atan2(-x, -z);
    }
    const std::vector<WasThere> was = street.Before(1, now, facing);
    CHECK(was.size() == 19);
    bool right = true;
    for (size_t i = 0; i < was.size(); ++i) {
      const float turned = static_cast<float>(i) * 0.03f, x = -std::sin(turned), z = std::cos(turned);
      right = right && Between(was[i].heading, backwards ? std::atan2(x, z) : std::atan2(-x, -z)) < 0.03f;
    }
    CHECK(right);
  }
}

// It backed out of a drive and then went off, and is followed after that: it faced the same way all the time. Fails when the last of its
// way says for all of it whether it goes backwards.
void ItBackedOutAndWentOff() {
  StreetWatch street;
  double now = 0;
  float z = 100;
  const auto go = [&](double seconds, float speed) {
    for (const double until = now + seconds; now < until; now += kLook) {
      z += speed * static_cast<float>(kLook);
      street.Look(now, {Car(1, 30, z)});
    }
  };
  go(1, 0);
  go(1.1, 2.5f);
  go(1.2, -4);   // toward -z
  now -= kLook;
  const std::vector<WasThere> was = street.Before(1, now, 0);
  CHECK(was.size() > 20 && std::all_of(was.begin(), was.end(), [](const WasThere& one) { return Between(one.heading, 0) < 0.01f; }));
}

// A parked car is rammed from the side: where it stood it faced as it does now, and not the way it was pushed. The road it came down
// before that says how it faced there. Fails when the way says it for all of it: it stands across its place from its first picture on.
void APushedOneFacesAsItDid() {
  constexpr float kFaces = 0.05f;
  const auto after = [&](float x_pushed, float z_pushed, bool nobody, double drove = 0) {   // the metres it is pushed in half a second
    StreetWatch street;
    double now = 0;
    const double hit = drove + 30;
    for (int look = 0; now < hit + 0.5; ++look) {
      now = look * kLook;
      const float went = static_cast<float>(std::clamp((now - hit) / 0.5, 0.0, 1.0));
      const float to_come = static_cast<float>(std::max(0.0, drove - now)) * 10;
      street.Look(now, {Car(1, 100 + x_pushed * went, 50 + z_pushed * went + to_come)});
    }
    return street.Before(1, now, kFaces, nobody);
  };
  const auto turned = [&](const std::vector<WasThere>& all) {
    float most = 0;
    for (const WasThere& was : all) most = std::max(most, Between(was.heading, kFaces));
    return most;
  };
  for (const bool nobody : {false, true}) {
    const std::vector<WasThere> was = after(2, 0, nobody);
    CHECK(was.size() > 60 && was.front().stands && turned(was) == 0);
    CHECK(turned(after(-9, 1, nobody)) == 0);         // a good way
    CHECK(turned(after(2, 0, nobody, 4)) < 0.06f);   // it came down the road, toward -z, and stood there
  }
  CHECK(turned(after(1, -2.5f, true)) == 0);   // hit at its back, more from behind than from the side, with nobody in it
  // One that stood at a light and went round the corner faced the other road there, whoever drives it.
  for (const bool nobody : {false, true}) {
    StreetWatch street;
    double now = 0;
    for (int look = 0; look < 480 + 30; ++look) {
      now = look * kLook;
      const float went = static_cast<float>(std::max(0, look - 480)) * 0.6f;   // 5 m toward -z, a quarter of a round of 6 m to its right, and on
      const float turn = std::clamp((went - 5) / 6, 0.0f, 1.5707963f);
      const float on = std::max(0.0f, went - 5 - 6 * 1.5707963f);
      street.Look(now, {Car(1, 100 + 6 * (1 - std::cos(turn)) + on, 50 - std::min(went, 5.0f) - 6 * std::sin(turn))});
    }
    const std::vector<WasThere> was = street.Before(1, now, -1.5707963f, nobody);
    CHECK(was.size() > 80 && was.front().stands && Between(was.front().heading, 0) < 0.03f);
  }
}

// One the game took the people out of stood at a light, and turns as it pulls out: where it stood it faced as the way goes from there, not as
// it does by the time there is room for it. Fails when all that nobody drives counts as pushed as long as it is near: it stands askew for all
// the time before. `ahead`: metres from the axle that follows its nose to the middle of it.
void NobodyDrivesItOut() {
  constexpr float kRound = 6;   // metres
  for (const float straight : {0.0f, 1.0f}) {
    for (const float ahead : {0.0f, 1.4f}) {
      for (const float until : {0.8f, 2.0f, 3.5f}) {
        StreetWatch street;
        double now = 0;
        float went = 0, turn = 0;
        for (int look = 0; went < until; ++look) {
          now = look * kLook;
          const double goes = std::max(0.0, now - 30);
          went = static_cast<float>(1.25 * goes * goes);
          turn = std::max(0.0f, went - straight) / kRound;   // to its right, from toward -z on
          const float x = kRound * (1 - std::cos(turn)) + ahead * std::sin(turn);
          const float z = -std::min(went, straight) - kRound * std::sin(turn) - ahead * std::cos(turn);
          street.Look(now, {Car(1, 100 + x, 50 + z)});
        }
        const std::vector<WasThere> was = street.Before(1, now, -turn, true);
        CHECK(was.size() > 60 && was.front().stands && Between(was.front().heading, 0) < 0.3f);
        CHECK(Between(was.front().heading, 0) <= std::max(Between(street.Before(1, now, -turn).front().heading, 0), 0.17f));   // no worse than one that is driven
      }
    }
  }
}

// A parked car that was watched is rammed at 10 m/s, spins, and is followed 4.8 m on: how it faced where it stood is known, and it turns from
// there to how it faces now over the looks in between. Fails when those have the heading of now, or the way it was pushed: it snaps round
// in one look, and back again as it is followed.
void ASpinningOneTurnsAllTheWay() {
  constexpr double kHit = 20.02;
  for (const float spins : {1.2f, 2.0f, -2.0f}) {   // radians a second
    for (const float stood_at : {0.3f, 3.0f}) {     // and over the half turn
      StreetWatch street;
      double now = 0;
      const auto faced = [&](double seconds) { return stood_at + spins * static_cast<float>(std::max(0.0, seconds - kHit)); };
      const auto pushed = [&](double seconds) { return 100 + 10 * static_cast<float>(std::max(0.0, seconds - kHit)); };
      for (int look = 0; now < kHit + 0.44; ++look) {
        now = look * kLook;
        street.Look(now, {Car(1, pushed(now), 50)});
      }
      const WasRead stood{street.WentOff(1).stood, {100, 2, 50}, {0, 0, stood_at}};
      std::vector<WasThere> places = street.Before(1, now, faced(now), true);
      TurnOnTheWay(&places, stood, {now, {pushed(now), 2, 50}, {0, 0, faced(now)}});
      size_t on_the_way = 0;
      for (const WasThere& was : places) {
        CHECK(Between(was.heading, faced(was.seconds)) < 0.03f);
        on_the_way += was.seconds > kHit ? 1 : 0;
      }
      CHECK(on_the_way == 5);
    }
  }
}
// It lies there for a while before there is room for it: turned by all of it from when on it lies.
void ItLiesTurned() {
  StreetWatch street;
  double now = 0;
  const auto share = [](double seconds) { return static_cast<float>(std::clamp((seconds - 10) / 0.5, 0.0, 1.0)); };
  for (int look = 0; now < 15; ++look) {
    now = look * kLook;
    street.Look(now, {Car(1, 100 + 3 * share(now), 50)});
  }
  std::vector<WasThere> places = street.Before(1, now, 1.5f, true);
  TurnOnTheWay(&places, {street.WentOff(1).stood, {100, 2, 50}, {0, 0, 0}}, {now, {103, 2, 50}, {0, 0, 1.5f}});
  CHECK(places.size() > 30 && places.front().heading == 0 && places.back().heading == 1.5f);
  CHECK(std::all_of(places.begin(), places.end(), [&](const WasThere& was) { return Between(was.heading, 1.5f * share(was.seconds)) < 0.03f; }));
}

// One of the city's that was hidden until its place was free, or was put down beside it, was nowhere before that: something else stood
// there. Nor is it asked for meanwhile. Fails when it has the places it was hidden at.
void NobodySawItThere() {
  StreetWatch street;
  const float hidden_at[3] = {20, 2, 0};
  for (int look = 0; look < 60; ++look) {
    street.Look(look * kLook, {Car(1, 20, 0, true), Car(2, 40, 0, true)});
    street.OutOfSight(hidden_at);
  }
  CHECK((Numbers(street.Whom(Which::Occupied, 0, kAgain, {}, 80, 10)) == std::vector<uint32_t>{2}));
  float z = 3;
  for (int look = 60; look < 72; ++look) street.Look(look * kLook, {Car(1, 20, z += 0.5f, true), Car(2, 40, 0, true)});
  const std::vector<WasThere> was = street.Before(1, 71 * kLook, 0);
  CHECK(was.size() == 11 && was.front().seconds == 60 * kLook && was.front().at[2] == 3.5f);
  CHECK((Numbers(street.Whom(Which::Driving, 5, kAgain, {}, 250, 10)) == std::vector<uint32_t>{1}));
  CHECK(street.Before(2, 71 * kLook, 0).front().seconds == 0);
}

// One the game put elsewhere did not go there.
void PutElsewhereItBeginsThere() {
  StreetWatch street;
  for (int look = 0; look < 10; ++look) street.Look(look * kLook, {Car(1, 100, static_cast<float>(look))});
  for (int look = 10; look < 13; ++look) street.Look(look * kLook, {Car(1, -100, static_cast<float>(look))});
  const std::vector<WasThere> was = street.Before(1, 12 * kLook, 0);
  CHECK(was.size() == 2 && was.front().at[0] == -100.0f);
}

// Where the stores cannot be read nobody is asked for by them, and nothing is taken from the lists: they are as they were.
void NoStore() {
  StreetWatch street;
  const float at[3] = {10, 2, 0};
  CHECK(street.Whom(Which::Driving, 0, kAgain, {}, 250, 10).empty() && !street.DrivesAt(at) && street.At(at) == 0);
  CHECK(street.Before(1, 1, 0).empty() && street.told().drove == 0);
  for (int look = 0; look < 3; ++look) street.Look(look * kLook, {Car(1, 10, static_cast<float>(look))});
  const float there[3] = {10, 2, 2};
  CHECK(street.DrivesAt(there));
  street.Look(3 * kLook, {});   // it can be read no more
  CHECK(street.Whom(Which::Driving, 100, kAgain, {}, 250, 10).empty() && !street.DrivesAt(there) && street.At(there) == 0);
  CHECK(street.told().drove == 1 && street.size() == 0);
}

// An hour of a street: what is kept is what is there, and one that goes round all the time has no more places than another.
void AnHour() {
  StreetWatch street;
  size_t most = 0, places = 0;
  const int looks = static_cast<int>(3600 / kLook);
  for (int look = 0; look < looks; ++look) {
    std::vector<Placed> all;
    for (uint32_t lane = 0; lane < 20; ++lane) {   // a car in each lane, and another number every ten seconds
      const uint32_t passed = static_cast<uint32_t>(look) / 120;
      all.push_back(Car(1000 + passed * 20 + lane, static_cast<float>(lane) * 5, 120 - static_cast<float>(look % 120) * 2));
    }
    const float round = static_cast<float>(look) * 0.02f;
    all.push_back(Car(1, 40 * std::cos(round), 40 * std::sin(round)));
    all.push_back(Car(2, 200, 0));
    street.Look(look * kLook, all);
    most = std::max(most, street.size());
    if (look % 600 == 599) places = std::max(places, street.Before(1, look * kLook, 0).size());
  }
  CHECK(most == 22);
  CHECK(places > 10 && places <= kMostPlaces);
  CHECK(street.told().drove == 20u * 360u + 1);
}

// How far off the followed begin, and not where they were followed or first seen.
void HowFarOff() {
  StreetWatch street;
  for (int look = 0; look < 40; ++look) {
    street.Look(look * kLook, {Car(1, 0, 230 - static_cast<float>(look) * 2), Car(2, 0, -90 + static_cast<float>(look)), Car(3, 0, 150 + static_cast<float>(look))});
    if (look == 30) {
      street.Follows(1, street.Before(1, look * kLook, 0).front().away);
      street.Follows(2, 60);
      street.Follows(2, 10);   // again: it was there from the first time on
      street.NoRoom(3);
    }
  }
  street.Look(40 * kLook, {});
  const StreetWatch::Told told = street.told();
  CHECK(told.drove == 3 && told.followed == 2 && told.no_room == 1 && told.late == 0 && told.nearest == 60.0f && told.farthest == 230.0f);
  street.Clear();
  CHECK(street.told().drove == 0);
}

// Of a crowd the police are asked about before the others, then the nearest.
void ThePoliceFirst() {
  StreetWatch crowd;
  std::vector<Placed> all;
  for (uint32_t i = 1; i <= 40; ++i) all.push_back(Car(i, static_cast<float>(i), 0));
  all[34].police = true;
  crowd.Look(0, all);
  CHECK((Numbers(crowd.Whom(Which::All, 0, kAgain, {}, 80, 3)) == std::vector<uint32_t>{35, 1, 2}));
  CHECK((Numbers(crowd.Whom(Which::All, 5, kAgain, {}, 80, 2)) == std::vector<uint32_t>{3, 4}));
}

constexpr double kApart = 0.08;   // seconds from one look to the next
using Road = std::function<float(float)>;   // how high it is at each of its metres

// A car that faces one way the whole time, down the metres of a road: where it was at the looks before it is followed, tilted. It goes
// from `metre` on at a speed for some seconds, one after the other, and is followed at the last look, turned as `turn` has it.
struct Leg {
  double seconds;
  float speed;   // the way it faces; below 0: backwards
};
struct Driven {
  std::vector<WasThere> was;
  WasRead now;
  float Metre(const float at[3]) const { return (at[0] - 90) * std::sin(now.turn[2]) + at[2] * std::cos(now.turn[2]); }
};
Driven Drive(const Road& road, float metre, const std::vector<Leg>& legs, const float turn[3], double apart = kApart) {
  StreetWatch street;
  Driven out;
  out.now.seconds = -apart;
  std::copy_n(turn, 3, out.now.turn);
  for (const Leg& leg : legs) {
    for (int look = 0, looks = static_cast<int>(leg.seconds / apart); look < looks; ++look) {
      out.now.seconds += apart;
      if (out.now.seconds > 0) metre -= leg.speed * static_cast<float>(apart);
      Placed car = Car(1, 90 + metre * std::sin(turn[2]), metre * std::cos(turn[2]));
      car.at[1] = road(metre);
      street.Look(out.now.seconds, {car});
      std::copy_n(car.at, 3, out.now.at);
    }
  }
  out.was = street.Before(1, out.now.seconds, turn[2]);
  TiltOnTheWay(&out.was, out.now, nullptr);
  return out;
}
constexpr float kFacing[] = {0, 1.5707964f, 2.5f, -0.8f};   // radians: a slope is one whichever way the road goes
// How far its nose is up on that road.
float UpOn(const Road& road, float z) { return std::atan((road(z - 0.5f) - road(z + 0.5f)) / 1.0f); }
// The most its pitch and its lean change from one of its places to the next, the one it is followed from among them.
float MostStep(const Driven& driven) {
  float most = 0;
  for (size_t i = 0; i < driven.was.size(); ++i) {
    const bool last = i + 1 == driven.was.size();
    most = std::max(most, std::fabs((last ? driven.now.turn[0] : driven.was[i + 1].pitch) - driven.was[i].pitch));
    most = std::max(most, std::fabs((last ? driven.now.turn[1] : driven.was[i + 1].lean) - driven.was[i].lean));
  }
  return most;
}

// A car comes over the top of a hill and is followed on its way down: its nose was up on the way up, and level on the top. Fails when it
// has the tilt it is followed with all the way, its nose in the road on the far side.
void OverTheTopOfAHill() {
  const Road hill = [](float z) { return 5 * std::exp(-z * z / 625); };
  const float turn[3] = {UpOn(hill, -30.6f), 0.05f, 0};
  const Driven driven = Drive(hill, 60, {{6.5, 14}}, turn);
  CHECK(driven.was.size() > 70 && std::fabs(driven.now.at[2] + 30) < 1);
  float most = 0, least = 0, off = 0, leans = 0;
  for (const WasThere& was : driven.was) {
    most = std::max(most, was.pitch);
    least = std::min(least, was.pitch);
    if (was.at[2] - driven.now.at[2] < 5.0f) continue;   // eased
    off = std::max(off, std::fabs(was.pitch - UpOn(hill, was.at[2])));
    leans = std::max(leans, std::fabs(was.lean));
  }
  CHECK(most > 0.15f && least < -0.15f && off < 0.02f && leans == 0);
  CHECK(MostStep(driven) < 0.04f);   // the road itself turns by 0.02 from one look to the next
}

// Down a ramp and away on the flat. Where it drops off an edge its nose goes no further down than a vehicle on the ground has it.
void DownARamp() {
  const Road ramp = [](float z) { return std::clamp(z, 0.0f, 30.0f) * 0.2f; };
  const float level[3] = {0, 0, 0};
  for (const float facing : kFacing) {
    const float turn[3] = {0, 0, facing};
    const Driven driven = Drive(ramp, 60, {{8, 11}}, turn);
    int above = 0, on = 0, below = 0;
    for (const WasThere& was : driven.was) {
      const float z = driven.Metre(was.at);
      if (z > 35.5f) above += std::fabs(was.pitch) < 0.005f ? 1 : -1000;
      if (z > 5.5f && z < 24.5f) on += std::fabs(was.pitch + std::atan(0.2f)) < 0.01f ? 1 : -1000;
      if (z < -5.5f) below += std::fabs(was.pitch) < 0.005f ? 1 : -1000;
    }
    CHECK(above > 10 && on > 10 && below > 10);
  }
  const Road edge = [](float z) { return z > 0 ? 6.0f : 0.0f; };
  const Driven fell = Drive(edge, 20, {{4, 11}}, level);
  float least = 0;
  for (const WasThere& was : fell.was) least = std::min(least, was.pitch);
  CHECK(least == -kMostLandPitch);
}

// Backwards up a slope its nose points down it. The sign is the way it faces, not the way it goes.
void BackwardsUpASlope() {
  const Road slope = [](float z) { return std::clamp(z, 0.0f, 20.0f) * 0.15f; };
  for (const float facing : kFacing) {
    const float turn[3] = {0, 0, facing};
    const Driven up = Drive(slope, -5, {{9, -4}}, turn), down = Drive(slope, 30, {{9, 4}}, turn);
    for (const Driven& driven : {up, down}) {
      int on = 0;
      for (const WasThere& was : driven.was) {
        const float z = driven.Metre(was.at);
        if (z > 5.5f && z < 14.5f) on += std::fabs(was.pitch + std::atan(0.15f)) < 0.01f && std::fabs(was.heading - facing) < 0.001f ? 1 : -1000;
      }
      CHECK(on > 20);
    }
  }
}

// It stood on a slope for forty seconds and went off: it is tilted there as the slope is, and does not stir. One that is followed before
// it has gone a metre was tilted the whole time as it is then, its lean with it. Fails when only the time says how near that is: it rolls
// over to its side on the spot.
void AStandOnASlope() {
  const Road slope = [](float z) { return std::clamp(z, 0.0f, 40.0f) * 0.1f; };
  const float level[3] = {0, 0, 0};
  const Driven gone = Drive(slope, 20, {{40, 0}, {6, 7}}, level);
  int stood = 0;
  for (const WasThere& was : gone.was) {
    if (was.at[2] == 20.0f) stood += was.pitch == gone.was.front().pitch && was.lean == 0 && std::fabs(was.pitch + std::atan(0.1f)) < 0.01f ? 1 : -1000;
  }
  CHECK(stood > 75);
  CHECK(MostStep(gone) < 0.03f);
  // On the camber of the road, and its springs give as it goes off.
  const float leans[3] = {-0.11f, 0.06f, 0};
  const Driven just = Drive([&](float z) { return slope(z) + (z < 19.99f ? 0.04f : 0.0f); }, 20, {{40, 0}, {0.4, 2}}, leans);
  CHECK(just.was.size() > 80 && std::fabs(just.now.at[2] - 19.2f) < 0.01f);
  bool steady = true;
  for (const WasThere& was : just.was) steady = steady && std::fabs(was.pitch - leans[0]) < 0.01f && std::fabs(was.lean - leans[1]) < 0.01f;
  CHECK(steady);
}

// The heights of a far car are some centimetres off, another way at each look: it does not nod. Fails when the slope is taken from one
// place to the next.
void ItDoesNotNod() {
  uint32_t dice = 1;
  const Road rough = [&](float z) {
    dice = dice * 1664525u + 1013904223u;
    return std::max(z, 0.0f) * 0.06f + (static_cast<float>(dice >> 16) / 65535.0f - 0.5f) * 0.06f;
  };
  const float level[3] = {0, 0, 0};
  for (const float speed : {5.0f, 8.0f, 14.0f, 30.0f}) {
    const Driven driven = Drive(rough, 8 * speed - 20, {{8, speed}}, level);
    int on = 0;
    float off = 0, nods = 0, before = 0;
    for (const WasThere& was : driven.was) {
      if (was.at[2] < 6) continue;
      if (on++ > 0) nods = std::max(nods, std::fabs(was.pitch - before));
      before = was.pitch;
      off = std::max(off, std::fabs(was.pitch + std::atan(0.06f)));
    }
    CHECK(on > 30 && off < 0.02f && nods < 0.015f);
  }
}

// The game hangs, and at this speed there are twelve metres from one look to the next: the ramp is one all the same. Fails when only
// the places within some metres say how the way rises: it is as level there as where it is followed.
void FarBetweenTheLooks() {
  const Road ramp = [](float z) { return std::clamp(z, 0.0f, 150.0f) * 0.1f; };
  const float level[3] = {0, 0, 0};
  const Driven driven = Drive(ramp, 170, {{8, 30}}, level, 0.4);
  int on = 0;
  for (const WasThere& was : driven.was) {
    if (was.at[2] > 25 && was.at[2] < 125) on += std::fabs(was.pitch + std::atan(0.1f)) < 0.01f ? 1 : -1000;
  }
  CHECK(on >= 7);
}

// At 30 m/s five metres are over in two looks: it takes the time it needs to lean and to rise. Fails when only the metres say how near it is.
void NoJerkAtSpeed() {
  const float turn[3] = {0.08f, 0.1f, 0};
  const Driven driven = Drive([](float) { return 0.0f; }, 150, {{5, 30}}, turn);
  CHECK(driven.was.back().lean > 0.07f && MostStep(driven) < 0.042f);
  const WasThere& before = driven.was[driven.was.size() - 6];   // half a second
  CHECK(before.lean == 0 && std::fabs(before.pitch) < 0.004f);
}

// It goes under a bridge, round the loop and over that bridge, and is followed there on its camber. What is above it says nothing of
// the road under it. Fails when each place within some metres counts, or where it is now is held against the nearest of them.
void OverItsOwnWay() {
  constexpr float kPi = 3.1415927f, kRound = 20, kSpeed = 22;
  const float in = 45, round = 1.5f * kPi * kRound, all = in + round + kRound;   // metres
  StreetWatch street;
  WasRead now;
  for (float went = std::fmod(all, kSpeed * static_cast<float>(kApart)); went < all + 0.1f; went += kSpeed * static_cast<float>(kApart)) {
    Placed car = Car(1, 0, 25 - went);   // toward -z, and to its right
    car.at[1] = 0;
    if (went > in + round) {
      car = Car(1, all - went, 0);
      car.at[1] = 6;
    } else if (went > in) {
      const float turned = (went - in) / kRound;
      car = Car(1, kRound * (1 - std::cos(turned)), -kRound - kRound * std::sin(turned));
      car.at[1] = 6 * (went - in) / round;
    }
    now.seconds += kApart;
    street.Look(now.seconds, {car});
    std::copy_n(car.at, 3, now.at);
  }
  CHECK(std::hypot(now.at[0], now.at[2]) < 0.2f && now.at[1] == 6);
  now.turn[1] = 0.08f;
  now.turn[2] = kPi / 2;
  std::vector<WasThere> places = street.Before(1, now.seconds, now.turn[2]);
  TiltOnTheWay(&places, now, nullptr);
  int under = 0, rising = 0;
  for (const WasThere& was : places) {
    if (was.at[1] == 0 && was.at[2] > -12) under += std::fabs(was.pitch) < 0.001f && was.lean == 0 && std::fabs(was.heading) < 0.001f ? 1 : -1000;
    if (was.at[1] > 0.5f && was.at[1] < 5.5f) rising += std::fabs(was.pitch - std::atan(6 / round)) < 0.005f && was.lean == 0 ? 1 : -1000;
  }
  CHECK(under > 15 && rising > 40);
}

// A motorcycle that gave its place away in a bend and is followed again further on: it comes up out of that lean as it went on, and
// does not stand upright at once. One that stood there in between is as it was read at both ends. Fails when it is only eased into how it
// is now.
void ItGoesOnFromHowItWasLeft() {
  const float turn[3] = {0, -0.1f, 0};
  Driven driven = Drive([](float) { return 0.0f; }, 100, {{8, 14}}, turn);
  const size_t gave = 30;   // its last place that was read
  const WasThere& there = driven.was[gave];
  const WasRead left{there.seconds, {there.at[0], there.at[1], there.at[2]}, {0.05f, 0.4f, 0}};
  TiltOnTheWay(&driven.was, driven.now, &left);
  driven.was.erase(driven.was.begin(), driven.was.begin() + gave + 1);
  CHECK(left.turn[1] - driven.was.front().lean < 0.08f && left.turn[0] - driven.was.front().pitch < 0.01f);
  CHECK(MostStep(driven) < 0.15f);
  CHECK(driven.was[8].lean == 0 && std::fabs(driven.was[8].pitch) < 0.001f && driven.was.back().lean < -0.07f);

  const float leans[3] = {0.03f, 0.05f, 0};
  Driven stood = Drive([](float) { return 0.0f; }, 100, {{10, 0}, {0.4, 2}}, leans);
  const WasRead before{-0.1, {90, 0, 100}, {0.02f, 0.06f, 0}};
  TiltOnTheWay(&stood.was, stood.now, &before);
  CHECK(std::fabs(stood.was.front().lean - 0.06f) < 0.001f && std::fabs(stood.was.back().lean - 0.05f) < 0.001f && MostStep(stood) < 0.002f);
}

// Since when one is there, and whether it came into being then: its place was in reach at the look before, and it was not there.
void SinceWhenItIsThere() {
  const std::vector<std::array<float, 3>> here = {{0, 2, 0}}, far_off = {{500, 2, 0}};
  StreetWatch watch;
  const auto is = [&](uint32_t number, double seconds, bool came) {
    const StreetWatch::Since since = watch.SinceWhen(number);
    return since.seconds == seconds && since.came == came;
  };
  watch.Look(1, {Car(1, 20, 0)}, here);
  CHECK(is(1, 1, false) && is(2, -1, false));   // the first look says nothing of before
  watch.Look(1.1, {Car(1, 20, 0), Car(2, 30, 0), Car(3, 90, 0)}, here);
  CHECK(is(2, 1.1, true) && is(3, 1.1, false));   // what is parked farther off is made as one comes near
  // It left the reach and came back: it is the one it was.
  watch.Look(1.2, {Car(1, 20, 0)}, here);
  watch.Look(1.3, {Car(1, 20, 0), Car(2, 30, 0)}, here);
  CHECK(is(2, 1.1, true));
  // Come round a corner, or set down elsewhere: nobody was near its place before.
  watch.Look(1.4, {Car(4, 510, 0)}, far_off);
  CHECK(is(4, 1.4, false));
  watch.Look(1.5, {Car(4, 510, 0), Car(5, 5, 0)}, {{0, 2, 0}, {500, 2, 0}});   // the picture is there and the person here
  CHECK(is(5, 1.5, false));
  watch.Look(1.6, {Car(6, 5, 5), Car(7, 505, 0)}, here);
  CHECK(is(6, 1.6, true) && is(7, 1.6, true));
  // The store could not be read, or nobody looked for a while.
  watch.Look(1.7, {});
  watch.Look(1.8, {Car(8, 20, 0)}, here);
  CHECK(is(8, 1.8, false));
  watch.Look(4, {Car(9, 20, 0)}, here);
  CHECK(is(9, 4, false));
  watch.Clear();
  CHECK(is(1, -1, false));
  watch.Look(5, {Car(1, 20, 0)}, here);
  CHECK(is(1, 5, false));
}

}  // namespace

int main() {
  SinceWhenItIsThere();
  OnlyWhatDrives();
  SoManyALook();
  WhoWaitsAtALight();
  NotAskedAgain();
  AStop();
  AHitOne();
  AWatchedOneThatWentOff();
  WhereItWasBefore();
  WhereItWaitedForRoom();
  TheWayItFaced();
  ItBackedOutAndWentOff();
  APushedOneFacesAsItDid();
  NobodyDrivesItOut();
  ASpinningOneTurnsAllTheWay();
  ItLiesTurned();
  NobodySawItThere();
  PutElsewhereItBeginsThere();
  NoStore();
  AnHour();
  HowFarOff();
  ThePoliceFirst();
  OverTheTopOfAHill();
  DownARamp();
  BackwardsUpASlope();
  AStandOnASlope();
  ItDoesNotNod();
  FarBetweenTheLooks();
  NoJerkAtSpeed();
  OverItsOwnWay();
  ItGoesOnFromHowItWasLeft();
  return test::Finish("street_watch_tests");
}
