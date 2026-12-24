#include "core/read_again.h"

#include "check.h"

using namespace gta6d;

namespace {

// The editor's drawing was off and the game drew on: every read ran out after 3 s, the wait for one more frame was over
// at once, and the export went on for ever.
void AGameThatDrawsWhileNothingIsReadEndsIt() {
  double clock = 100;
  int reads = 0;
  const bool read = ReadAgainWithin(
      45.0,
      [&] {
        clock += 3.0;
        return ++reads > 1000;   // so that a loop without an end fails here and does not hang
      },
      [&](double) { return true; }, [&] { return clock; });
  CHECK(!read);
  CHECK(reads == 15 && clock == 145.0);
}

void AStallIsWaitedOut() {
  double clock = 0, most_left = 0;
  int reads = 0;
  const bool read = ReadAgainWithin(
      45.0,
      [&] {
        clock += 3.0;
        return ++reads == 3;
      },
      [&](double left) {
        most_left = left;
        clock += 10.0;   // the game drew nothing for that long
        return true;
      },
      [&] { return clock; });
  CHECK(read && reads == 3 && most_left == 45.0 - 16.0);
}

void WhatCannotBetterItselfIsNotTriedAgain() {
  int reads = 0;
  CHECK(!ReadAgainWithin(45.0, [&] { ++reads; return false; }, [](double) { return false; }, [] { return 0.0; }));
  CHECK(reads == 1);
}

}  // namespace

int main() {
  AGameThatDrawsWhileNothingIsReadEndsIt();
  AStallIsWaitedOut();
  WhatCannotBetterItselfIsNotTriedAgain();
  return test::Finish("read_again_tests");
}
