#include "core/horn_told.h"

#include "check.h"

using namespace gta6d;

namespace {

// A vehicle as the game has it: a horn told to it begins some frames later, and ends by itself.
struct Car {
  bool horn = false;
  int told = 0;
  void Hear(int tell) {
    if (tell < 0) return;
    horn = tell != 0;
    ++told;
  }
};
// `ticks` of a film that has the horn as `wanted`, the game asked when it is to be.
void Runs(Car* car, HornTold* told, bool wanted, int ticks) {
  for (int i = 0; i < ticks; ++i) {
    const bool asks = told->Asks();
    const bool sounds = car->horn;
    car->Hear(told->Film(wanted, asks ? &sounds : nullptr));
  }
}

// Two seconds, as it was recorded: begun once and ended once, or it would stutter.
void AsTheFilmHasIt() {
  Car car;
  HornTold told;
  Runs(&car, &told, false, 50);
  CHECK(!car.horn && car.told == 0);
  Runs(&car, &told, true, 120);
  CHECK(car.horn && car.told == 1);
  Runs(&car, &told, false, 50);
  CHECK(!car.horn && car.told == 2);
}

// The game ended it, or never began: told again, and not in every tick. Fails if on is told only once.
void EndedByTheGame() {
  Car car;
  HornTold told;
  Runs(&car, &told, true, 10);
  car.horn = false;
  Runs(&car, &told, true, HornTold::kAskEvery - 12);
  CHECK(!car.horn);
  Runs(&car, &told, true, 3);
  CHECK(car.horn && car.told == 2);
  for (int i = 0; i < 300; ++i) {   // one with a siren that wails: refused each time
    car.horn = false;
    Runs(&car, &told, true, 1);
  }
  CHECK(car.told <= 2 + 300 / HornTold::kAskEvery);
}

// Given back, wrecked or in the person's hands with its horn on: ended, once. Fails if it is left to the game.
void NothingIsLeftOn() {
  Car car;
  HornTold told;
  car.Hear(told.Away());
  CHECK(car.told == 0);   // one that never had it is not told
  Runs(&car, &told, true, 5);
  CHECK(told.on());   // a plugin that goes now hands it on
  car.Hear(told.Away());
  car.Hear(told.Away());
  CHECK(!car.horn && !told.on() && car.told == 2);
  Runs(&car, &told, true, 1);
  CHECK(car.horn);
}

}  // namespace

int main() {
  AsTheFilmHasIt();
  EndedByTheGame();
  NothingIsLeftOn();
  return test::Finish("horn_told_tests");
}
