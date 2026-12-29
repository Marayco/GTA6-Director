#include "core/held_things.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/body_channels.h"
#include "core/body_file.h"
#include "core/body_track.h"
#include "core/turn_quat.h"

using namespace gta6d;
namespace fs = std::filesystem;

namespace {

constexpr uint64_t kCigarette = 0xF1234567890ABCDEull, kPhone = 42;

HeldThing Thing(uint64_t model, bool left = false) {
  HeldThing thing;
  thing.model = model;
  thing.bone = left ? 0x89ABCDEFu : 0x12345678u;
  thing.left = left;
  thing.offset[1] = 0.05f;
  thing.rotation[2] = 1.5f;
  return thing;
}

bool Near(double a, double b, double by = 0.02) { return std::fabs(a - b) < by; }

// Twelve seconds, ten looks each: a cigarette in the right hand from 2 s to 6 s, not seen for half a second at 4 s, and a
// phone in the left from 5 s on.
HeldLog ASmoke() {
  HeldLog log;
  for (int k = 0; k <= 120; ++k) {
    std::vector<HeldThing> now;
    if (k >= 20 && k <= 60 && !(k >= 40 && k < 45)) now.push_back(Thing(kCigarette));
    if (k >= 50) now.push_back(Thing(kPhone, true));
    log.Add(k / 10.0, now);
  }
  return log;
}

void TestSameHold() {
  HeldThing moved = Thing(1);
  CHECK(SameHold(Thing(1), moved));
  moved.offset[0] += 0.01f;
  CHECK(SameHold(Thing(1), moved));
  moved.offset[0] += 0.05f;
  CHECK(!SameHold(Thing(1), moved));
  CHECK(!SameHold(Thing(1), Thing(2)) && !SameHold(Thing(1), Thing(1, true)));
  moved = Thing(1);
  moved.rotation[2] += 6.2831853f;   // the same turn
  CHECK(SameHold(Thing(1), moved));
  moved.rotation[2] += 0.5f;
  CHECK(!SameHold(Thing(1), moved));
  // The same turn told by other numbers: over the top.
  HeldThing over = Thing(1);
  over.rotation[0] = 3.14159265f;
  over.rotation[1] = 3.14159265f;
  over.rotation[2] = 1.5f + 3.14159265f;
  CHECK(SameHold(Thing(1), over));
  moved.rotation[2] = NAN;
  CHECK(!SameHold(Thing(1), moved) && !UsableHold(moved));
  HeldThing nowhere = Thing(1);
  nowhere.bone = 0;
  CHECK(!UsableHold(Thing(0)) && !UsableHold(nowhere) && UsableHold(Thing(1, true)));
}

void TestALogOfWhatWasHeld() {
  const std::vector<HeldSpan> spans = ASmoke().Spans(0, 12);
  CHECK(spans.size() == 2);
  if (spans.size() != 2) return;
  CHECK(spans[0].thing.model == kCigarette && Near(spans[0].from, 2) && Near(spans[0].until, 6));   // the short break is none
  CHECK(spans[1].thing.model == kPhone && spans[1].thing.left && Near(spans[1].from, 5) && Near(spans[1].until, 12));
  CHECK(HeldLog().Spans(0, 1).empty());
}

void TestALongBreakIsTwo() {
  HeldLog log;
  for (int k = 0; k <= 60; ++k) log.Add(k / 10.0, k < 20 || k > 40 ? std::vector<HeldThing>{Thing(kCigarette)} : std::vector<HeldThing>{});
  CHECK(log.Spans(0, 0).size() == 2);
}

// Somebody who sits is not followed for a while: no look is no sign that they put it away.
void TestABreakWithoutALookIsNone() {
  HeldLog log;
  for (int k = 0; k <= 700; ++k) {
    if (k <= 100 || k >= 600) log.Add(k / 10.0, {Thing(kCigarette)});
  }
  const std::vector<HeldSpan> spans = log.Spans(0, 70);
  CHECK(spans.size() == 1);
  if (spans.size() == 1) CHECK(Near(spans[0].from, 0) && Near(spans[0].until, 70));
}

void TestWhatOnlyPassedIsNone() {
  HeldLog log;
  for (int k = 0; k <= 30; ++k) log.Add(k / 10.0, k == 9 || k == 10 ? std::vector<HeldThing>{Thing(kCigarette)} : std::vector<HeldThing>{});
  CHECK(log.Spans(0, 0).empty());
}

// One that is not fastened to the hand: the hand moves away under it.
void TestWhatTheHandMovesPastIsNone() {
  HeldLog log;
  for (int k = 0; k <= 30; ++k) {
    HeldThing thing = Thing(kPhone);
    thing.offset[0] = 0.015f * static_cast<float>(k);
    log.Add(k / 10.0, {thing});
  }
  for (const HeldSpan& span : log.Spans(0, 0)) CHECK(span.until - span.from < 0.6);
}

void TestTwoAtOnceAreTwo() {
  HeldLog log;
  for (int k = 0; k <= 30; ++k) log.Add(k / 10.0, {Thing(kPhone), Thing(kPhone)});
  CHECK(log.Spans(0, 0).size() == 2);
}

// Somebody walks past a lot before they take something: that is there all the same.
void TestWhatPassedLeavesRoom() {
  HeldLog log;
  for (int k = 0; k < 1000; ++k) log.Add(k / 10.0, {Thing(static_cast<uint64_t>(k) + 100)});
  for (int k = 1000; k <= 1050; ++k) log.Add(k / 10.0, {Thing(kPhone)});
  const std::vector<HeldSpan> spans = log.Spans(0, 105);
  CHECK(spans.size() == 1);
  if (spans.size() == 1) CHECK(spans[0].thing.model == kPhone && Near(spans[0].from, 100) && Near(spans[0].until, 105));
}

// Where a thing is that swings: metres to each side, and seconds there and back.
HeldThing Swings(double seconds, double by = 0.2, double takes = 0.9) {
  HeldThing thing = Thing(kPhone);
  thing.offset[0] = static_cast<float>(by * std::sin(seconds / takes * 6.283185307));
  return thing;
}

// A bag that swings against the hand comes back to the same place again and again. Also for whoever is looked at less often, as with
// many people around, and where it swings by little.
void TestWhatSwingsIsNone() {
  for (const double apart : {0.031, 0.05, 0.1, 0.25, 0.3, 0.31, 0.6}) {
    HeldLog wide, narrow;
    for (int k = 0; k * apart <= 20; ++k) {
      wide.Add(k * apart, {Swings(k * apart)});
      narrow.Add(k * apart, {Swings(k * apart, 0.02, 0.5)});
    }
    CHECK(wide.Spans(0, 20).empty());
    if (apart <= 0.1) CHECK(narrow.Spans(0, 20).empty());   // looked at less often it may well seem to hang still
  }
}

// One who is looked at every two seconds only.
void TestSeldomLooks() {
  HeldLog log;
  for (int k = 0; k <= 10; ++k) log.Add(k * 2.0, k == 5 ? std::vector<HeldThing>{} : std::vector<HeldThing>{Thing(kPhone)});
  const std::vector<HeldSpan> spans = log.Spans(0, 20);
  CHECK(spans.size() == 1);
  if (spans.size() == 1) CHECK(Near(spans[0].from, 0) && Near(spans[0].until, 20));
}

// The first look is a little after the track begins, and the last a little before it ends.
void TestTheEndsOfATrack() {
  HeldLog log;
  for (int k = 0; k <= 30; ++k) log.Add(1 + k / 10.0, k < 20 ? std::vector<HeldThing>{Thing(kPhone)} : std::vector<HeldThing>{Thing(kCigarette, true)});
  const std::vector<HeldSpan> spans = log.Spans(0.7, 4.4);
  CHECK(spans.size() == 2);
  if (spans.size() != 2) return;
  CHECK(Near(spans[0].from, 0.7) && Near(spans[0].until, 2.9) && Near(spans[1].from, 3) && Near(spans[1].until, 4.4));
}

// A weapon in a vehicle: the one it is counts, not where it sits. Another one is another.
void TestAWeaponOnASeat() {
  HeldThing pistol, rifle;
  pistol.weapon = 5;
  rifle.weapon = 6;
  CHECK(UsableHold(pistol) && SameHold(pistol, pistol) && !SameHold(pistol, rifle) && !SameHold(pistol, Thing(5)));
  HeldLog log;
  for (int k = 0; k <= 60; ++k) log.Add(k / 10.0, {k < 30 ? pistol : rifle});
  const std::vector<HeldSpan> spans = log.Spans(0, 6);
  CHECK(spans.size() == 2);
  if (spans.size() == 2) CHECK(spans[0].thing.weapon == 5 && Near(spans[0].until, 2.9) && spans[1].thing.weapon == 6 && Near(spans[1].from, 3));
}

void TestTheMeanOfTheLooks() {
  HeldLog log;
  for (int k = 0; k <= 100; ++k) {
    HeldThing thing = Thing(kPhone);
    thing.offset[0] = k % 2 ? 0.008f : -0.008f;
    thing.rotation[0] = k % 2 ? 0.05f : -0.05f;
    log.Add(k / 10.0, {thing});
  }
  const std::vector<HeldSpan> spans = log.Spans(0, 0);
  CHECK(spans.size() == 1);
  if (spans.size() == 1) {
    CHECK(Near(spans[0].thing.offset[0], 0, 0.001) && Near(spans[0].thing.offset[1], 0.05, 0.001));
    CHECK(Near(spans[0].thing.rotation[0], 0, 0.005) && Near(spans[0].thing.rotation[2], 1.5, 0.005));
  }
}

void TestNoMoreThanATrackCanHave() {
  HeldLog log;
  for (int k = 0; k < 2000; ++k) log.Add(k, {Thing(static_cast<uint64_t>(k / 2) + 1)});
  CHECK(log.Spans(0, 0).size() <= kMostHeld);
}

void TestWhatIsShown() {
  const std::vector<HeldSpan> spans = ASmoke().Spans(0, 12);
  CHECK(HeldAt(spans, 0.5, 1).empty());
  std::vector<HeldShown> shown = HeldAt(spans, 1.5, 1);   // half a second before it
  CHECK(shown.size() == 1 && !shown[0].now && shown[0].index == 0);
  shown = HeldAt(spans, 5.5, 1);
  CHECK(shown.size() == 2 && shown[0].now && shown[1].now);
  shown = HeldAt(spans, 7, 1);
  CHECK(shown.size() == 1 && shown[0].now && shown[0].index == 1);
  CHECK(HeldAt(spans, 13, 1).empty() && HeldAt({}, 1, 1).empty());
}

// --- the same thing, held in another way -------------------------------------------------------------------------------

// Thing(kPhone) as somebody takes it otherwise: 5 cm on, turned, by another bone, in the other hand, on the body.
std::vector<HeldThing> OtherWays() {
  std::vector<HeldThing> ways(5, Thing(kPhone));
  ways[0].offset[0] += 0.05f;
  ways[1].rotation[2] += 0.6f;
  ways[2].bone = 0x77777777u;
  ways[3] = Thing(kPhone, true);
  ways[4].body = true;
  return ways;
}
HeldThing Moved(float by) {
  HeldThing thing = Thing(kPhone);
  thing.offset[0] = by;
  return thing;
}

// How many of `model` are there at a second. A director before 0.3.0 goes by the first rule, written down here as it had it.
int ThereIn029(const std::vector<HeldSpan>& spans, double seconds, uint64_t model) {
  int there = 0;
  for (const HeldSpan& span : spans) there += seconds <= span.until + 0.05 && seconds >= span.from && span.thing.model == model ? 1 : 0;
  return there;
}
int There(const std::vector<HeldSpan>& spans, double seconds, uint64_t model) {
  int there = 0;
  for (const HeldShown& one : HeldAt(spans, seconds, 3)) there += one.now && spans[static_cast<size_t>(one.index)].thing.model == model ? 1 : 0;
  return there;
}
// Whether there are `many` at every moment from one second to the other: at the pictures of a film, with its samples between, and
// where one span goes over into another.
bool AllAlong(const std::vector<HeldSpan>& spans, double from, double until, int many = 1, uint64_t model = kPhone) {
  std::vector<double> moments;
  for (const int fps : {24, 30, 60, 1000}) {
    for (int k = 0; k <= (until - from) * fps; ++k) moments.push_back(from + static_cast<double>(k) / fps);
  }
  for (const HeldSpan& span : spans) {
    for (const double at : {span.from, span.from - 1e-12, span.from - 1e-9, span.from + 1e-9, span.until, span.until + 0.05}) {
      if (at >= from && at <= until) moments.push_back(at);
    }
  }
  for (const double at : moments) {
    if (There(spans, at, model) == many && ThereIn029(spans, at, model) == many) continue;
    std::printf("at %.9f s there are %d, and %d for a director before 0.3.0\n", at, There(spans, at, model), ThereIn029(spans, at, model));
    return false;
  }
  return true;
}
bool AsInAFile(const std::vector<HeldSpan>& spans) {
  return std::all_of(spans.begin(), spans.end(), [](const HeldSpan& span) { return span.until > span.from; });
}

// Somebody else, looked at four times a second, and the person's own character, at every second tick: the thing is there as they
// take it otherwise, once and not twice.
void TestAnotherGripLeavesNoGap() {
  for (const double apart : {0.031, 0.05, 0.25, 0.77}) {
    for (const HeldThing& other : OtherWays()) {
      const double begins = other.left ? 5000 : 0;   // also late in a long recording
      HeldLog log;
      double changes = -1;
      for (int k = 0; k * apart <= 8; ++k) {
        const bool now = k * apart >= 3;
        if (now && changes < 0) changes = begins + k * apart;
        log.Add(begins + k * apart, {now ? other : Thing(kPhone)});
      }
      const std::vector<HeldSpan> spans = log.Spans(begins, begins + 8);
      CHECK(spans.size() == 2 && AsInAFile(spans) && AllAlong(spans, begins, begins + 8));
      if (spans.size() == 2) CHECK(SameHold(spans[0].thing, Thing(kPhone)) && SameHold(spans[1].thing, other) && spans[1].from == changes);
    }
  }
}

// What is brief on its own is part of the whole: the first moment of a carry, the last one, three grips one after the other.
void TestAPartOfACarryIsNotPassingBy() {
  const auto held = [](double apart, const std::vector<std::pair<int, float>>& looks) {
    HeldLog log;
    int k = 0;
    for (const auto& [many, by] : looks) {
      for (int i = 0; i < many; ++i) log.Add(k++ * apart, {Moved(by)});
    }
    log.Add(k++ * apart, {});
    log.Add(k * apart + 2, {});
    return log.Spans(0, 100);
  };
  std::vector<HeldSpan> spans = held(0.1, {{3, 0.0f}, {3, 0.1f}});   // 0.2 s each, and half a second together
  CHECK(spans.size() == 2 && AllAlong(spans, 0, 0.5));
  spans = held(0.05, {{6, 0.0f}, {6, 0.1f}, {6, 0.2f}});
  CHECK(spans.size() == 3 && AllAlong(spans, 0, 0.85));
  spans = held(0.05, {{3, 0.0f}, {100, 0.1f}, {3, 0.2f}});
  CHECK(spans.size() == 3 && AllAlong(spans, 0, 5.25));
  spans = held(0.5, {{1, 0.0f}, {6, 0.1f}});   // seen once in the first one
  CHECK(spans.size() == 2 && AllAlong(spans, 0, 3));
  spans = held(0.05, {{1, 0.0f}, {40, 0.1f}});   // ... which was over before it could be shown
  CHECK(spans.size() == 1 && AllAlong(spans, 0, 2));
  // Seen once in passing from one to the other, by one who looks at every second tick: too short to be shown, and no gap.
  spans = held(0.031, {{50, 0.0f}, {1, 0.05f}, {50, 0.1f}, {1, 0.2f}});
  CHECK(spans.size() == 2 && AsInAFile(spans) && AllAlong(spans, 0, 101 * 0.031));
  spans = held(0.05, {{50, 0.0f}, {2, 0.1f}, {2, 0.2f}, {50, 0.3f}});   // two in a fifth of a second: nobody can see them
  CHECK(spans.size() == 2 && AllAlong(spans, 0, 103 * 0.05));
  CHECK(held(0.1, {{2, 0.0f}, {2, 0.1f}}).empty());   // 0.3 s in all
}

// One crate is put down and another one taken: the hands are empty at one look at least, and are in the film.
void TestPutDownAndTakenUpIsTwo() {
  for (const double apart : {0.05, 0.25}) {
    HeldLog log;
    for (int k = 0; k <= 40; ++k) log.Add(k * apart, k < 20 ? std::vector<HeldThing>{Moved(0)} : k == 20 ? std::vector<HeldThing>{} : std::vector<HeldThing>{Moved(0.3f)});
    const std::vector<HeldSpan> spans = log.Spans(0, 40 * apart);
    CHECK(spans.size() == 2);
    if (spans.size() == 2) CHECK(spans[0].until == 19 * apart && spans[1].from == 21 * apart && There(spans, 20.5 * apart, kPhone) == 0);
  }
  // Another thing is another thing, at whatever look.
  HeldLog log;
  for (int k = 0; k <= 40; ++k) log.Add(k / 4.0, {Thing(k < 20 ? kPhone : kCigarette)});
  const std::vector<HeldSpan> spans = log.Spans(0, 10);
  CHECK(spans.size() == 2);
  if (spans.size() == 2) CHECK(spans[0].until == 4.75 && spans[1].from == 5);
}

// The looks between that could not tell what is in the hands never come to the log (core/worn_things.h HandsTold).
void TestALookThatCouldNotTell() {
  HeldLog log;
  for (int k = 0; k <= 40; ++k) {
    if (k < 20 || k > 22) log.Add(k / 4.0, {Moved(k < 20 ? 0.0f : 0.3f)});
  }
  const std::vector<HeldSpan> spans = log.Spans(0, 10);
  CHECK(spans.size() == 2 && AllAlong(spans, 0, 10));
}

// Two alike: each goes on in its own hand, and where one is put away as the other is taken otherwise, one alone does.
void TestTwoAlikeTakenOtherwise() {
  HeldThing right = Thing(kPhone), left = Thing(kPhone, true);
  right.offset[0] = left.offset[0] = 0.3f;
  HeldLog both, one;
  for (int k = 0; k <= 40; ++k) {
    both.Add(k / 4.0, k < 20 ? std::vector<HeldThing>{Thing(kPhone), Thing(kPhone, true)} : std::vector<HeldThing>{left, right});
    one.Add(k / 4.0, k < 20 ? std::vector<HeldThing>{Thing(kPhone), Thing(kPhone, true)} : std::vector<HeldThing>{left});
  }
  std::vector<HeldSpan> spans = both.Spans(0, 10);
  CHECK(spans.size() == 4 && AllAlong(spans, 0, 10, 2));
  spans = one.Spans(0, 10);
  CHECK(spans.size() == 3 && AllAlong(spans, 0, 4.75, 2) && AllAlong(spans, 5, 10, 1));
  for (const HeldSpan& span : spans) {
    if (span.from == 0) CHECK(span.thing.left ? span.until > 4.9 : span.until == 4.75);
  }
}

// It swings for a while and is then held: nothing of it takes room, and nothing is missing.
void TestItSwingsAndIsThenHeld() {
  HeldLog log;
  for (int k = 0; k <= 700; ++k) {
    const float swings = 0.2f * std::sin(static_cast<float>(k) * 0.05f / 0.9f * 6.2831853f);
    log.Add(k / 20.0, {Moved(k < 100 || k > 600 ? 0.0f : 0.4f + swings)});
  }
  const std::vector<HeldSpan> spans = log.Spans(0, 35);
  CHECK(spans.size() <= 4 && AllAlong(spans, 0, 35));
  // It hangs still for a moment on each side and is seen three times between, each time in another place: the two sides are enough.
  HeldLog slowly;
  for (int k = 0; k <= 240; ++k) slowly.Add(k / 4.0, {Swings(k / 4.0, 0.1, 3)});
  const std::vector<HeldSpan> sides = slowly.Spans(0, 60);
  CHECK(sides.size() <= 45 && AllAlong(sides, 0, 60));
}

// It swings elsewhere on them than where it is held: a bag is in the hand, and then on the back and swings there, or the other way
// round. It is there all along, and at every look where that saw it: the hand has it no longer than it was there.
void TestItSwingsElsewhere() {
  for (const double apart : {0.05, 0.25, 0.6}) {
    for (const bool first : {false, true}) {
      const int all = static_cast<int>(62 / apart);
      const auto in_the_hand = [&](int k) { return (first ? all - k : k) * apart < 2; };
      HeldLog log;
      for (int k = 0; k <= all; ++k) {
        HeldThing bag = in_the_hand(k) ? Thing(kPhone) : Swings(k * apart);
        bag.body = !in_the_hand(k);
        log.Add(k * apart, {bag});
      }
      const std::vector<HeldSpan> spans = log.Spans(0, all * apart);
      CHECK(spans.size() == 2 && AsInAFile(spans) && AllAlong(spans, 0, all * apart));
      bool right = true;
      for (int k = 0; k <= all; ++k) {
        for (const HeldShown& one : HeldAt(spans, k * apart, 0)) right = right && spans[static_cast<size_t>(one.index)].thing.body == !in_the_hand(k);
      }
      CHECK(right);
    }
  }
}

// From one hand into the other, and on the way it is on the body and in the other hand for some moments each: no gap, and never in a
// hand that did not have it at the look before or after.
void TestItSwingsFromHandToHand() {
  std::vector<HeldThing> looks(40, Thing(kPhone));
  for (int k = 0; k < 40; ++k) {
    looks.push_back(Swings(k * 0.05));
    looks.back().body = true;
  }
  for (int k = 0; k < 30; ++k) {
    looks.push_back(Swings(k * 0.05));
    looks.back().left = true;
  }
  looks.insert(looks.end(), 40, Thing(kPhone, true));
  HeldLog log;
  for (size_t k = 0; k < looks.size(); ++k) log.Add(static_cast<double>(k) * 0.05, {looks[k]});
  const std::vector<HeldSpan> spans = log.Spans(0, 7.45);
  CHECK(spans.size() == 3 && AsInAFile(spans) && AllAlong(spans, 0, 7.45));
  if (spans.size() == 3) {
    CHECK(!spans[0].thing.left && !spans[0].thing.body && spans[1].thing.body && spans[2].thing.left);
    CHECK(Near(spans[1].from, 2) && Near(spans[2].from, 4));
  }
}

// Two hundred carries, each with a moment in which it was taken up otherwise. A track has no room for both parts of all, but for
// every carry: before one is left out the parts are fewer.
void TestTheRoomForCarriesInParts() {
  HeldLog log;
  for (int k = 0; k < 200 * 40; ++k) {
    const int in_it = k % 40;
    std::vector<HeldThing> now;
    if (in_it < 25) now.push_back(Thing(kPhone + static_cast<uint64_t>(k / 40)));
    if (in_it < 5) now.back().offset[0] = 0.3f;
    log.Add(k / 10.0, now);
  }
  const std::vector<HeldSpan> spans = log.Spans(0, 800);
  CHECK(spans.size() == kMostHeld && AsInAFile(spans));
  bool all = true;
  for (int i = 0; i < 200; ++i) all = all && AllAlong(spans, i * 4, i * 4 + 2.4, 1, kPhone + static_cast<uint64_t>(i));
  CHECK(all);
  // A bag on the back beside so many carries stays there: the parts are fewer by one more.
  HeldLog beside;
  for (int k = 0; k < 130 * 30; ++k) {
    std::vector<HeldThing> now;
    if (k % 30 < 20) now.push_back(Thing(kPhone + static_cast<uint64_t>(k / 30)));
    if (k % 30 < 3) now.back().offset[0] = 0.3f;
    now.push_back(Thing(kCigarette));
    now.back().body = true;
    beside.Add(k / 10.0, now);
  }
  const std::vector<HeldSpan> with_a_bag = beside.Spans(0, 390);
  CHECK(with_a_bag.size() == kMostHeld && AllAlong(with_a_bag, 0, 390, 1, kCigarette));
  all = true;
  for (int i = 0; i < 130; ++i) all = all && AllAlong(with_a_bag, i * 3, i * 3 + 1.9, 1, kPhone + static_cast<uint64_t>(i));
  CHECK(all);
  // The same on the body, where there is room for fewer.
  std::vector<HeldSpan> worn;
  for (int i = 0; i < 40; ++i) {
    HeldThing bag = Thing(100 + static_cast<uint64_t>(i));
    bag.body = true;
    worn.push_back({bag, i * 10.0, i * 10.0 + 2 - 0.05});
    bag.offset[0] = 0.3f;
    worn.push_back({bag, i * 10.0 + 2, i * 10.0 + 9});
  }
  CutToRoom(&worn);
  CHECK(worn.size() == kMostWornHeld);
  all = true;
  for (int i = 0; i < 40; ++i) all = all && There(worn, i * 10.0 + 1, 100 + static_cast<uint64_t>(i)) == 1 && There(worn, i * 10.0 + 8, 100 + static_cast<uint64_t>(i)) == 1;
  CHECK(all);
}

BodyFile AFile(bool held) {
  BodyFile file;
  file.tracks.resize(2);
  for (size_t t = 0; t < 2; ++t) {
    BodyTrack& track = file.tracks[t];
    track.model = 1000 + t;
    track.feet_below = 0.98f;
    BodyWriter writer(&track);
    BodyLayout layout;
    layout.groups = {{11, 1}};
    for (int i = 0; i < 90; ++i) {
      BodyBone bone;
      bone.turn[0] = std::sin(static_cast<float>(i) * 0.01f);
      bone.turn[3] = std::cos(static_cast<float>(i) * 0.01f);
      bone.turn_is = BodyIs::Value;
      writer.Add(static_cast<double>(t) * 3 + i / 30.0, layout, BodyBone{}, &bone, 1);
    }
    writer.Finish();
  }
  if (held) {
    file.tracks[1].held = ASmoke().Spans(0, 12);
    file.tracks[1].held.back().thing.weapon = 77;
  }
  return file;
}

void TestAFileKeepsIt() {
  const fs::path folder = fs::temp_directory_path() / "gta6d-held-things";
  std::error_code code;
  fs::remove_all(folder, code);
  std::string id, plain, error;
  CHECK(WriteBodyFile(folder, AFile(true), &id, &error) && WriteBodyFile(folder, AFile(false), &plain, &error));
  CHECK(id != plain);
  BodyFile back;
  CHECK(ReadBodyFile(BodyPathIn(folder, id), &back, &error));
  CHECK(back.tracks.size() == 2 && back.tracks[0].held.empty() && back.tracks[1].held.size() == 2);
  if (back.tracks.size() == 2 && back.tracks[1].held.size() == 2) {
    CHECK(SameHold(back.tracks[1].held[0].thing, Thing(kCigarette)) && Near(back.tracks[1].held[0].until, 6));
    CHECK(back.tracks[1].held[1].thing.weapon == 77 && back.tracks[1].held[1].thing.left && back.tracks[1].held[1].thing.model == kPhone);
  }
  CHECK(BodyIdOf(back) == id);
  CHECK(ReadBodyFile(BodyPathIn(folder, plain), &back, &error) && back.tracks.size() == 2 && back.tracks[1].held.empty());
  // One without anything held is what an earlier director reads too.
  const auto version = [&](const std::string& of) {
    std::ifstream in(BodyPathIn(folder, of), std::ios::binary);
    char start[12] = {};
    in.read(start, sizeof start);
    uint32_t is = 0;
    std::memcpy(&is, start + 8, 4);
    return is;
  };
  CHECK(version(plain) == 1 && version(id) == 2);
  // Cut short, it is no file.
  fs::resize_file(BodyPathIn(folder, id), fs::file_size(BodyPathIn(folder, id)) - 20, code);
  CHECK(!ReadBodyFile(BodyPathIn(folder, id), &back, &error));
  fs::remove_all(folder, code);
}

// The one number of the file that says where a thing is: an older director takes all but 0 for the left hand's.
void TestTheSideInAFile() {
  const fs::path folder = fs::temp_directory_path() / "gta6d-held-side";
  std::error_code code;
  fs::remove_all(folder, code);
  BodyFile file = AFile(false);
  HeldThing on_the_body = Thing(kPhone);
  on_the_body.body = true;
  file.tracks[1].held = {{Thing(kCigarette), 0, 1}, {Thing(kCigarette, true), 0, 1}, {on_the_body, 0, 1}};
  std::string id, error;
  CHECK(WriteBodyFile(folder, file, &id, &error));
  std::vector<uint32_t> sides;
  {
    std::ifstream in(BodyPathIn(folder, id), std::ios::binary);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    constexpr size_t kEach = 60, kSideAt = 12;   // of a span, the last three of the file
    for (size_t k = 3; k > 0 && bytes.size() > 3 * kEach; --k) {
      uint32_t side = 9;
      std::memcpy(&side, bytes.data() + bytes.size() - k * kEach + kSideAt, 4);
      sides.push_back(side);
    }
  }
  CHECK((sides == std::vector<uint32_t>{0, 1, 2}));
  BodyFile back;
  CHECK(ReadBodyFile(BodyPathIn(folder, id), &back, &error) && back.tracks.size() == 2 && back.tracks[1].held.size() == 3);
  if (back.tracks.size() == 2 && back.tracks[1].held.size() == 3) {
    const auto is = [&](size_t i) { return back.tracks[1].held[i].thing; };
    CHECK(!is(0).left && !is(0).body && is(1).left && !is(1).body && !is(2).left && is(2).body);
  }
  fs::remove_all(folder, code);
}

void TestJoinedTracksKeepBoth() {
  BodyFile file = AFile(true);
  file.tracks[0].held = {{Thing(7), 0.5, 1.5}};
  JoinTracks(&file.tracks, {1, 0});
  CHECK(file.tracks[1].held.size() == 3 && file.tracks[0].held.empty());
  if (file.tracks[1].held.size() == 3) CHECK(file.tracks[1].held[0].thing.model == 7);
}

}  // namespace

int main() {
  TestSameHold();
  TestALogOfWhatWasHeld();
  TestALongBreakIsTwo();
  TestABreakWithoutALookIsNone();
  TestWhatOnlyPassedIsNone();
  TestWhatTheHandMovesPastIsNone();
  TestTwoAtOnceAreTwo();
  TestWhatPassedLeavesRoom();
  TestWhatSwingsIsNone();
  TestSeldomLooks();
  TestTheEndsOfATrack();
  TestAWeaponOnASeat();
  TestTheMeanOfTheLooks();
  TestNoMoreThanATrackCanHave();
  TestWhatIsShown();
  TestAnotherGripLeavesNoGap();
  TestAPartOfACarryIsNotPassingBy();
  TestPutDownAndTakenUpIsTwo();
  TestALookThatCouldNotTell();
  TestTwoAlikeTakenOtherwise();
  TestItSwingsAndIsThenHeld();
  TestItSwingsElsewhere();
  TestItSwingsFromHandToHand();
  TestTheRoomForCarriesInParts();
  TestAFileKeepsIt();
  TestTheSideInAFile();
  TestJoinedTracksKeepBoth();
  return test::Finish("held_things_tests");
}
