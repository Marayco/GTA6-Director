#include "core/city_back.h"

#include "check.h"

using namespace gta6d;

namespace {

SolidBox Car(float x, float y, float z, float heading = 0) {
  SolidBox box;
  box.ground[0] = x;
  box.ground[1] = y;
  box.ground[2] = z;
  box.heading = heading;
  box.size = {4.6f, 1.9f};
  return box;
}
SolidBox Person(float x, float z) {
  SolidBox box = Car(x, 0, z);
  box.size = {kPersonAcross, kPersonAcross};
  return box;
}

void SomethingStandsThere() {
  const SolidBox mine = Car(0, 0, 0);
  CHECK(PlaceIsFree(mine, {}));
  CHECK(!PlaceIsFree(mine, {Car(0.5f, 0, 1)}));
  CHECK(!PlaceIsFree(mine, {Car(20, 0, 0), Person(0.6f, 1.8f)}));
  CHECK(PlaceIsFree(mine, {Car(2.5f, 0, 0), Car(0, 0, 6), Person(1.6f, 0)}));
  CHECK(!PlaceIsFree(mine, {Car(0, 0, 3.0f, 1.5708f), Car(9, 0, 9)}));   // across its rear
}

// The next floor of a car park, and the cars beside it as the street parks them.
void WhatStandsBesideOrAbove() {
  const SolidBox mine = Car(0, 0, 0);
  CHECK(PlaceIsFree(mine, {Car(0, 3, 0)}));
  CHECK(!PlaceIsFree(mine, {Car(0, 1, 0)}));
  SolidBox beside = Car(1.85f, 0, 0);   // the mirrors' boxes meet
  CHECK(!PlaceIsFree(mine, {beside}));
  beside.clearance = -0.3f;
  CHECK(PlaceIsFree(mine, {beside}));
  beside = Car(1.0f, 0, 0);
  beside.clearance = -0.3f;
  CHECK(!PlaceIsFree(mine, {beside}));
}

// Hidden for a film's vehicle that has its mark there, and back when that is moved or gone.
void ItIsBackWhenTheFilmsVehicleLeaves() {
  const SolidBox mine = Car(0, 0, 0);
  CHECK(InTheWayOf(mine, {Car(0.5f, 0, 0.5f)}));
  CHECK(InTheWayOf(mine, {Car(0, 2.5f, 0)}));     // stood on its roof
  CHECK(InTheWayOf(mine, {Car(2.0f, 0, 0)}));     // touching, about: not back yet
  CHECK(!InTheWayOf(mine, {Car(2.6f, 0, 0), Car(0, 0, 8)}));
  CHECK(!InTheWayOf(mine, {}));                   // deleted, or another film
}

// Fails if a car the game parks where a film's stands is seen in it: 0.37 m apart, and the game says they do not touch.
void WhatStandsInAFilmsVehicleGoes() {
  FilmsFooting films{Car(1739.4f, 3.0f, -234.1f, 0.4f), 0};
  CHECK(StandsInAFilms(Car(1739.7f, 3.0f, -233.9f, 0.45f), films, false));
  CHECK(StandsInAFilms(Car(1739.7f, 3.0f, -233.9f, 0.4f + 3.1416f), films, false));   // the other way round
  CHECK(!StandsInAFilms(Car(1739.7f, 6.0f, -233.9f, 0.4f), films, false));            // the floor above
  films.box = Car(0, 0, 0);
  CHECK(StandsInAFilms(Car(0, 0, 2.8f, 1.5708f), films, false));    // across its rear: the middles are 2.8 m apart
  CHECK(!StandsInAFilms(Car(0, 0, 3.4f, 1.5708f), films, false));
  CHECK(!StandsInAFilms(Car(1.7f, 0, 0), films, false));            // parked beside it, the mirrors' boxes meet
  CHECK(!StandsInAFilms(Car(0, 0, 4.5f), films, false));            // ... and behind it
  SolidBox bike = Car(1.3f, 0, 0.5f);
  bike.size = {2.2f, 0.9f};
  CHECK(!StandsInAFilms(bike, films, false));
  bike.ground[0] = 0.4f;
  CHECK(StandsInAFilms(bike, films, false));
  SolidBox unknown = Car(0, 0, 0);
  unknown.size = {};
  CHECK(!StandsInAFilms(unknown, films, false));
  SolidBox airliner = Car(0, 0, 8);
  airliner.size = {38, 36};
  CHECK(!StandsInAFilms(airliner, films, false));   // a car under its wing
}

// What is run into is pushed ahead and stays in the picture, also once the film is paused there or the drive is over, and so does
// what is flown over; what is driven through does not.
void WhatIsRammedStays() {
  const FilmsFooting films{Car(0, 0, 0), 12};   // on its way, or stopped on it: 12 m from its mark
  CHECK(!StandsInAFilms(Car(0, 0, 4.0f), films, false));
  CHECK(StandsInAFilms(Car(0, 0, 3.0f), films, false));
  CHECK(!StandsInAFilms(Car(0, -1.2f, 0), films, false));
  // It ran into it as it set off: 0.4 m from its mark, 0.6 m in.
  CHECK(!StandsInAFilms(Car(0, 0, 4.0f), {Car(0, 0, 0), 0.4f}, false));
  CHECK(StandsInAFilms(Car(0, 0, 4.0f), {Car(0, 0, 0), 0.02f}, false));
  const FilmsFooting stands{Car(0, 0, 0), 0};
  CHECK(!StandsInAFilms(Car(0, 0, 4.0f), stands, true));   // the traffic runs into one that stands
  CHECK(StandsInAFilms(Car(0, 0, 1.0f), stands, true));
}

// Fails if one that a drive has stand still is passed over while the film plays, or one that is let down on its mark.
void WhichOfTheFilmsAreLookedAt() {
  FilmsVehicleNow now;
  now.there = now.stands = true;
  CHECK(CanBeStoodIn(now));
  now.driven = now.told = true;
  CHECK(CanBeStoodIn(now));
  now.told = false;                  // the person's to drive: what they run into stays
  CHECK(!CanBeStoodIn(now));
  now = {};
  now.there = true;
  CHECK(!CanBeStoodIn(now));         // dragged along a street
  now.stands = now.wrecked = true;
  CHECK(!CanBeStoodIn(now));         // the game's physics have the wreck
  now.driven = now.told = true;
  CHECK(CanBeStoodIn(now));          // led by its rows
  now.out = true;
  CHECK(!CanBeStoodIn(now));
}

// Fails if a parked car that a drive once went through stays away when the drive goes elsewhere, or comes and goes under one that is
// the same.
void ItStaysHiddenForTheSameDrive() {
  FilmsStay was;
  was.tag = 30;
  was.mark[0] = 1739.4f;
  was.known = true;
  was.drive = std::make_shared<int>(1);
  FilmsStay now = was;
  CHECK(IsTheSameStay(was, now));
  now.drive = std::make_shared<int>(1);   // drawn anew
  CHECK(!IsTheSameStay(was, now));
  now.drive = nullptr;                    // taken away
  CHECK(!IsTheSameStay(was, now));
  now.known = false;                      // made again after a blast, not on its drive yet
  CHECK(IsTheSameStay(was, now));
  now.mark[0] += 1;
  CHECK(!IsTheSameStay(was, now));
  now = was;
  now.tag = 31;
  CHECK(!IsTheSameStay(was, now));
  // It stood in one on its mark: whatever drive that has.
  now = was;
  was.drive = nullptr;
  CHECK(IsTheSameStay(was, now));
}

void ItWaitsForItsPlace() {
  CityWait wait;
  wait.free = true;
  CHECK(WhenBack(wait) == CityBack::kWaits);   // it is to be hidden
  wait.due = true;
  CHECK(WhenBack(wait) == CityBack::kHere);
  wait.free = false;
  CHECK(WhenBack(wait) == CityBack::kWaits);
  wait.camera = true;
  wait.waited = 1000;
  CHECK(WhenBack(wait) == CityBack::kWaits && !LastOfTheWait(wait));   // the editor is open: there is time
}

// Fails if a mission's car can be hurt or pushed away after a film, though the mission had seen to it that it cannot.
void AScriptsVehicleIsAsTheScriptHadIt() {
  constexpr uint32_t kWhole = LeftHidden::kVehicle | LeftHidden::kHeld;
  const ThereAgain streets = HowItIsBack(kWhole);
  CHECK(streets.solid && !streets.held && streets.can_be_hurt);
  CHECK(!HowItIsBack(kWhole | LeftHidden::kNotSolid).solid);
  const ThereAgain scripts = HowItIsBack(kWhole | LeftHidden::kScripts);
  CHECK(scripts.solid && !scripts.held && !scripts.can_be_hurt);
  const ThereAgain fixed = HowItIsBack(kWhole | LeftHidden::kScripts | LeftHidden::kFixed | LeftHidden::kNotSolid);
  CHECK(!fixed.solid && fixed.held && !fixed.can_be_hurt);
}

void NothingRollsOffWithNobodyAtItsWheel() {
  CHECK(LeftByItsDriver(true, false));   // a trip took the person along, or they got out
  CHECK(!LeftByItsDriver(true, true) && !LeftByItsDriver(false, false) && !LeftByItsDriver(false, true));
}

// With the camera off nobody is hidden for good, whatever stands there.
void TheWaitEnds() {
  CityWait wait;
  wait.due = true;
  bool nearby = false;
  double back = -1;
  for (double at = 0; at < 200 && back < 0; at += 0.25) {
    wait.waited = at;
    nearby = nearby || WhenBack(wait) == CityBack::kNearby;
    if (nearby && LastOfTheWait(wait)) back = at;
  }
  CHECK(nearby && back >= kWaitsForItsPlace && back <= kWaitsAtMost);
  wait.waited = 0;
  wait.leaving = true;   // the plugin goes: now
  CHECK(WhenBack(wait) == CityBack::kNearby && LastOfTheWait(wait));
  wait.free = true;
  CHECK(WhenBack(wait) == CityBack::kHere);
  wait.camera = true;
  wait.free = false;
  CHECK(WhenBack(wait) == CityBack::kNearby && LastOfTheWait(wait));
}

void ThePlacesCloseByAreClearOfIt() {
  for (const float heading : {0.0f, 0.7f, 2.4f}) {
    const SolidBox from = Car(100, 5, -40, heading);
    const std::vector<SolidBox> places = PlacesNearby(from);
    CHECK(places.size() > 40);
    float last = 0;
    for (const SolidBox& place : places) {
      CHECK(!StandInEachOther(from, place));
      const float away = std::hypot(place.ground[0] - 100, place.ground[2] + 40);
      CHECK(away >= last - 0.001f && away < 45);
      last = away;
    }
  }
}

}  // namespace

int main() {
  SomethingStandsThere();
  WhatStandsBesideOrAbove();
  ItIsBackWhenTheFilmsVehicleLeaves();
  WhatStandsInAFilmsVehicleGoes();
  WhatIsRammedStays();
  WhichOfTheFilmsAreLookedAt();
  ItStaysHiddenForTheSameDrive();
  ItWaitsForItsPlace();
  AScriptsVehicleIsAsTheScriptHadIt();
  NothingRollsOffWithNobodyAtItsWheel();
  TheWaitEnds();
  ThePlacesCloseByAreClearOfIt();
  return test::Finish("city_back_tests");
}
