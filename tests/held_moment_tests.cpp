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

// A film that runs into a freeze of its shot is held where that begins, which is between two ticks. Fails if a runner
// stops, stands and sets off anew after it (found by review, 2026-12-21).
void AFreezeIsRunInto() {
  constexpr double kFrames = 0.35 * 30;
  HeldMoment held;
  held.Played(99.6, 1);
  CHECK(!held.Holds(true, 99.6, false, 1));
  CHECK(held.Holds(false, 100, true, 1, kFrames));    // the freeze is at 100
  CHECK(held.Holds(false, 100, true, 1, kFrames));    // its scene stands through it
  CHECK(!held.Holds(true, 100.3, false, 1));          // and runs on
  held.Played(100.3, 1);
  CHECK(!held.Holds(false, 300, true, 1, kFrames));   // put into another freeze: the plan's
  CHECK(!held.Holds(false, 300, true, 1, kFrames));
  held.Played(150, 1);
  CHECK(!held.Holds(false, 148, true, 1, kFrames));   // and one it is put back into
  held.Played(99.6, 1);
  CHECK(!held.Holds(false, 100, true, 1));            // paused, and moved by hand onto the next frame
  CHECK(!held.Holds(false, 100, true, 1, kFrames));
  held.Played(90, 1);
  CHECK(!held.Holds(false, 100, true, 1, 1 + 1e-6));  // jumped into it while playing: it ran one frame of the ten
  held.Played(90, 1);
  CHECK(held.Holds(false, 100, true, 1, 1e9));        // a video's one frame, however long
  held.Played(100, 1);
  held.Forget();
  CHECK(!held.Holds(false, 100, true, 1, 1e9));       // the pass for a video's sound ended there: begun anew
}

}  // namespace

int main() {
  APauseHoldsTheMomentPlayed();
  FreezeWhilePlayingHoldsTheMoment();
  AMovedPlayheadIsNotHeld();
  NothingPlayedHoldsNothing();
  AFreezeIsRunInto();
  return test::Finish("held_moment_tests");
}
