#include "core/made_ask.h"

#include "check.h"

using namespace gta6d;

namespace {

void WhatTheGameIsAtIsLeft() {
  CHECK(EndOfAsk(true, false, 0, false) == AskEnd::kRuns);
  CHECK(EndOfAsk(true, false, 5000, true) == AskEnd::kRuns);   // let go of while it runs, the game's heap broke
}

void ItWaitsForItsAsker() {
  CHECK(EndOfAsk(false, true, 0, false) == AskEnd::kWaits);
  CHECK(EndOfAsk(false, true, kUnreadFrames, false) == AskEnd::kWaits);
  CHECK(EndOfAsk(false, false, 1, false) == AskEnd::kWaits);   // the asker is told why there is none
}

// Fails if something made that nobody took is only forgotten: it then stands in the street as nobody's.
void WhatNobodyTookGoes() {
  CHECK(EndOfAsk(false, true, kUnreadFrames + 1, false) == AskEnd::kTakenOut);
  CHECK(EndOfAsk(false, false, kUnreadFrames + 1, false) == AskEnd::kForgotten);
}

// Given up, or the plugin leaves: soon, but not in its first frames.
void WithNobodyToTakeItItGoesSoon() {
  CHECK(EndOfAsk(false, true, 0, true) == AskEnd::kWaits);
  CHECK(EndOfAsk(false, true, kNewFrames, true) == AskEnd::kWaits);
  CHECK(EndOfAsk(false, true, kNewFrames + 1, true) == AskEnd::kTakenOut);
  CHECK(EndOfAsk(false, false, 0, true) == AskEnd::kForgotten);
}

// A car that came too late stands where the film's stands by now. Fails if it is in the way until it goes, a second later.
void ALateOneIsOutOfTheWayAtOnce() {
  int away = 0, frames = 0;
  for (; EndOfAsk(false, true, frames, true) != AskEnd::kTakenOut; ++frames) {
    if (!ToPutAway(true, frames, true)) continue;
    CHECK(frames == 0);
    ++away;
  }
  CHECK(away == 1 && frames == kNewFrames + 1);
  CHECK(!ToPutAway(true, 0, false));    // its asker takes it in this frame or the next
  CHECK(!ToPutAway(false, 0, true));
}

// A picture waits for a thing on its way, and not for one that never comes.
void AThingIsWaitedForUntilItIsOn() {
  CHECK(ThingToCome(false, 0, 0) && ThingToCome(false, kThingAsks - 1, 0));
  CHECK(!ThingToCome(false, kThingAsks, 0) && !ThingToCome(false, kThingAsks + 5, 0));
  CHECK(ThingToCome(true, 0, 1) && ThingToCome(true, 0, kFastenedWithin - 1) && !ThingToCome(true, 0, kFastenedWithin));
  CHECK(!ThingToCome(true, 0, 0));
}

// Fails if something the game refused is waited for until its 2400 frames are over.
void WhatTheGameRefusedIsNotWaitedFor() {
  for (uint32_t at_work = 0; at_work < 5; ++at_work) CHECK(MakingIs(at_work, true) == TaskIs::kRuns);
  CHECK(MakingIs(5, true) == TaskIs::kMade);
  CHECK(MakingIs(6, true) == TaskIs::kFailed);
  CHECK(MakingIs(7, true) == TaskIs::kFailed);
  CHECK(MakingIs(8, true) == TaskIs::kRuns);   // not known: it stays held
}

// Fails if a person, a vehicle or a prop is given up sooner than before for the state its task is in.
void APersonIsStillWaitedFor() {
  for (uint32_t state = 0; state < 256; ++state) CHECK(MakingIs(state, false) == (state == 5 ? TaskIs::kMade : TaskIs::kRuns));
  CHECK(SeemsRefused(6) && SeemsRefused(7) && !SeemsRefused(5) && !SeemsRefused(8));
}

}  // namespace

int main() {
  WhatTheGameRefusedIsNotWaitedFor();
  APersonIsStillWaitedFor();
  WhatTheGameIsAtIsLeft();
  ItWaitsForItsAsker();
  WhatNobodyTookGoes();
  WithNobodyToTakeItItGoesSoon();
  ALateOneIsOutOfTheWayAtOnce();
  AThingIsWaitedForUntilItIsOn();
  return test::Finish("made_ask_tests");
}
