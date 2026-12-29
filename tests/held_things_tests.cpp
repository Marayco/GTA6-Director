#include "core/held_things.h"

#include <windows.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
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

// A bag that swings against the hand comes back to the same place again and again.
void TestWhatSwingsIsNone() {
  HeldLog log;
  for (int k = 0; k <= 400; ++k) {
    HeldThing thing = Thing(kPhone);
    thing.offset[0] = 0.2f * std::sin(static_cast<float>(k) * 0.05f / 0.9f * 6.2831853f);
    log.Add(k / 20.0, {thing});
  }
  CHECK(log.Spans(0, 20).empty());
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
  TestAFileKeepsIt();
  TestTheSideInAFile();
  TestJoinedTracksKeepBoth();
  return test::Finish("held_things_tests");
}
