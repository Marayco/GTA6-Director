#include "check.h"
#include "core/key_taps.h"

using namespace gta6d;

namespace {

KeyTap At(int key, uint32_t ms) {
  KeyTap tap;
  tap.key = key;
  tap.down_ms = ms;
  return tap;
}

void TestAPressBetweenTwoFramesIsGivenOnce() {
  KeyTaps taps;
  SeenKeys seen;
  taps.Down(At('K', 1000));
  taps.Up('K');
  const std::vector<KeyTap> got = taps.Take();
  CHECK(got.size() == 1 && got[0].key == 'K');
  CHECK(!got.empty() && seen.Missed(got[0]));
  CHECK(taps.Take().empty());
}

void TestAPressAFrameSawIsNotGivenAgain() {
  KeyTaps taps;
  SeenKeys seen;
  taps.Down(At('K', 1000));
  seen.Saw('K', 1016);   // the frame found it down
  taps.Up('K');
  for (const KeyTap& tap : taps.Take()) CHECK(!seen.Missed(tap));
  // In the very millisecond it went down.
  seen.Saw('J', 2000);
  CHECK(!seen.Missed(At('J', 2000)));
  // The next press of the same key is a new one.
  CHECK(seen.Missed(At('K', 1100)));
}

void TestAKeyStillHeldIsNoTap() {
  KeyTaps taps;
  taps.Down(At('W', 10));
  taps.Down(At('W', 40));   // its repeats
  taps.Down(At('W', 70));
  CHECK(taps.Take().empty());
  taps.Up('W');
  const std::vector<KeyTap> got = taps.Take();
  CHECK(got.size() == 1 && got[0].down_ms == 10);
  taps.Up('W');   // a release whose press nobody heard
  CHECK(taps.Take().empty());
}

void TestTheOrderIsKeptAndWhatWasHeldWithIt() {
  KeyTaps taps;
  KeyTap undo = At('Z', 5);
  undo.ctrl = true;
  taps.Down(undo);
  taps.Up('Z');
  taps.Down(At('A', 20));
  taps.Up('A');
  const std::vector<KeyTap> got = taps.Take();
  CHECK(got.size() == 2 && got[0].key == 'Z' && got[0].ctrl && got[1].key == 'A' && !got[1].ctrl);
}

void TestThereIsAnEndToIt() {
  KeyTaps taps;
  for (uint32_t i = 0; i < 200; ++i) {
    taps.Down(At('A' + static_cast<int>(i % 20), i));
    taps.Up('A' + static_cast<int>(i % 20));
  }
  CHECK(taps.Take().size() == KeyTaps::kMost);
  taps.Down(At('A', 1));
  taps.Clear();
  taps.Up('A');
  CHECK(taps.Take().empty());
  taps.Down(At(0, 1));
  taps.Down(At(256, 1));
  taps.Up(-3);
  CHECK(taps.Take().empty());
}

void TestTheClockGoesRound() {
  SeenKeys seen;
  seen.Saw('K', 0xFFFFFFF0u);
  CHECK(seen.Missed(At('K', 4)));
  seen.Saw('K', 8);
  CHECK(!seen.Missed(At('K', 0xFFFFFFF8u)));
}

// A key that Windows takes for held all the time is no press each time the editor gets the keyboard back.
void TestAKeyHeldFromBeforeIsNoPress() {
  HeldKeys held;
  bool now[256] = {}, down[256] = {};
  const auto presses = [&] {   // as the editor tells them, and what it keeps for the next reading
    int count = 0;
    for (int key = 0; key < 256; ++key) {
      count += now[key] && !down[key];
      down[key] = now[key];
    }
    return count;
  };
  now[0x7A] = true;   // F11
  CHECK(held.Read(now, down) == std::vector<int>{0x7A});   // at the start as after a flight
  CHECK(presses() == 0);
  CHECK(held.Read(now, down).empty());
  CHECK(presses() == 0);
  for (bool& key : down) key = false;   // the editor let go of everything
  held.Away();
  now['K'] = true;
  CHECK(held.Read(now, down) == (std::vector<int>{'K', 0x7A}));
  CHECK(presses() == 0);
  now['K'] = false;
  CHECK(held.Read(now, down).empty());
  CHECK(presses() == 0);
  now['K'] = true;    // let go of and pressed again: this one counts
  CHECK(held.Read(now, down).empty());
  CHECK(presses() == 1);
}

// Pressed after the flight and before the editor's first frame: that press counts, what was held in the flight does not.
void TestAPressRightAfterAFlightCounts() {
  KeyTaps taps;
  taps.Down(At('E', 1));
  taps.ForgetHeld();   // the flight starts
  CHECK(taps.Held().empty());
  taps.Down(At('K', 5));   // it is over
  CHECK(taps.Held() == std::vector<int>{'K'});
  HeldKeys held;
  bool now[256] = {}, down[256] = {};
  now['E'] = now['K'] = true;
  CHECK(held.Read(now, down, taps.Held()) == std::vector<int>{'E'});
  CHECK(down['E'] && !down['K']);
  taps.Up('E');
  taps.Up('K');
  CHECK(taps.Take().size() == 1);
}

void TestShiftHeldFromBeforeStillCounts() {
  HeldKeys held;
  bool now[256] = {}, down[256] = {};
  now[0x10] = now[0xA0] = now[0xA3] = now[0xA4] = true;
  CHECK(held.Read(now, down).empty());
  CHECK(!down[0xA0] && !down[0xA3]);
}

}  // namespace

int main() {
  TestAPressBetweenTwoFramesIsGivenOnce();
  TestAPressAFrameSawIsNotGivenAgain();
  TestAKeyStillHeldIsNoTap();
  TestTheOrderIsKeptAndWhatWasHeldWithIt();
  TestThereIsAnEndToIt();
  TestTheClockGoesRound();
  TestAKeyHeldFromBeforeIsNoPress();
  TestAPressRightAfterAFlightCounts();
  TestShiftHeldFromBeforeStillCounts();
  return test::Finish("key_taps_tests");
}
