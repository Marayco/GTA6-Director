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

}  // namespace

int main() {
  WhatTheGameIsAtIsLeft();
  ItWaitsForItsAsker();
  WhatNobodyTookGoes();
  WithNobodyToTakeItItGoesSoon();
  return test::Finish("made_ask_tests");
}
