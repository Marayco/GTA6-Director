#include "core/games_car.h"

#include <cmath>

#include "check.h"

using namespace gta6d;

namespace {

// Fails if the film takes over what a mission has, or one the game said nothing of.
void OnlyWhatNobodyHasIsTheFilms() {
  CHECK(FilmMayHave({true, 0, false}));     // off the street
  CHECK(!FilmMayHave({true, 41, false}));   // a mission's truck
  CHECK(!FilmMayHave({}));                  // no tick came to ask in, or it is gone
  CHECK(!FilmMayHave({false, 0, true}));
  CHECK(FilmMayHave({true, 41, true}));     // the Director's own claim, of the recording before
}

const float kHere[3] = {-1042.1f, 2.1f, 2682.0f}, kFurther[3] = {-1072.8f, 2.1f, 2692.9f}, kNowhere[3] = {NAN, 0, 0};

// Fails if the film brings back a car the person has driven on, or takes its own place for the car's because they sat down in it.
void WhatThePersonDroveOnStaysTheirs() {
  const float settled[3] = {kHere[0] + 0.3f, kHere[1] - 0.2f, kHere[2]};
  CHECK(DrivenOn(CarSince::kPersons, kHere, kFurther));
  CHECK(!DrivenOn(CarSince::kPersons, kHere, settled));
  CHECK(!DrivenOn(CarSince::kFilms, kHere, kFurther) && !DrivenOn(CarSince::kPutOut, kHere, kFurther));   // the film moved it
  CHECK(DrivenOn(CarSince::kPersons, kHere, kNowhere));
}

void TheDriverIsNotLeftBehind() {
  const float beside[3] = {kHere[0] + 1.5f, kHere[1], kHere[2]};
  CHECK(DriverGoesHome(0, CarSince::kPutOut, false, kHere, beside));
  CHECK(DriverGoesHome(2, CarSince::kPutOut, false, kHere, kHere));
  CHECK(!DriverGoesHome(-1, CarSince::kPutOut, false, kHere, kHere));       // on foot as the recording ended
  CHECK(!DriverGoesHome(0, CarSince::kPutOut, false, kHere, kFurther));     // they walked off
  CHECK(!DriverGoesHome(0, CarSince::kPutOut, true, kHere, kHere));         // they sit in another
  CHECK(!DriverGoesHome(0, CarSince::kFilms, false, kHere, kHere) && !DriverGoesHome(0, CarSince::kPersons, false, kHere, kHere));
  CHECK(!DriverGoesHome(0, CarSince::kPutOut, false, kHere, kNowhere));
}

void NothingFallsThroughTheGround() {
  CHECK(WaitsForTheGround(false, false, false, 1000));
  CHECK(WaitsForTheGround(false, false, true, 2) && !WaitsForTheGround(false, false, true, 8));
  CHECK(!WaitsForTheGround(true, false, false, 0) && !WaitsForTheGround(false, true, false, 0));   // the plugin goes: there is no later
}

void NoCarRollsOffByItself() {
  CHECK(GoesOnAtItsSpeed(true, 0, false));
  CHECK(!GoesOnAtItsSpeed(false, 0, false) && !GoesOnAtItsSpeed(true, 5, false) && !GoesOnAtItsSpeed(true, 0, true));
}

// Fails if a car is let go of that a mission has taken since.
void OnlyTheDirectorsClaimIsTakenBack() {
  CHECK(ClaimIsOurs(7, 7) && !ClaimIsOurs(7, 41) && !ClaimIsOurs(7, 0) && !ClaimIsOurs(0, 0));
}

}  // namespace

int main() {
  OnlyWhatNobodyHasIsTheFilms();
  WhatThePersonDroveOnStaysTheirs();
  TheDriverIsNotLeftBehind();
  NothingFallsThroughTheGround();
  NoCarRollsOffByItself();
  OnlyTheDirectorsClaimIsTakenBack();
  return test::Finish("games_car_tests");
}
