#include "core/wreck_look.h"

#include <initializer_list>

#include "check.h"

using namespace gta6d;

namespace {

using Found = WreckLook::Found;

// Whole, and then burnt out: it blew up at that moment, once.
void BlowsUp() {
  WreckLook look;
  for (double now = 0; now < 5; now += 0.05) CHECK(look.Look(now, false, false) == Found::Nothing);
  CHECK(!look.burnt());
  CHECK(look.Look(5, true, true) == Found::BlewUp && look.burnt());
  CHECK(look.Look(5.05, true, true) == Found::Nothing);
}

// It stalls in the water and is blown up there half a minute later, or after it has driven out again: both are found, the
// drowning and the blast at its own moment. Fails if a drowned one is not looked at any more (no blast in the film).
void DrownsAndBlowsUp() {
  for (const bool drives_out : {false, true}) {
    WreckLook look;
    look.Look(0, false, false);
    CHECK(look.Look(1, true, false) == Found::Drowned);
    for (double now = 1.05; now < 30; now += 0.05) CHECK(look.Look(now, !(drives_out && now > 10), false) == Found::Nothing);
    CHECK(look.Look(30, true, true) == Found::BlewUp);
    CHECK(look.Look(31, true, true) == Found::Nothing);
  }
}

// Not whole when it came, or not looked at for long: nobody knows when.
void BurntBefore() {
  WreckLook came;
  CHECK(came.Look(3, true, true) == Found::Burnt);
  WreckLook away;
  away.Look(3, false, false);
  CHECK(away.Look(3 + WreckLook::kWholeWithin + 1, true, true) == Found::Burnt);
  WreckLook drowned;   // when it came: nothing blew up, and it still can
  CHECK(drowned.Look(3, true, false) == Found::Drowned && drowned.Look(4, true, true) == Found::BlewUp);
}

// A parked one somebody else has looked at until now.
void WatchedBefore() {
  WreckLook look;
  look.WholeAt(7);
  CHECK(look.Look(7.5, true, true) == Found::BlewUp);
}

}  // namespace

int main() {
  BlowsUp();
  DrownsAndBlowsUp();
  BurntBefore();
  WatchedBefore();
  return test::Finish("wreck_look_tests");
}
