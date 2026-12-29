#include "core/games_car.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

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

// A second recording in a car the film has: where that ended is its home. Fails if the film's own move of it afterwards is taken for
// the person's driving, or if it goes back to where the first one ended.
void WhereTheyLeftItIsItsHome() {
  GamesCarHome first, last;
  std::copy_n(kFurther, 3, last.at);
  last.seat = 0;
  const GamesCarHome driven = HomeTakenBack(first, CarSince::kPersons, kHere, last);
  CHECK(FarFrom(driven.at, kFurther) < 0.01f && driven.seat == 0);
  std::copy_n(kHere, 3, last.at);
  CHECK(HomeTakenBack(first, CarSince::kPersons, kHere, last).at[0] == first.at[0]);   // they only sat down in it
  std::copy_n(kFurther, 3, last.at);
  CHECK(HomeTakenBack(first, CarSince::kFilms, kHere, last).at[0] == first.at[0]);     // the film moved it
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

// Fails if a car that left a cliff in a jump as the recording ended counts as having no ground for good, or if the land under a
// bridge counts as the bridge.
void TheGroundIsTheOneItHad() {
  CHECK(GroundIsLoaded(0.5f, 0.5f) && GroundIsLoaded(0.5f, 0) && GroundIsLoaded(0.5f, 2));
  CHECK(!GroundIsLoaded(0.5f, -1) && !GroundIsLoaded(40, -1));   // none is loaded
  CHECK(GroundIsLoaded(40, 40) && GroundIsLoaded(40, 12));       // in the air as it was
  CHECK(!GroundIsLoaded(0.5f, 12));
  CHECK(GroundIsLoaded(-1, -1) && GroundIsLoaded(-1, 7));        // there was none to begin with
  CHECK(GroundIsLoaded(kAnyGround, 300) && !GroundIsLoaded(kAnyGround, -1));
}

// The plugin is unloaded or swapped with the film open, the recording's end far from where the film has the car. Fails if car and
// person are put over ground that is not there, with nobody left to wait for it.
void NothingIsSentFarAwayAsThePluginGoes() {
  CHECK(!GoesHome(true, false));
  CHECK(GoesHome(true, true) && GoesHome(false, false) && GoesHome(false, true));
}

void NothingFallsThroughTheGround() {
  for (const bool leaving : {false, true}) {
    for (const bool person : {false, true}) CHECK(WhileOverNothing(true, leaving, person, 1000) == OverNothing::kLetGo);
  }
  CHECK(WhileOverNothing(false, false, false, 1000) == OverNothing::kWaits);
  // With them in it: the game took up to 52 s for a far place, its scripts standing the while.
  double waited = 0;
  for (const double tick : {0.016, 52.0, 0.016, 9.0, 0.016, -1.0}) waited += TickCounts(tick);
  CHECK(waited > 0 && WhileOverNothing(false, false, true, waited) == OverNothing::kWaits);
  CHECK(WhileOverNothing(false, false, true, 29) == OverNothing::kWaits);
  // It never came. Fails if both are let go over nothing.
  CHECK(WhileOverNothing(false, false, true, 30) == OverNothing::kBack);
  CHECK(WhileOverNothing(false, true, true, 0) == OverNothing::kBack && WhileOverNothing(false, true, false, 0) == OverNothing::kBack);
}

void BackFromThereItIsPutOnTheGround() {
  GamesCarHome jump;
  jump.at[1] = 25;
  jump.over = 12;
  jump.turn[0] = 0.6f;
  jump.turn[2] = 2;
  NotInTheAir(&jump);
  CHECK(jump.at[1] > 13 && jump.at[1] < 16 && jump.turn[0] == 0 && jump.turn[2] == 2);
  for (const float over : {0.6f, -1.0f, kAnyGround}) {
    GamesCarHome road;
    road.at[1] = 25;
    road.over = over;
    road.turn[0] = 0.1f;
    NotInTheAir(&road);
    CHECK(road.at[1] == 25 && road.turn[0] == 0.1f);
  }
}

void NoCarRollsOffByItself() {
  CHECK(GoesOnAtItsSpeed(true, 0, false));
  CHECK(!GoesOnAtItsSpeed(false, 0, false) && !GoesOnAtItsSpeed(true, 5, false) && !GoesOnAtItsSpeed(true, 0, true));
}

// Fails if a trip carries a mission's car away from under it.
void ATripLeavesWhatIsOutOfThePicture() {
  CHECK(GoesOnTheTrip(true, false) && !GoesOnTheTrip(true, true) && !GoesOnTheTrip(false, false));
}

// Fails if a car is let go of that a mission has taken since.
void OnlyTheDirectorsClaimIsTakenBack() {
  CHECK(ClaimIsOurs(7, 7) && !ClaimIsOurs(7, 41) && !ClaimIsOurs(7, 0) && !ClaimIsOurs(0, 0));
}

}  // namespace

int main() {
  OnlyWhatNobodyHasIsTheFilms();
  WhatThePersonDroveOnStaysTheirs();
  WhereTheyLeftItIsItsHome();
  TheDriverIsNotLeftBehind();
  TheGroundIsTheOneItHad();
  NothingIsSentFarAwayAsThePluginGoes();
  NothingFallsThroughTheGround();
  BackFromThereItIsPutOnTheGround();
  NoCarRollsOffByItself();
  ATripLeavesWhatIsOutOfThePicture();
  OnlyTheDirectorsClaimIsTakenBack();
  return test::Finish("games_car_tests");
}
