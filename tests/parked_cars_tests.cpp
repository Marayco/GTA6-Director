#include "core/parked_cars.h"

#include "check.h"

using namespace gta6d;

namespace {

constexpr uint64_t kBanshee = 0xB1ull;
constexpr uint64_t kComo = 0xC0ull;

ParkedCar StreetCar(uint64_t model, float x, float z = 0) {
  ParkedCar car;
  car.model = model;
  car.place[0] = x;
  car.place[1] = 4.0f;
  car.place[2] = z;
  car.population = 6;
  return car;
}

// The game counts a mission's cars as 7 and the character's own and a script's as 8: only the street's go.
void OnlyTheStreetsOwnGo() {
  ParkedCars cars;
  cars.BeginSweep();
  float x = 0;
  for (const uint32_t kind : {0u, 1u, 3u, 7u, 8u, 9u}) {
    ParkedCar car = StreetCar(kBanshee, x += 10);
    car.population = kind;
    CHECK(cars.Ask(car) == ParkedStays::kNotTheStreets);
  }
  for (const uint32_t kind : {4u, 5u, 6u}) {
    ParkedCar car = StreetCar(kBanshee, x += 10);
    car.population = kind;
    CHECK(cars.Ask(car) == ParkedStays::kGoes);
  }
  CHECK(cars.Ask(StreetCar(0, x + 10)) == ParkedStays::kNotTheStreets);   // the game did not say which model
}

void WhatIsSomebodysStays() {
  ParkedCars cars;
  cars.BeginSweep();
  ParkedCar car = StreetCar(kBanshee, 0);
  car.someone = true;
  CHECK(cars.Ask(car) == ParkedStays::kOccupied);
  car = StreetCar(kBanshee, 0);
  car.belongs = true;
  CHECK(cars.Ask(car) == ParkedStays::kBelongs);
  car = StreetCar(kBanshee, 0);
  car.sat_in = true;
  CHECK(cars.Ask(car) == ParkedStays::kSatIn);
  car = StreetCar(kBanshee, 0);
  car.under = 80;   // where a film's vehicle the game keeps is hidden
  CHECK(cars.Ask(car) == ParkedStays::kFarUnder);
  car.under = 20;   // down a hill
  CHECK(cars.Ask(car) == ParkedStays::kGoes);
}

// An airfield's own airliner stood in a film's helicopter.
void WhatStandsInTheFilmsVehicleGoes() {
  ParkedCars cars;
  cars.BeginSweep();
  float x = 0;
  for (const uint32_t kind : {0u, 1u, 4u, 5u, 6u, 8u}) {
    ParkedCar plane = StreetCar(kComo, x += 50);
    plane.population = kind;
    plane.belongs = true;
    plane.in_the_way = true;
    CHECK(cars.Ask(plane) == ParkedStays::kGoes);
  }
  // The character's own car, or one a script made, is nobody's to take, even there; one parked in the street goes.
  for (const uint32_t kind : {0u, 1u, 3u, 8u, 9u}) {
    ParkedCar own = StreetCar(kBanshee, x += 50);
    own.population = kind;
    own.in_the_way = true;
    CHECK(cars.Ask(own) == ParkedStays::kNotTheStreets);
  }
  ParkedCar parked = StreetCar(kBanshee, x += 50);
  parked.in_the_way = true;
  CHECK(cars.Ask(parked) == ParkedStays::kGoes);
  ParkedCar other = StreetCar(kComo, x += 50);
  other.in_the_way = true;
  other.belongs = true;
  other.population = 7;   // a mission's
  CHECK(cars.Ask(other) == ParkedStays::kNotTheStreets);
  other = StreetCar(0, x);
  other.in_the_way = true;
  CHECK(cars.Ask(other) == ParkedStays::kNotTheStreets);
  other = StreetCar(kComo, x);
  other.in_the_way = true;
  other.sat_in = true;
  CHECK(cars.Ask(other) == ParkedStays::kSatIn);
  other.sat_in = false;
  other.someone = true;
  CHECK(cars.Ask(other) == ParkedStays::kOccupied);
  // Taken out once: one that comes back stays, as any other.
  other.someone = false;
  other.belongs = true;
  CHECK(cars.Ask(other) == ParkedStays::kGoes);
  cars.BeginSweep();
  CHECK(cars.Ask(other) == ParkedStays::kCameBack);
}

// The game makes the character's car again some seconds after each delete. Fails if a car that came back is taken out
// again: three such deletes in a row were the last thing before the game hung.
void OneThatComesBackIsNotTakenOutAgain() {
  ParkedCars cars;
  int taken = 0;
  for (int sweep = 0; sweep < 100; ++sweep) {
    cars.BeginSweep();
    ParkedCar car = StreetCar(kBanshee, 0.3f * static_cast<float>(sweep % 3));
    if (cars.Ask(car) == ParkedStays::kGoes) ++taken;
    else CHECK(cars.Ask(car) == ParkedStays::kCameBack);
  }
  CHECK(taken == 1);
  CHECK(cars.came_back() == 1);
}

void OneThatWasOnlyHiddenGoesAgain() {
  ParkedCars cars;
  for (int time = 0; time < 5; ++time) {
    cars.BeginSweep();
    const ParkedCar car = StreetCar(kBanshee, 10);
    CHECK(cars.Ask(car) == ParkedStays::kGoes);
    cars.PutBack(car.model, car.place);
  }
  CHECK(cars.came_back() == 0);
  // Only that one is forgotten.
  cars.BeginSweep();
  const ParkedCar other = StreetCar(kBanshee, 40);
  CHECK(cars.Ask(other) == ParkedStays::kGoes);
  const float elsewhere[3] = {10, 4, 0};
  cars.PutBack(kBanshee, elsewhere);
  cars.BeginSweep();
  CHECK(cars.Ask(other) == ParkedStays::kCameBack);
}

// Fails if those put back in every sweep use up its turns, and the cars further off stay in the picture.
void OnePutBackTakesNoTurn() {
  ParkedCars cars;
  cars.BeginSweep();
  for (int i = 0; i < kParkedASweep; ++i) {
    const ParkedCar car = StreetCar(kBanshee, 10.0f * static_cast<float>(i));
    CHECK(cars.Ask(car) == ParkedStays::kGoes);
    cars.PutBack(car.model, car.place);
  }
  CHECK(cars.Ask(StreetCar(kBanshee, 500)) == ParkedStays::kGoes);
}

void AnotherCarThereGoes() {
  ParkedCars cars;
  cars.BeginSweep();
  CHECK(cars.Ask(StreetCar(kBanshee, 0)) == ParkedStays::kGoes);
  CHECK(cars.Ask(StreetCar(kBanshee, 1.0f)) == ParkedStays::kGoes);   // two alike side by side, both seen in one sweep
  cars.BeginSweep();
  CHECK(cars.Ask(StreetCar(kComo, 0)) == ParkedStays::kGoes);         // another model in that place
  CHECK(cars.Ask(StreetCar(kBanshee, 5.0f)) == ParkedStays::kGoes);   // the same in another space
  ParkedCar above = StreetCar(kBanshee, 0);
  above.place[1] += 4;                                                // on the next floor of a car park
  CHECK(cars.Ask(above) == ParkedStays::kGoes);
  CHECK(cars.came_back() == 0);
}

void OnlySoManyGoInOneSweep() {
  ParkedCars cars;
  int left = 30;
  for (int sweep = 0; left > 0 && sweep < 10; ++sweep) {
    cars.BeginSweep();
    int taken = 0;
    for (int i = 0; i < left; ++i) {
      const ParkedStays now = cars.Ask(StreetCar(kBanshee, 10.0f * static_cast<float>(left - i)));
      CHECK(now == ParkedStays::kGoes || now == ParkedStays::kEnough);
      if (now == ParkedStays::kGoes) ++taken;
    }
    CHECK(taken > 0 && taken <= kParkedASweep);
    left -= taken;
    // Those that went were the farthest: the rest are the ones nearer than them.
  }
  CHECK(left == 0);
}

// Known by its handle wherever it is, and by its model and place when the game has made it again.
void CarsSatInAreKnownAgain() {
  CarsSatIn sat;
  const float here[3] = {100, 4, 50}, there[3] = {300, 4, 50}, close[3] = {103, 4, 50};
  sat.Note(1, 2, kBanshee, here);
  CHECK(sat.Has(1, 2, kBanshee, there));
  CHECK(sat.Has(7, 7, kBanshee, close));
  CHECK(!sat.Has(7, 7, kBanshee, there));
  CHECK(!sat.Has(7, 7, kComo, here));
  sat.Note(1, 2, kBanshee, there);   // driven on
  CHECK(sat.size() == 1);
  CHECK(!sat.Has(7, 7, kBanshee, here));
  CHECK(sat.Has(7, 7, kBanshee, there));
  sat.Note(0, 0, kBanshee, here);    // left the film here: known by its place alone
  sat.Note(0, 0, kBanshee, close);
  CHECK(sat.size() == 2);
  CHECK(sat.Has(7, 7, kBanshee, here));
  CHECK(!sat.Has(0, 0, kComo, there));   // no handle is no car's handle
}

void TheListOfThoseSatInStaysShort() {
  CarsSatIn sat;
  const float here[3] = {};
  for (uint64_t i = 1; i <= 2000; ++i) sat.Note(i, i, i, here);
  CHECK(sat.size() <= 256);
  CHECK(sat.Has(2000, 2000, 2000, here));
}

void ParkedCarsComeAsThePersonHasThem() {
  CHECK(NoParkedCarsEither(true, true));     // cleared away: none comes
  CHECK(!NoParkedCarsEither(false, true));   // left there: they go on coming
  CHECK(NoParkedCarsEither(true, false));
  CHECK(NoParkedCarsEither(false, false));
  CHECK(NoParkedCarsEither(false));          // until it is measured in the game: as it was
}

}  // namespace

int main() {
  OnlyTheStreetsOwnGo();
  WhatIsSomebodysStays();
  WhatStandsInTheFilmsVehicleGoes();
  OneThatComesBackIsNotTakenOutAgain();
  OneThatWasOnlyHiddenGoesAgain();
  OnePutBackTakesNoTurn();
  AnotherCarThereGoes();
  OnlySoManyGoInOneSweep();
  CarsSatInAreKnownAgain();
  TheListOfThoseSatInStaysShort();
  ParkedCarsComeAsThePersonHasThem();
  return test::Finish("parked_cars_tests");
}
