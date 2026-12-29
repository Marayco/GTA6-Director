#include "core/radio_told.h"

#include "check.h"

using namespace gta6d;

namespace {

struct Car {
  bool radio = false;
  int told = 0;
  void Hear(int tell) {
    if (tell < 0) return;
    radio = tell != 0;
    ++told;
  }
};

// On for ten seconds and then off, as it was recorded: each is told once.
void AsTheFilmHasIt() {
  Car car;
  RadioTold told;
  for (int i = 0; i < 10; ++i) car.Hear(told.Film(true, nullptr));
  CHECK(car.radio && car.told == 1);
  for (int i = 0; i < 10; ++i) car.Hear(told.Film(false, &car.radio));
  CHECK(!car.radio && car.told == 2);
}

// The game puts it on for whoever sits in there. Fails if off is told only once.
void PutOnByTheGame() {
  Car car;
  RadioTold told;
  car.Hear(told.Film(false, nullptr));
  car.radio = true;
  car.Hear(told.Film(false, nullptr));
  CHECK(car.radio);   // not asked at this one
  car.Hear(told.Film(false, &car.radio));
  CHECK(!car.radio);
}

// The person's car was taken into the film with its radio on, and the film never has it on. Fails if the first off is kept
// to oneself.
void OneThatCameWithItOn() {
  Car car;
  car.radio = true;
  RadioTold told;
  car.Hear(told.Film(false, nullptr));
  CHECK(!car.radio);
}

// Theirs while they drive it; the film's again after that, and not left on when it is given back.
void ThePersonHasIt() {
  Car car;
  RadioTold told;
  car.Hear(told.Film(false, nullptr));
  told.Person();
  CHECK(!told.on());
  car.radio = true;
  const int before = car.told;
  car.Hear(told.Away());   // given back while they drive it
  CHECK(car.radio && car.told == before);
  car.Hear(told.Film(false, nullptr));
  CHECK(!car.radio);
  car.Hear(told.Film(true, nullptr));
  CHECK(told.on());   // a plugin that goes now hands it on
  car.Hear(told.Away());
  CHECK(!car.radio && !told.on());
  car.Hear(told.Away());
  CHECK(car.told == before + 3);
}

}  // namespace

int main() {
  AsTheFilmHasIt();
  PutOnByTheGame();
  OneThatCameWithItOn();
  ThePersonHasIt();
  return test::Finish("radio_told_tests");
}
