#include "core/city_rule.h"

#include <initializer_list>

#include "check.h"

using namespace gta6d;

namespace {

void OnlyAFilmThatShowsAStreetHidesTheCity() {
  CHECK(HowHeld({}) == CityHeld::kNo);   // a new film
  CHECK(!*HeldBy({}));
  CityWish wish;
  wish.street = true;
  CHECK(HowHeld(wish) == CityHeld::kHidden && *HeldBy(wish));
  wish.film = 1;   // switched on for this film
  CHECK(HowHeld(wish) == CityHeld::kNo);
  wish.film = 0;
  CHECK(HowHeld(wish) == CityHeld::kHidden);
  wish.street = false;   // a film's own choice, without a street
  CHECK(HowHeld(wish) == CityHeld::kHidden);
}

void ThePersonsChoice() {
  CityWish wish;
  wish.setting = true;
  CHECK(HowHeld(wish) == CityHeld::kOut);
  wish.film = 1;
  CHECK(HowHeld(wish) == CityHeld::kNo);
  wish.here = 0;
  CHECK(HowHeld(wish) == CityHeld::kOut);
  wish = {};
  wish.street = true;
  wish.here = 1;
  CHECK(HowHeld(wish) == CityHeld::kNo);
}

void NothingIsTakenOutUnlessItIsCertain() {
  for (uint32_t kind = 0; kind <= 9; ++kind) {
    CHECK(WhatBecomes(CityHeld::kNo, kind, false, true, true) == CityAct::kStays);
    for (const bool scripts : {false, true}) {
      for (const bool free : {false, true}) {
        CHECK(WhatBecomes(CityHeld::kHidden, kind, scripts, free, false) != CityAct::kTakeOut);
        const bool goes = WhatBecomes(CityHeld::kOut, kind, scripts, free, false) == CityAct::kTakeOut;
        CHECK(goes == (free && !scripts && kind >= 3 && kind <= 6));
      }
    }
  }
}

void WhatAScriptHasIsOnlyNotDrawn() {
  // A recorded street has the mission's cast of its own. Where only the street is to be empty, the mission's stays.
  for (const bool scripts : {false, true}) {
    CHECK(WhatBecomes(CityHeld::kHidden, 7, scripts, false, true) == CityAct::kNotDrawn);
    CHECK(WhatBecomes(CityHeld::kOut, 7, scripts, false, true) == CityAct::kStays);
    // Without a mission it is a shop's keeper, and out of the picture with the street.
    for (const bool free : {false, true}) CHECK(WhatBecomes(CityHeld::kOut, 7, scripts, free, false) == CityAct::kNotDrawn);
  }
  // With a recorded street in the film it has that cast itself: the mission's is not drawn, and never deleted. The same for whom
  // it sits in a vehicle with.
  for (const bool scripts : {false, true}) {
    for (const bool free : {false, true}) CHECK(WhatBecomes(CityHeld::kOut, 7, scripts, free, true, true) == CityAct::kNotDrawn);
    CHECK(WhatBecomes(CityHeld::kHidden, 7, scripts, false, true, true) == CityAct::kNotDrawn);
    CHECK(WhatBecomes(CityHeld::kNo, 7, scripts, false, true, true) == CityAct::kStays);
  }
  CHECK(KeepsTheMissions(CityHeld::kOut, 7, true, false) && !KeepsTheMissions(CityHeld::kOut, 7, true, true));
  CHECK(!KeepsTheMissions(CityHeld::kHidden, 7, true, false) && !KeepsTheMissions(CityHeld::kOut, 5, true, false));
  CHECK(!KeepsTheMissions(CityHeld::kOut, 7, false, false));
  // Hidden while a recorded street was in the film, the mission's cast is there again without it; the rest once the street is.
  for (uint32_t kind = 0; kind <= 9; ++kind) {
    for (const CityHeld held : {CityHeld::kNo, CityHeld::kHidden, CityHeld::kOut}) {
      for (const bool mission : {false, true}) {
        CHECK(BackInThePicture(held, kind, mission, true) == (held == CityHeld::kNo));
        CHECK(BackInThePicture(held, kind, mission, false) == (held == CityHeld::kNo || (held == CityHeld::kOut && mission && kind == 7)));
        // Nobody comes back whom the next sweep would hide.
        for (const bool street : {false, true}) {
          if (BackInThePicture(held, kind, mission, street)) CHECK(WhatBecomes(held, kind, true, false, mission, street) == CityAct::kStays);
        }
      }
    }
  }
  for (const CityHeld held : {CityHeld::kHidden, CityHeld::kOut}) {
    CHECK(WhatBecomes(held, 8, false, true, false) == CityAct::kNotDrawn);
    CHECK(WhatBecomes(held, 6, true, true, false) == CityAct::kNotDrawn);
    CHECK(WhatBecomes(held, 0, false, true, false) == CityAct::kStays);   // the game did not say
    CHECK(WhatBecomes(held, 6, false, false, false) == CityAct::kHide);
  }
}

// One that a film's vehicle stands in is only hidden, unless the person wants the city or its parked cars gone.
void AParkedCarIsOnlyTakenOutForThePersonsWish() {
  for (const CityHeld held : {CityHeld::kNo, CityHeld::kHidden}) {
    CHECK(WhatBecomesOfAParked(held, false, 5, false, true) == CityAct::kHide);
    CHECK(WhatBecomesOfAParked(held, false, 5, false, false) == CityAct::kHide);
    CHECK(WhatBecomesOfAParked(held, true, 5, false, true) == CityAct::kTakeOut);
  }
  CHECK(WhatBecomesOfAParked(CityHeld::kOut, false, 5, false, true) == CityAct::kTakeOut);
  for (uint32_t kind = 0; kind <= 9; ++kind) {
    CHECK(WhatBecomesOfAParked(CityHeld::kOut, true, kind, true, true) == CityAct::kHide);
    CHECK(WhatBecomesOfAParked(CityHeld::kOut, true, kind, true, false) == CityAct::kStays);
    CHECK(WhatBecomesOfAParked(CityHeld::kOut, true, kind, false, false) != CityAct::kTakeOut);
  }
  // An aircraft of the place that no script has makes room for the film's while a script is at work elsewhere.
  CHECK(WhatBecomesOfAParked(CityHeld::kNo, false, 8, false, false) == CityAct::kHide);
  // One like it was taken from this place before. Fails if it is deleted again (the game may make it again each time) or left
  // in the picture (the game parks another there once the camera was away).
  for (const CityHeld held : {CityHeld::kNo, CityHeld::kHidden, CityHeld::kOut}) {
    for (const bool free : {false, true}) CHECK(WhatBecomesOfAParked(held, true, 6, false, free, true) == CityAct::kHide);
    CHECK(WhatBecomesOfAParked(held, true, 6, true, false, true) == CityAct::kStays);   // a script's, while it may be at work
  }
}

void WhoMakesRoomForTheFilmsPeople() {
  CHECK(MakesRoom(4, false, false, true) && MakesRoom(4, false, false, false));
  for (uint32_t kind = 0; kind <= 9; ++kind) CHECK(!MakesRoom(kind, true, false, true));   // a script's
  CHECK(!MakesRoom(7, false, false, true) && !MakesRoom(0, false, false, true));
  CHECK(MakesRoom(8, true, true, true) && !MakesRoom(8, true, true, false));               // the other lead, a mission at work or not
}

// Whatever seat they are on.
void WhoRidesInAHiddenVehicleIsHiddenWithIt() {
  CHECK(WhatBecomesOfARider(CityAct::kHide, 4, false) == CityAct::kHide);
  CHECK(WhatBecomesOfARider(CityAct::kHide, 4, true) == CityAct::kNotDrawn);
  CHECK(WhatBecomesOfARider(CityAct::kHide, 7, false) == CityAct::kNotDrawn);
  CHECK(WhatBecomesOfARider(CityAct::kNotDrawn, 4, false) == CityAct::kNotDrawn);
  CHECK(WhatBecomesOfARider(CityAct::kStays, 4, false) == CityAct::kStays);
  CHECK(WhatBecomesOfARider(CityAct::kHide, 0, false) == CityAct::kStays);
}

// Fails if the police who are after the person's character are gone when the hunt goes on.
void NobodyIsTakenOutWhileAHuntIsKept() {
  CHECK(WithAHuntKept(CityAct::kTakeOut, true) == CityAct::kHide && WithAHuntKept(CityAct::kTakeOut, false) == CityAct::kTakeOut);
  for (const CityAct act : {CityAct::kStays, CityAct::kNotDrawn, CityAct::kHide}) CHECK(WithAHuntKept(act, true) == act && WithAHuntKept(act, false) == act);
}

// The person parks their own car, gets out and blows it up in a take: the film has it whole, and the game's wreck is out of the
// picture for as long as the film plays its own. Fails if what they sat in last, or once, is never touched.
void ThePersonsOwnCarStandsOnce() {
  CityCar own;
  own.persons = own.recorded = true;
  CHECK(StandsTwice(own) && !StaysThePersons(own));
  // Hidden for that it waits until its place is free, for the film's stands in it. Fails if it is back at once as another of the
  // person's is: solid again inside the film's it would throw both apart, and it would come and go with every sweep.
  CHECK(!BackAtOnce(own));
  // They sit in it, or the film has taken that very one over, or somebody drives it by now.
  CityCar in = own;
  in.sits_in = true;
  CHECK(!StandsTwice(in) && StaysThePersons(in) && BackAtOnce(in));
  CityCar films = own;
  films.films = true;
  CHECK(!StandsTwice(films) && StaysThePersons(films) && BackAtOnce(films));
  CityCar driven = own;
  driven.driven = true;
  CHECK(!StandsTwice(driven) && StaysThePersons(driven));
  // One no take has to do with stays, and is back at once if it ever was hidden.
  CityCar parked;
  parked.persons = true;
  CHECK(!StandsTwice(parked) && StaysThePersons(parked) && BackAtOnce(parked));
  // The street's, as before.
  CityCar streets;
  CHECK(!StandsTwice(streets) && !StaysThePersons(streets) && !BackAtOnce(streets));
  streets.recorded = true;
  CHECK(StandsTwice(streets) && !StaysThePersons(streets) && !BackAtOnce(streets));
}

// A mission's car the film did not take over: the person still sits in it, or somebody of the mission's. Fails if it stands in the
// film beside the film's own for that, or comes back while the film plays; and if it is not theirs at once afterwards.
void AScriptsCarIsGoneWhoeverSitsInIt() {
  for (int who = 0; who < 8; ++who) {
    CityCar car;
    car.sits_in = who & 1;
    car.persons = who & 2;
    car.driven = who & 4;
    car.recorded = car.scripts = true;
    CHECK(StandsTwice(car) && !StaysThePersons(car) && !BackAtOnce(car));
    // The film is closed, or its car removed, and the camera is still on: the person's character is held, and nobody would steer.
    // Fails if the mission's car drives off by itself then.
    CHECK(WaitsForItsDriver(car) == car.sits_in);
    car.scripts = false;   // the camera is off: theirs at once if they sit in it, else once its place is free
    CHECK(!WaitsForItsDriver(car) && BackAtOnce(car) == car.sits_in);
    car.recorded = false;   // no film has to do with it
    CHECK(!StandsTwice(car) && StaysThePersons(car) == (car.sits_in || car.persons) && BackAtOnce(car) == (car.sits_in || car.persons));
    car.recorded = car.scripts = car.films = true;
    CHECK(!StandsTwice(car) && StaysThePersons(car) && BackAtOnce(car) && !WaitsForItsDriver(car));
  }
}

// The wreck of the person's own is known by where the film has its car, once the film was closed and opened anew. Fails if it comes
// back beside that because the car was moved, whether that was saved or not.
void TheWreckIsKnownByWhereTheFilmHasItsCar() {
  const float at_the_take[3] = {5, 1, 2}, moved[3] = {10, 1, 2}, moved_again[3] = {15, 1, 2}, elsewhere[3] = {5, 1, 2.2f};
  PlacesInTheFilm places;
  places.Begin(at_the_take);
  CHECK(places.Has(at_the_take) && !places.Has(moved) && !places.Has(elsewhere));
  places.Follow(at_the_take, true);
  places.Follow(at_the_take, false);   // saved
  for (int tick = 0; tick < 10; ++tick) places.Follow(moved, true);
  CHECK(places.Has(at_the_take));   // closed with "Don't save": the file has the car where it was
  CHECK(places.Has(moved));         // closed with "Save": no tick saw the film saved
  places.Follow(moved, false);
  places.Follow(moved_again, true);
  CHECK(places.Has(moved) && places.Has(moved_again) && !places.Has(at_the_take));
}

}  // namespace

int main() {
  ThePersonsOwnCarStandsOnce();
  AScriptsCarIsGoneWhoeverSitsInIt();
  TheWreckIsKnownByWhereTheFilmHasItsCar();
  NobodyIsTakenOutWhileAHuntIsKept();
  OnlyAFilmThatShowsAStreetHidesTheCity();
  ThePersonsChoice();
  NothingIsTakenOutUnlessItIsCertain();
  WhatAScriptHasIsOnlyNotDrawn();
  AParkedCarIsOnlyTakenOutForThePersonsWish();
  WhoMakesRoomForTheFilmsPeople();
  WhoRidesInAHiddenVehicleIsHiddenWithIt();
  return test::Finish("city_rule_tests");
}
