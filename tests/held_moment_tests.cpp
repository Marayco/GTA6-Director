#include "core/held_moment.h"

#include "check.h"

using namespace gta6d;

namespace {

// Paused where the game played it to, the film's people are held. Fails if a pause stands them on the plan (the
// person's running Lucia stood still, 2026-12-16).
void APauseHoldsTheMomentPlayed() {
  HeldMoment held;
  CHECK(!held.Holds(true, 100, false, 7));
  held.Played(101.5, 7);
  CHECK(held.Holds(false, 101.5, true, 7));
  CHECK(held.holding());
  CHECK(held.Holds(false, 101.5, true, 7));   // and stays held, tick after tick
  CHECK(!held.Holds(true, 101.5, false, 7));  // played on
  CHECK(!held.holding());
}

// Freeze at Frame pressed while it plays holds the moment too, while the playhead runs on (the scene's time stands).
// Fails if FAF puts the actor where the plan has it.
void FreezeWhilePlayingHoldsTheMoment() {
  HeldMoment held;
  held.Played(240, 1);
  CHECK(held.Holds(false, 240, true, 1));
  CHECK(held.Holds(false, 240, true, 1));
}

// Moved anywhere by hand, the film's people are the plan's again, and stay so until it plays once more.
void AMovedPlayheadIsNotHeld() {
  HeldMoment held;
  held.Played(50, 1);
  CHECK(!held.Holds(false, 80, true, 1));     // sought while paused
  CHECK(!held.Holds(false, 50, true, 1));     // and back where it was: no longer the game's moment
  held.Played(50, 1);
  CHECK(!held.Holds(false, 50, false, 1));    // stopped, or played to its end: the world goes on
  CHECK(!held.Holds(false, 50, true, 1));
  held.Played(50, 1);
  CHECK(!held.Holds(false, 50, true, 2));     // another film
}

// A film that never played here (opened, or only scrubbed) is not held.
void NothingPlayedHoldsNothing() {
  HeldMoment held;
  CHECK(!held.Holds(false, 0, true, 1));
  held.Played(12, 1);
  held.Forget();                              // a recording had the people since
  CHECK(!held.Holds(false, 12, true, 1));
}

}  // namespace

int main() {
  APauseHoldsTheMomentPlayed();
  FreezeWhilePlayingHoldsTheMoment();
  AMovedPlayheadIsNotHeld();
  NothingPlayedHoldsNothing();
  return test::Finish("held_moment_tests");
}
