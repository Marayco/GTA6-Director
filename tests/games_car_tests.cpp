#include "core/games_car.h"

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

}  // namespace

int main() {
  OnlyWhatNobodyHasIsTheFilms();
  return test::Finish("games_car_tests");
}
