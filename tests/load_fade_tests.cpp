// When the director lifts the black screen a load leaves (core/load_fade.h): only with the mission
// held and none running, and only once the fade has stood a while.

#include "core/load_fade.h"

#include "check.h"

using namespace gta6d;

namespace {

// 2026-12-15: the game started with the mission held, and stayed black behind its loading picture.
void AFadeLeftStandingIsLifted() {
  LoadFadeWatch watch;
  CHECK(!LiftLoadFadeNow(&watch, true, true, false, true, 1000));   // seen first
  CHECK(!LiftLoadFadeNow(&watch, true, true, false, true, 1250));
  CHECK(!LiftLoadFadeNow(&watch, true, true, false, true, 1000 + kLoadFadeStandsMs - 1));
  CHECK(LiftLoadFadeNow(&watch, true, true, false, true, 1000 + kLoadFadeStandsMs));
  // A lift that did not take is tried again, after the same wait and not at once.
  CHECK(!LiftLoadFadeNow(&watch, true, true, false, true, 1250 + kLoadFadeStandsMs));
  CHECK(!LiftLoadFadeNow(&watch, true, true, false, true, 1500 + kLoadFadeStandsMs));
  CHECK(LiftLoadFadeNow(&watch, true, true, false, true, 1250 + 2 * kLoadFadeStandsMs));
}

// The game's own flow is left alone: a mission that runs lifts its fade itself, and so does the
// game when the person lets the mission run.
void TheGamesOwnAreNotTouched() {
  LoadFadeWatch watch;
  for (uint64_t now = 0; now < 4 * kLoadFadeStandsMs; now += 250) {
    CHECK(!LiftLoadFadeNow(&watch, false, true, false, true, now));   // the mission is not held
    CHECK(!LiftLoadFadeNow(&watch, true, true, true, true, now));     // a mission has the character
    CHECK(!LiftLoadFadeNow(&watch, true, false, false, true, now));   // nobody to play yet
    CHECK(!LiftLoadFadeNow(&watch, true, true, false, false, now));   // no load's fade stands
  }
}

// The wait begins anew whenever the fade was not standing in between: a mission that came and went,
// a fade the game lifted and made again.
void TheWaitBeginsAnew() {
  LoadFadeWatch watch;
  CHECK(!LiftLoadFadeNow(&watch, true, true, false, true, 0));
  CHECK(!LiftLoadFadeNow(&watch, true, true, false, true, kLoadFadeStandsMs - 250));
  CHECK(!LiftLoadFadeNow(&watch, true, true, true, true, kLoadFadeStandsMs));         // the mission started
  CHECK(!LiftLoadFadeNow(&watch, true, true, false, true, kLoadFadeStandsMs + 250));  // and was ended: seen first
  CHECK(!LiftLoadFadeNow(&watch, true, true, false, true, 2 * kLoadFadeStandsMs));
  CHECK(LiftLoadFadeNow(&watch, true, true, false, true, 2 * kLoadFadeStandsMs + 250));
}

}  // namespace

int main() {
  AFadeLeftStandingIsLifted();
  TheGamesOwnAreNotTouched();
  TheWaitBeginsAnew();
  return test::Finish("load_fade_tests");
}
