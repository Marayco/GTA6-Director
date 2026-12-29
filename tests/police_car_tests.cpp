// Which car nobody sits in is of a recording's scene (core/police_car.h).
#include "core/police_car.h"

#include <algorithm>
#include <map>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

EmptyCars Left(size_t left) { return {left, 0}; }

void ACarThePoliceLeft() {
  CHECK(IsPoliceGroup("Police & Law") && IsPoliceGroup("SWAT & Tactical"));
  CHECK(!IsPoliceGroup("Military & Coast Guard") && !IsPoliceGroup("Gangs") && !IsPoliceGroup(""));

  const float car[3] = {100, 5, 200}, by_it[3] = {104, 5, 203}, across[3] = {100, 5, 216}, on_the_roof[3] = {100, 25, 200};
  CHECK(StandsBy(car, by_it) && !StandsBy(car, across) && !StandsBy(car, on_the_roof));

  CHECK(FollowsLeftCar({30, true, true}, Left(0)));
  CHECK(!FollowsLeftCar({30, false, true}, Left(0)));    // a car somebody left running
  CHECK(!FollowsLeftCar({30, true, false}, Left(0)));    // parked, and police walk past; or the game did not say
  CHECK(!FollowsLeftCar({81, true, true}, Left(0)));
  CHECK(FollowsLeftCar({30, true, true}, Left(kMostLeftCars - 1)) && !FollowsLeftCar({30, true, true}, Left(kMostLeftCars)));

  // A parked car nobody drove that is damaged, pushed, or blown up during a take is followed too.
  CHECK(FollowsLeftCar({30, false, false, true}, Left(0)));
  CHECK(!FollowsLeftCar({81, false, false, true}, Left(0)));
  CHECK(!FollowsLeftCar({30, false, false, true}, Left(kMostLeftCars)));
  // One the person drove into has a place however many there are; not one they only drove by when something else stopped them.
  CHECK(FollowsLeftCar({5, false, false, true, true}, Left(kMostLeftCars)) && !FollowsLeftCar({5, false, false, false, true}, Left(0)));
}

// A parked car that is hit is the parked cars' as long as they have room for it. Fails if it is left to them all the same where they may
// have no more, it is too far off for them, or they never watched it: nobody asked for it until it was 4 m from there, and some looks later,
// and never for one that was pushed less far.
void AHitOneIsLeftToTheParked() {
  CHECK(LeftToTheParked(true, true, 40, Left(0)) && LeftToTheParked(true, true, 40, Left(kMostLeftCars - 1)));
  CHECK(!LeftToTheParked(true, true, 40, Left(kMostLeftCars)));
  CHECK(!LeftToTheParked(true, true, 90, Left(0)));
  CHECK(!LeftToTheParked(true, false, 40, Left(0)));
  CHECK(!LeftToTheParked(false, true, 40, Left(0)));   // traffic nobody looks at
}

// Fails if those an aim went over take the places of the one that is hit, or of a police car that was left.
void AnAimTakesNoPlaces() {
  EmptyCars followed;
  size_t vehicles = 3;
  for (int i = 0; i < 40; ++i) {
    if (!FollowsAimedCar(20, followed, vehicles, 24)) continue;
    ++followed.aimed;
    ++vehicles;
  }
  CHECK(followed.aimed == kMostAimedCars);
  CHECK(FollowsLeftCar({30, false, false, true}, followed) && FollowsLeftCar({30, true, true}, followed));
  // They come in only while there is room for a vehicle at all, and near.
  CHECK(!FollowsAimedCar(20, {}, 24, 24) && !FollowsAimedCar(81, {}, 0, 24));
}

ParkedLook Parked(float x, float damage, float dents, bool glass = false, bool wreck = false) {
  ParkedLook look;
  look.at[0] = x;
  look.damage_known = true;
  look.damage = damage;
  look.dents = dents;
  look.glass = glass;
  look.wreck = wreck;
  return look;
}
bool Disturbed(ParkedLook was, const ParkedLook& now) { return ParkedDisturbed(&was, now); }

void WhatHappensToAParkedCar() {
  const ParkedLook was = Parked(10, 0, 0);
  CHECK(!Disturbed(was, Parked(10.1f, 0, 0)) && Disturbed(was, Parked(10.5f, 0, 0)));
  CHECK(Disturbed(was, Parked(10, 0.05f, 0)) && Disturbed(was, Parked(10, 0, 0.05f)) && Disturbed(was, Parked(10, 0, 0, true)));
  CHECK(Disturbed(was, Parked(10, 0, 0, false, true)) && !Disturbed(Parked(10, 0, 0, false, true), Parked(10, 0, 0, false, true)));   // already a wreck
  // Fails if a car the game first said nothing of counts as damaged by the dents it always had.
  ParkedLook first = Parked(10, 0, 0);
  first.damage_known = false;
  ParkedLook silent = first;
  CHECK(!ParkedDisturbed(&first, silent) && !first.damage_known);
  CHECK(!ParkedDisturbed(&first, Parked(10, 0.1f, 0.1f, true)) && first.damage_known);
  CHECK(!ParkedDisturbed(&first, silent) && !ParkedDisturbed(&first, Parked(10, 0.1f, 0.1f, true)));
  CHECK(ParkedDisturbed(&first, Parked(10, 0.1f, 0.2f, true)));
  // Moved or burnt out it is meanwhile all the same.
  first.damage_known = false;
  silent.at[0] = 11;
  CHECK(ParkedDisturbed(&first, silent));
}

// Down a street of parked cars, 12 m apart on one side: the person walks past, each is looked at while it is near.
void TheOnesAheadAreWatched() {
  std::map<int, float> watched;   // by its number: where it is
  for (float person = 0; person < 2000; person += 4) {
    std::vector<int> near_by;
    for (int car = 0; car < 400; ++car) {
      if (std::fabs(static_cast<float>(car) * 6 - person) <= kLeftCarWithin) near_by.push_back(car);
    }
    const auto away = [&](int car) { return std::fabs(static_cast<float>(car) * 6 - person); };
    std::sort(near_by.begin(), near_by.end(), [&](int a, int b) { return away(a) < away(b); });
    for (const int car : near_by) {
      if (watched.count(car)) continue;
      if (watched.size() >= kMostParkedWatched) {
        std::vector<WatchedParked> all;
        std::vector<int> which;
        for (const auto& [one, at] : watched) {
          all.push_back({true, false, std::fabs(at - person)});
          which.push_back(one);
        }
        for (const size_t i : ParkedGivesWay(all, away(car))) watched.erase(which[i]);
      }
      if (watched.size() < kMostParkedWatched) watched[car] = static_cast<float>(car) * 6;
    }
    for (const int car : near_by) CHECK(watched.count(car) == 1);
  }
}

void WhoGivesWay() {
  std::vector<WatchedParked> full(kMostParkedWatched, {true, false, 40});
  CHECK(ParkedGivesWay(full, 40).empty() && ParkedGivesWay(full, 50).empty());   // no nearer one
  full[7].away = 70;
  CHECK(ParkedGivesWay(full, 60) == std::vector<size_t>{7} && ParkedGivesWay(full, 75).empty());
  full[7].away = 95;   // at the edge: only for a nearer one, not because it was not seen for once
  CHECK(ParkedGivesWay(full, 96).empty());
  full[7].away = 101;
  full[20].there = false;
  full[30].followed = true;
  CHECK((ParkedGivesWay(full, 79) == std::vector<size_t>{7, 20, 30}));
}

// Forty parked cars in the order of how far off they are, five metres apart, and an explosion beside one of them that only dents it.
// Fails when it is found out in its turn: a second later, when it burst its tyres long after the blast.
void TheOneBesideABlastIsNext() {
  constexpr size_t kCars = 40;
  for (size_t hit = 0; hit < kCars; ++hit) {
    ParkedTurn turn;
    BlastsBeside blasts;
    for (size_t look = 0; look < hit % 5; ++look) turn.Next(kCars);
    const float at[3] = {static_cast<float>(hit) * 5 + 2, 0, 0};
    CHECK(!blasts.Fresh(10) && !blasts.Beside(at, 10));
    blasts.Add(10, at);
    size_t asked = 0;
    for (size_t rank = 0; rank < kCars; ++rank) {
      const float car[3] = {static_cast<float>(rank) * 5, 0, 0};
      const bool now = turn.Has(rank, kCars) || blasts.Beside(car, 10.03);
      asked += now ? 1 : 0;
      if (rank == hit) CHECK(now);
    }
    CHECK(asked <= 2 * ParkedTurn::kEach);   // not the whole street
    CHECK(blasts.Fresh(10.03) && !blasts.Fresh(10.06));   // one look out of turn
    CHECK(blasts.Beside(at, 10.9) && !blasts.Beside(at, 11.1));   // it may show a little later
    blasts.Fresh(11.1);
    CHECK(!blasts.Beside(at, 10.9));   // nothing is kept of those that are over
  }
}

// Fails if the far ones of more than eight are never looked at.
void EachHasItsTurn() {
  for (const size_t size : {1, 8, 9, 12, 15, 17, 24, 40, 64}) {
    ParkedTurn turn;
    std::vector<int> seen(size, 0);
    const size_t looks = (size + ParkedTurn::kEach - 1) / ParkedTurn::kEach;
    for (size_t look = 0; look < looks; ++look) {
      size_t now = 0;
      for (size_t rank = 0; rank < size; ++rank) {
        if (!turn.Has(rank, size)) continue;
        ++seen[rank];
        ++now;
      }
      CHECK(now == std::min(size, ParkedTurn::kEach));
      turn.Next(size);
    }
    CHECK(*std::min_element(seen.begin(), seen.end()) >= 1);
  }
}

// What creeps in a queue drives; what settles on its springs does not.
void WhatDrives() {
  CHECK(Moves(0.6f) && Moves(30) && !Moves(0.5f) && !Moves(0.1f) && !Moves(0));
}

// A chase that begins in the last minutes of a long recording. Fails if its police are left out with everybody else, or if nothing at
// all ends it.
void AFullRecording() {
  constexpr size_t kMost = 1000;
  CHECK(RoomInTheRecording(999, kMost, false) && RoomInTheRecording(999, kMost, true));
  CHECK(!RoomInTheRecording(1000, kMost, false) && RoomInTheRecording(1000, kMost, true));
  CHECK(RoomInTheRecording(1999, kMost, true) && !RoomInTheRecording(2000, kMost, true));
  // What never came near leaves the second half of it to what does.
  CHECK(RoomForAFarOne(499, kMost) && !RoomForAFarOne(500, kMost) && RoomInTheRecording(500, kMost, false));
}

// Far off nobody sees who sits in the traffic, and each costs as much room as their car. The police are followed: they get out there.
void WhoIsInAFarOne() {
  CHECK(FollowsWhoIsIn(false, false, 0) && FollowsWhoIsIn(false, false, 3) && FollowsWhoIsIn(false, true, 1));
  CHECK(!FollowsWhoIsIn(true, false, 0) && FollowsWhoIsIn(true, true, 0) && !FollowsWhoIsIn(true, true, 1));
}

}  // namespace

int main() {
  WhoIsInAFarOne();
  WhatDrives();
  AFullRecording();
  ACarThePoliceLeft();
  AHitOneIsLeftToTheParked();
  AnAimTakesNoPlaces();
  WhatHappensToAParkedCar();
  TheOnesAheadAreWatched();
  WhoGivesWay();
  TheOneBesideABlastIsNext();
  EachHasItsTurn();
  return test::Finish("police_car_tests");
}
