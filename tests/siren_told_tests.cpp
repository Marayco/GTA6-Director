#include "core/siren_told.h"

#include "check.h"

using namespace gta6d;

namespace {

// A vehicle of the game: its three switches as they were last told.
struct Car {
  bool siren = false, alone = false, muted = false;
  int told = 0;
  void Hear(const SirenTell& tell) {
    if (tell.muted >= 0) muted = tell.muted != 0;
    if (tell.siren >= 0) siren = tell.siren != 0;
    if (tell.alone >= 0) alone = tell.alone != 0;
    if (tell.any()) ++told;
  }
  bool Wails() const { return siren && alone && !muted; }
  bool Clean() const { return !siren && !alone && !muted; }
};

// It goes on and off with the film and is told once each time; standing, the film shows its lights and is quiet.
void AsTheFilmHasIt() {
  Car car;
  SirenTold told;
  car.Hear(told.Film(false, true, nullptr));
  CHECK(car.told == 0);   // just made: nothing is asked, nothing told
  for (int i = 0; i < 10; ++i) car.Hear(told.Film(true, false, nullptr));
  CHECK(car.told == 1 && car.Wails());
  for (int i = 0; i < 10; ++i) car.Hear(told.Film(true, true, nullptr));
  CHECK(car.told == 2 && car.siren && !car.Wails());
  car.Hear(told.Film(true, false, nullptr));
  CHECK(car.Wails());
  car.Hear(told.Film(false, false, nullptr));
  CHECK(car.Clean() && car.told == 4);
  // Put to a moment with the siren while the film stands: not heard for one tick.
  const SirenTell tell = told.Film(true, true, nullptr);
  CHECK(tell.siren == 1 && tell.muted == 1);
}

// The police at the wheel switched it off, or on: told again, and only then.
void SwitchedByTheGame() {
  Car car;
  SirenTold told;
  car.Hear(told.Film(true, false, nullptr));
  CHECK(told.touched());
  car.Hear(told.Film(true, false, &car.siren));
  CHECK(car.told == 1);
  car.siren = false;
  car.Hear(told.Film(true, false, &car.siren));
  CHECK(car.Wails() && car.told == 2);
  car.Hear(told.Film(false, false, &car.siren));
  car.siren = true;
  car.Hear(told.Film(false, false, &car.siren));
  CHECK(!car.siren);
}

// A car of the game's own that came into the film with its siren on is told off where the film has it off.
void OneOfTheGames() {
  Car car;
  car.siren = true;
  SirenTold told;
  told.Unknown();
  car.Hear(told.Film(false, false, nullptr));
  CHECK(car.Clean());
  car.Hear(told.Film(true, false, nullptr));
  car.Hear(told.Away());
  CHECK(car.Clean() && !told.touched());
  const int before = car.told;
  car.Hear(told.Away());
  CHECK(car.told == before);
  // Never told anything: given back as it is.
  Car own;
  own.siren = true;
  SirenTold untold;
  untold.Unknown();
  own.Hear(untold.Away());
  CHECK(own.siren && own.told == 0 && !untold.touched());
}

// The person takes the film's police car: the siren stays as it is and theirs to switch, neither muted nor going on without
// them; back with the film it is the film's again.
void ThePersonHasIt() {
  Car car;
  SirenTold told;
  car.Hear(told.Film(true, true, nullptr));
  car.Hear(told.Person());
  CHECK(car.siren && !car.alone && !car.muted);
  car.siren = false;   // they switch it off
  const int before = car.told;
  for (int i = 0; i < 10; ++i) car.Hear(told.Person());
  CHECK(car.told == before);
  car.Hear(told.Film(true, false, nullptr));
  CHECK(car.Wails());
  car.Hear(told.Person());
  car.siren = true;
  car.Hear(told.Away());   // given back while they drive it: theirs
  CHECK(car.siren && !car.alone && !car.muted);
}

// Blown up it is quiet, and made whole again it has it as the film does.
void AWreck() {
  Car car;
  SirenTold told;
  car.Hear(told.Film(true, false, nullptr));
  car.Hear(told.Away());
  CHECK(car.Clean());
  car.Hear(told.Film(true, false, nullptr));
  CHECK(car.Wails());
}

// Burnt out in the game's own way, with the film's siren on all along: off and nothing left on it, however often it is asked
// about, until it is whole again. Fails if only one the film has blow up counts as a wreck.
void BurntOutByTheWorld() {
  Car car;
  SirenTold told;
  bool burnt = false;
  const auto film = [&](int times) {
    for (int i = 0; i < times; ++i) car.Hear(told.Film(MaySound(false, true, burnt), false, &car.siren));
  };
  film(3);
  CHECK(car.Wails());
  burnt = true;
  film(3);
  CHECK(car.Clean());
  burnt = false;
  film(1);
  CHECK(car.Wails());
  CHECK(!MaySound(true, true, false) && !MaySound(false, false, false));
}

}  // namespace

int main() {
  AsTheFilmHasIt();
  SwitchedByTheGame();
  OneOfTheGames();
  ThePersonHasIt();
  AWreck();
  BurntOutByTheWorld();
  return test::Finish("siren_told_tests");
}
