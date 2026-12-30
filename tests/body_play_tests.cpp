#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/actor_copy.h"
#include "core/body_file.h"
#include "core/body_play.h"
#include "core/film_io.h"
#include "core/lies_on.h"
#include "core/performance_carry.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/ride.h"
#include "core/trim.h"

using namespace gta6d;

namespace {

constexpr char kFile[] = "0123456789abcdef";
constexpr float kPi = 3.14159265f;
constexpr float kFeetBelow = 0.98f;   // a body's middle over its feet

Item NewItem(int id, ItemKind kind, const char* name) {
  Item item;
  item.id = id;
  item.kind = kind;
  item.name = name;
  return item;
}

// Someone who walks in a bow for `seconds`: where they are at a moment, and the way they face.
WalkPoint BowAt(double t) { return {static_cast<float>(-1850 + 5 * std::sin(t * 0.3)), 4.0f, static_cast<float>(1921 - 5 * std::cos(t * 0.3))}; }
float BowHeading(double t) { return static_cast<float>(-t * 0.3 - 0.5 * 3.14159265358979); }

BodyBone BodyOf(double t) {
  BodyBone body;
  const WalkPoint at = BowAt(t);
  for (size_t i = 0; i < 3; ++i) body.place[i] = at[i];
  body.place[1] += kFeetBelow;
  const float half = BowHeading(t) * 0.5f;
  body.turn[1] = std::sin(half);
  body.turn[3] = std::cos(half);
  body.turn_is = body.place_is = BodyIs::Value;
  return body;
}

// The bone's turn says the track's second: five degrees each.
BodyTrack TrackOver(const std::vector<BodyStretch>& stretches) {
  BodyTrack track;
  track.feet_below = kFeetBelow;
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups = {{1, 1}};
  for (const BodyStretch& one : stretches) {
    for (double t = one.from; t <= one.until + 1e-9; t += 1 / 30.0) {
      BodyBone bone;
      bone.turn[1] = std::sin(static_cast<float>(t * 2.5) * kPi / 180);
      bone.turn[3] = std::cos(static_cast<float>(t * 2.5) * kPi / 180);
      bone.turn_is = BodyIs::Value;
      writer.Add(t, layout, BodyOf(t), &bone, 1);
    }
  }
  writer.Finish();
  return track;
}
double SecondOf(const BodyBone& bone) { return std::atan2(bone.turn[1], bone.turn[3]) * 180 / kPi / 2.5; }

std::vector<BodySample> Samples(double from, double until) {
  std::vector<BodySample> samples;
  for (double t = from; t <= until + 1e-9; t += 1 / 60.0) {
    BodySample sample;
    sample.seconds = t;
    sample.place = BowAt(t);
    sample.heading = BowHeading(t);
    samples.push_back(sample);
  }
  return samples;
}

Item Walker(double seconds, int start = 0) {
  Item actor = NewItem(5, ItemKind::Actor, "You");
  const WalkPoint at = BowAt(0);
  for (size_t i = 0; i < 3; ++i) actor.position[i] = at[i];
  actor.heading = BowHeading(0) * 180 / kPi;
  actor.marked = actor.faced = true;
  Walk walk;
  walk.start = start;
  walk.name = "Recording 1";
  walk.take = KeysOfBody(Samples(0, seconds));
  walk.body.file = kFile;
  actor.walks.push_back(walk);
  return actor;
}

std::vector<WalkBlock> BlocksOf(const Item& actor, int fps = 60) { return WalkBlocksOf(actor, fps, MeasuredGaits()); }

void TestATakePlaysItsBody() {
  const BodyTrack track = TrackOver({{0.1, 10}});
  const auto all = [&](const BodyUse&) { return &track; };
  Item actor = Walker(10, 60);
  std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, all);
  CHECK(spans.size() == 1 && spans[0].walk == 0);
  CHECK(std::fabs(spans[0].from - 60) < 1e-6 && std::fabs(spans[0].until - 660) < 0.01);
  BodyMoment now = RealBodyAt(actor, spans, 360, 60);
  CHECK(now.inside && now.body == 1 && now.upper == 1 && now.face == 1 && std::fabs(now.seconds - 5) < 1e-6);
  // Into it and out of it over a quarter of a second, the first and the last pose held.
  now = RealBodyAt(actor, spans, 60 - 7.5, 60);
  CHECK(!now.inside && std::fabs(now.body - 0.5f) < 1e-4f && now.seconds == spans[0].at);
  now = RealBodyAt(actor, spans, 660 + 7.5, 60);
  CHECK(!now.inside && std::fabs(now.body - 0.5f) < 1e-3f && std::fabs(now.seconds - 10) < 1e-3);
  CHECK(!RealBodyAt(actor, spans, 40, 60).any() && !RealBodyAt(actor, spans, 700, 60).any());
  // Switched off, without its file, and an old take: walked again.
  CHECK(HasRealMovement(actor));
  actor.walks[0].body.on = false;
  CHECK(!HasRealMovement(actor));
  CHECK(BodySpansOf(actor, BlocksOf(actor), 60, all).empty());
  actor.walks[0].body.on = true;
  CHECK(BodySpansOf(actor, BlocksOf(actor), 60, [](const BodyUse&) { return nullptr; }).empty());
  actor.walks[0].body = BodyUse{};
  CHECK(BodySpansOf(actor, BlocksOf(actor), 60, all).empty());
}

void TestWhatWasNotSeenIsWalked() {
  const BodyTrack track = TrackOver({{0, 3}, {6, 10}});
  const Item actor = Walker(10);
  const std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, [&](const BodyUse&) { return &track; });
  CHECK(spans.size() == 2);
  if (spans.size() != 2) return;
  CHECK(std::fabs(spans[0].until - 180) < 1 && std::fabs(spans[1].from - 360) < 1 && std::fabs(spans[1].at - 6) < 0.01);
  CHECK(!RealBodyAt(actor, spans, 270, 60).any());
  CHECK(RealBodyAt(actor, spans, 355, 60).span == 1 && !RealBodyAt(actor, spans, 355, 60).inside);
}

// Somebody on a bench, seen there until the third second and again from the ninth, whose way went `metres` off in between.
std::vector<BodySpan> OnTheBench(float metres, float from = 0) {
  BodyTrack track;
  track.feet_below = kFeetBelow;
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups = {{1, 1}};
  const auto sits = [&](double begins, double ends) {
    for (double t = begins; t <= ends + 1e-9; t += 0.1) {
      BodyBone body, hips;
      body.place[0] = 10;
      body.place[1] = 4 + kFeetBelow;
      body.turn[3] = 1;
      hips.turn[0] = std::sin(25 * kPi / 180);   // leans back
      hips.turn[3] = std::cos(25 * kPi / 180);
      body.turn_is = body.place_is = hips.turn_is = BodyIs::Value;
      writer.Add(t, layout, body, &hips, 1);
    }
  };
  sits(0, 3);
  sits(9, 12);
  writer.Finish();
  CHECK(track.seen.size() == 1);
  Item actor = NewItem(5, ItemKind::Actor, "You");
  actor.marked = actor.faced = true;
  actor.passing = true;     // one the person played leans back there on, after the take too
  actor.position[0] = 30;   // the take is played elsewhere, and turned
  actor.heading = 90;
  Walk walk;
  walk.name = "Recording 1";
  for (const auto& [seconds, off] : {std::pair<float, float>{0.0f, 0.0f}, {4.0f, 0.0f}, {6.0f, metres}, {8.0f, 0.0f}, {12.0f, 0.0f}}) {
    if (seconds < from) continue;
    BodyKey key;
    key.seconds = seconds - from;
    key.place = {10 + off, 4, 0};
    walk.take.push_back(key);
  }
  walk.body.file = kFile;
  walk.body.from = from;
  actor.walks.push_back(walk);
  return BodySpansOf(actor, BlocksOf(actor), 60, [&](const BodyUse&) { return &track; });
}

void TestWhoGotUpMeanwhileWalks() {
  CHECK(OnTheBench(0).size() == 1);
  CHECK(OnTheBench(0.2f).size() == 1);   // moved about on it
  const std::vector<BodySpan> walks = OnTheBench(3);
  CHECK(walks.size() == 2);
  if (walks.size() != 2) return;
  CHECK(std::fabs(walks[0].until - 180) < 1 && std::fabs(walks[1].from - 540) < 1 && std::fabs(walks[1].at - 9) < 0.01);
  CHECK(std::fabs(walks[1].until - 720) < 1);
  // A take that begins while they are away.
  const std::vector<BodySpan> later = OnTheBench(3, 4);
  CHECK(later.size() == 1 && std::fabs(later[0].from - 300) < 1);
}

// A performance of the whole body, one of the upper body, a face and a death have what is theirs.
void TestWhatElseMovesTheBody() {
  const BodyTrack track = TrackOver({{0, 10}});
  Item actor = Walker(10);
  const std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, [&](const BodyUse&) { return &track; });
  Clip clip;
  clip.start = 120;
  clip.length = 60;
  actor.clips.push_back(clip);
  CHECK(!RealBodyAt(actor, spans, 150, 60).any());
  CHECK(RealBodyAt(actor, spans, 100, 60).body == 1);
  const float half = RealBodyAt(actor, spans, 120 - 7.5, 60).body;
  CHECK(std::fabs(half - 0.5f) < 1e-4f);
  actor.clips[0].upper_body = true;
  BodyMoment now = RealBodyAt(actor, spans, 150, 60);
  CHECK(now.body == 1 && now.upper == 0 && now.face == 1);
  actor.clips.clear();
  actor.faces.push_back({200, "Faces/a/b"});
  CHECK(RealBodyAt(actor, spans, 150, 60).face == 1 && RealBodyAt(actor, spans, 250, 60).face == 0 && RealBodyAt(actor, spans, 250, 60).upper == 1);
  actor.faces.clear();
  actor.dies_at = 300;
  CHECK(RealBodyAt(actor, spans, 299, 60).any() && !RealBodyAt(actor, spans, 300, 60).any());
}

void TestTheBodyIsWhereItWas() {
  const BodyTrack track = TrackOver({{0.05, 10}});
  Item actor = Walker(10);
  const auto all = [&](const BodyUse&) { return &track; };
  std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, all);
  BodyReader reader, other;
  BodyPose pose;
  float off = 0, plan_off = 0;
  for (int frame = 6; frame < 600; ++frame) {
    const BodyMoment now = RealBodyAt(actor, spans, frame, 60);
    CHECK(reader.At(track, now.seconds, &pose));
    WalkPoint place{};
    float heading = 0;
    CHECK(BodyPlace(track, &other, actor.walks[0], BlocksOf(actor)[0], spans[0], pose.body, &place, &heading));
    const WalkPoint was = BowAt(now.seconds);
    const Stand plan = StandOf(actor, frame, 60, MeasuredGaits());
    for (size_t i = 0; i < 3; ++i) {
      off = std::max(off, std::fabs(place[i] - was[i]));
      plan_off = std::max(plan_off, std::fabs(place[i] - plan.position[i]));
    }
    CHECK(std::fabs(std::remainder(heading - BowHeading(now.seconds), 2 * kPi)) < 0.005f);
  }
  CHECK(off < 0.002f);
  CHECK(plan_off < 0.03f);   // and never far from where the take has it without its body
  // The take moved elsewhere and turned: the body goes with it.
  actor.position[0] += 100;
  actor.position[2] -= 20;
  actor.heading += 90;
  spans = BodySpansOf(actor, BlocksOf(actor), 60, all);
  off = 0;
  for (int frame = 6; frame < 600; frame += 5) {
    const BodyMoment now = RealBodyAt(actor, spans, frame, 60);
    reader.At(track, now.seconds, &pose);
    WalkPoint place{};
    float heading = 0;
    CHECK(BodyPlace(track, &other, actor.walks[0], BlocksOf(actor)[0], spans[0], pose.body, &place, &heading));
    const Stand plan = StandOf(actor, frame, 60, MeasuredGaits());
    for (size_t i = 0; i < 3; ++i) off = std::max(off, std::fabs(place[i] - plan.position[i]));
    CHECK(std::fabs(std::remainder(heading - plan.heading, 2 * kPi)) < 0.03f);
  }
  CHECK(off < 0.06f);
}

// The first keys of a recording have whoever was not measured yet a whole metre over their feet, and an animal 35 centimetres.
// The track has what was measured: they do not float over the ground by the difference for the whole of the take.
void TestTheFeetAreOnTheGround() {
  const auto height = [](float below, float standard, float raised, float gone, double measured_at = 2.0) {
    BodyTrack track = TrackOver({{0, 10}});
    track.feet_below = below;   // of the body, whose middle is where it is
    Item actor = Walker(10);
    std::vector<BodySample> samples = Samples(0, 10);
    for (BodySample& one : samples) one.place[1] = 4.0f + kFeetBelow - (one.seconds < measured_at ? standard : below);
    Walk& walk = actor.walks[0];
    walk.take = KeysOfBody(samples);
    for (size_t i = 0; i < 3; ++i) actor.position[i] = walk.take.front().place[i];
    actor.position[1] += raised;
    actor.position[0] += gone;
    const std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, [&](const BodyUse&) { return &track; });
    BodyReader reader, other;
    BodyPose pose;
    const BodyMoment now = RealBodyAt(actor, spans, 300, 60);
    WalkPoint place{};
    float heading = 0;
    CHECK(reader.At(track, now.seconds, &pose) && BodyPlace(track, &other, walk, BlocksOf(actor)[0], spans[0], pose.body, &place, &heading));
    CHECK(std::fabs(place[0] - gone - BowAt(5)[0]) < 0.02f);
    return place[1];
  };
  const float middle = 4.0f + kFeetBelow;
  CHECK(std::fabs(height(1.146f, 1.0f, 0, 0) - (middle - 1.146f)) < 0.002f);
  CHECK(std::fabs(height(0.9f, 1.0f, 0, 0) - (middle - 0.9f)) < 0.002f);
  CHECK(std::fabs(height(0.75f, 0.35f, 0, 0) - (middle - 0.75f)) < 0.002f);
  // Put on something by hand they stand as high over it, and elsewhere as over the ground there.
  CHECK(std::fabs(height(1.146f, 1.0f, 0.10f, 0) - (middle - 1.146f + 0.10f)) < 0.012f);
  CHECK(std::fabs(height(1.146f, 1.0f, 0, 30) - (middle - 1.146f)) < 0.012f);
  // Measured from the start, or off by what is no such difference: as the take has them.
  CHECK(std::fabs(height(1.146f, 1.0f, 0, 0, -1) - (middle - 1.146f)) < 0.002f);
  CHECK(std::fabs(height(1.146f, 0.8f, 0, 0) - (middle - 0.8f)) < 0.012f);
}

// Someone who gets out of a vehicle has no place of their own until then: the body is placed by the first pose that has one.
void TestAWalkFromASeat() {
  BodyTrack track;
  track.feet_below = kFeetBelow;
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups = {{1, 1}};
  for (int i = 0; i <= 300; ++i) {
    BodyBone bone;
    bone.turn_is = BodyIs::Value;
    writer.Add(i / 30.0, layout, i <= 150 ? BodyBone{} : BodyOf(i / 30.0), &bone, 1);
  }
  writer.Finish();
  Item actor = Walker(10);
  const WalkPoint out = BowAt(5);
  for (size_t i = 0; i < 3; ++i) actor.position[i] = out[i];
  actor.heading = BowHeading(5) * 180 / kPi;
  actor.walks[0].take = KeysOfBody(Samples(5, 10));
  actor.walks[0].body.from = 5;
  const std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, [&](const BodyUse&) { return &track; });
  CHECK(spans.size() == 1);
  BodyReader reader, other;
  BodyPose pose;
  float off = 0;
  for (int frame = 6; frame < 300; ++frame) {
    const BodyMoment now = RealBodyAt(actor, spans, frame, 60);
    WalkPoint place{};
    float heading = 0;
    CHECK(reader.At(track, now.seconds, &pose));
    CHECK(BodyPlace(track, &other, actor.walks[0], BlocksOf(actor)[0], spans[0], pose.body, &place, &heading));
    const WalkPoint was = BowAt(now.seconds);
    for (size_t i = 0; i < 3; ++i) off = std::max(off, std::fabs(place[i] - was[i]));
  }
  CHECK(off < 0.002f);
}

// Someone who walks for five seconds, falls within one and lies: leaning over at the end when `leans`, else only lower. Their
// track goes on up to `until`.
constexpr double kDies = 5;
WalkPoint FallsAt(double t) {
  WalkPoint at = BowAt(std::min(t, kDies + 1));
  at[1] -= static_cast<float>(0.8 * std::clamp(t - kDies, 0.0, 1.0));
  return at;
}
BodyTrack FallOver(double until, bool leans, double from = 0) {
  BodyTrack track;
  track.feet_below = kFeetBelow;
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups = {{1, 1}};
  for (int i = 0; from + i / 30.0 <= until + 1e-9; ++i) {
    const double t = from + i / 30.0;
    BodyBone body = BodyOf(std::min(t, kDies + 1));
    body.place[1] = FallsAt(t)[1] + kFeetBelow;
    BodyBone bone;
    const float lean = leans ? static_cast<float>(std::clamp(t - kDies, 0.0, 1.0)) * kPi / 4 : 0.0f;
    bone.turn[0] = std::sin(lean);
    bone.turn[3] = std::cos(lean);
    bone.turn_is = BodyIs::Value;
    writer.Add(t, layout, body, &bone, 1);
  }
  writer.Finish();
  return track;
}
Item Falls() {
  Item actor = Walker(kDies, 60);
  actor.passing = true;
  actor.dies_at = 360;
  return actor;
}

void TestTheDeadFallAsTheyDid() {
  const Item actor = Falls();
  BodyReader reader, other;
  BodyPose pose;
  for (const bool leans : {true, false}) {
    const BodyTrack track = FallOver(9, leans);
    CHECK(track.ends == (leans ? BodyEnd::Lies : BodyEnd::Fell));
    const std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, [&](const BodyUse&) { return &track; });
    CHECK(spans.size() == 1 && spans[0].falls);
    float off = 0;
    // On through the fall, and lying from then on, whichever way the playhead comes there.
    for (const int frame : {60, 359, 360, 375, 390, 420, 560, 600, 5000, 380, 361}) {
      const BodyMoment now = RealBodyAt(actor, spans, frame, 60);
      CHECK(now.inside && now.body == 1 && now.face == 1 && now.fallen == (frame >= 360));
      CHECK(std::fabs(now.seconds - std::min(9.0, (frame - 60) / 60.0)) < 1e-3);
      CHECK(reader.At(track, now.seconds, &pose));
      WalkPoint place{};
      float heading = 0;
      CHECK(BodyPlace(track, &other, actor.walks[0], BlocksOf(actor)[0], spans[0], pose.body, &place, &heading));
      for (size_t i = 0; i < 3; ++i) off = std::max(off, std::fabs(place[i] - FallsAt(now.seconds)[i]));
    }
    CHECK(off < 0.03f);
  }
}

void TestAFallNotSeenIsTheGames() {
  const auto fallen = [](const Item& actor, const BodyTrack& track, double frame) {
    const std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, [&](const BodyUse&) { return &track; });
    return RealBodyAt(actor, spans, frame, 60).fallen;
  };
  const Item actor = Falls();
  CHECK(!fallen(actor, FallOver(5.0, true), 400));     // it ends with the death
  CHECK(!fallen(actor, FallOver(5.6, true), 400));     // in the middle of the fall
  CHECK(!fallen(actor, TrackOver({{0, 9}}), 400));     // they walk on
  CHECK(!fallen(actor, FallOver(3, true), 400));
  CHECK(fallen(actor, FallOver(9, true), 400));
  // Seen again only as they died: from then on.
  CHECK(fallen(actor, FallOver(9, true, 4.9), 360));
  // The film has them die at another moment of the take, or in a seat.
  Item other = actor;
  other.dies_at = 200;
  CHECK(!fallen(other, FallOver(9, true), 400));
  other = actor;
  other.rides = 9;
  other.rides_from = 350;
  CHECK(!fallen(other, FallOver(9, true), 400));
}

void SameAfterACut(const Shot& whole, const BodyTrack& track, int first, int last = -1, const PerformanceFor& performance_for = {});

// A recording that stopped before somebody who died had come to rest: their middle over what it was at the death, at so many
// seconds after it, on their way at 1 m/s all along. `leans`: the first bone leans over with it.
BodyTrack StillFalling(double until, const std::function<double(double)>& over, bool leans = true) {
  BodyTrack track;
  track.feet_below = kFeetBelow;
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups = {{1, 1}};
  for (int i = 0; i / 30.0 <= until + 1e-9; ++i) {
    const double t = i / 30.0, since = t - kDies;
    BodyBone body = BodyOf(std::min(t, kDies));
    if (since > 0) {
      body.place[0] += static_cast<float>(since);
      body.place[1] += static_cast<float>(over(since));
    }
    BodyBone bone;
    const float lean = leans ? static_cast<float>(std::clamp(since, 0.0, 1.0)) * kPi / 4 : 0.0f;
    bone.turn[0] = std::sin(lean);
    bone.turn[3] = std::cos(lean);
    bone.turn_is = BodyIs::Value;
    writer.Add(t, layout, body, &bone, 1);
  }
  writer.Finish();
  return track;
}
// The first of two tracks of a recording that lasted `whole` seconds.
BodyTrack InARecordingOf(double whole, BodyTrack track) {
  std::vector<BodyTrack> tracks;
  tracks.push_back(std::move(track));
  tracks.push_back(TrackOver({{0, whole}}));
  SayWhoIsSeenToTheEnd(&tracks);
  return tracks.front();
}

void TestAFallTheRecordingStoppedInIsKept() {
  const Item actor = Falls();
  const auto spans_of = [&](const BodyTrack& track) { return BodySpansOf(actor, BlocksOf(actor), 60, [&](const BodyUse&) { return &track; }); };
  const auto fallen = [&](const BodyTrack& track) { return RealBodyAt(actor, spans_of(track), 400, 60).fallen; };
  const auto drops = [](double since) { return -0.8 * std::min(since, 1.0); };
  // They slide on to the last tick: up to there as recorded, and as they were in it from then on.
  const BodyTrack slides = InARecordingOf(9, StillFalling(9, drops));
  CHECK(slides.ends == BodyEnd::Moves && slides.to_the_end);
  const std::vector<BodySpan> spans = spans_of(slides);
  CHECK(spans.size() == 1 && spans[0].falls && std::fabs(spans[0].last - 9) < 1e-3);
  for (const int frame : {60, 359, 360, 390, 599, 600, 5000}) {
    const BodyMoment now = RealBodyAt(actor, spans, frame, 60);
    CHECK(now.inside && now.body == 1 && now.fallen == (frame >= 360) && std::fabs(now.seconds - std::min(9.0, (frame - 60) / 60.0)) < 1e-3);
  }
  // Limp no more, the game has the middle up over the hips again, here a tenth of a second before the recording stopped.
  const auto up_again = [&](double until) { return [=](double since) { return since > until - kDies - 0.1 ? 0.0 : drops(since); }; };
  CHECK(fallen(InARecordingOf(9, StillFalling(9, up_again(9)))));
  // They had come down, and hardly that.
  CHECK(fallen(InARecordingOf(5.8, StillFalling(5.8, drops))) && !fallen(InARecordingOf(5.3, StillFalling(5.3, [](double since) { return -3 * since; }))));
  // Up to 0.3 s before the last tick of all, and lost sight of while the recording went on.
  CHECK(fallen(InARecordingOf(9.2, StillFalling(9, drops))) && !fallen(InARecordingOf(9.5, StillFalling(9, drops))));
  CHECK(!fallen(InARecordingOf(60, StillFalling(9, drops))) && !fallen(InARecordingOf(60, FallOver(5.6, true))));
  // Dead, and still up as it stopped.
  CHECK(!fallen(InARecordingOf(5.5, StillFalling(5.5, [](double) { return 0.0; }))) && !fallen(InARecordingOf(9, StillFalling(9, [](double) { return -0.3; }))));
  CHECK(!fallen(InARecordingOf(9, TrackOver({{0, 9}}))));
  // Who came down to where they were at the death from higher up, thrown into the air, may still be there.
  CHECK(!fallen(InARecordingOf(6, StillFalling(6, [](double since) { return 3 * std::sin(since * kPi); }))));
  // Who lies still at the end is held as ever, whatever the others' tracks do.
  for (const double whole : {9.0, 60.0}) CHECK(fallen(InARecordingOf(whole, FallOver(9, true))) && fallen(InARecordingOf(whole, FallOver(9, false))));
  // The same in a film cut before the death and after it.
  Shot shot;
  shot.length = 1200;
  shot.items.push_back(actor);
  for (const int first : {1, 300, 359, 361, 430, 601, 700}) SameAfterACut(shot, slides, first);
}

// Who lay hurt where their take ended moves on as recorded until they die, and after.
void TestTheHurtLieUntilTheyDie() {
  Item actor = Falls();
  actor.dies_at = 60 + 60 * 8;
  const BodyTrack track = FallOver(9, true);
  const std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, [&](const BodyUse&) { return &track; });
  for (const int frame : {370, 400, 539, 540, 900}) {
    const BodyMoment now = RealBodyAt(actor, spans, frame, 60);
    CHECK(now.inside && now.body == 1 && now.fallen == (frame >= 540) && std::fabs(now.seconds - std::min(9.0, (frame - 60) / 60.0)) < 1e-3);
  }
}

// Cut after the fall began, once or twice, they lie where they lay in the whole.
void TestACutAfterTheDeathKeepsTheBody() {
  const BodyTrack track = FallOver(9, true);
  const auto all = [&](const BodyUse&) { return &track; };
  Shot shot;
  shot.length = 1200;
  shot.items.push_back(Falls());
  BodyReader reader, other;
  BodyPose pose;
  const auto lies = [&](const Shot& cut, int gone) {
    CHECK(cut.items.size() == 1);
    if (cut.items.size() != 1) return;
    const Item& actor = cut.items[0];
    const std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, all);
    for (const int frame : {0, 3, 30, 200}) {
      CHECK(InScene(cut, actor, frame, 60, MeasuredGaits()));
      const BodyMoment now = RealBodyAt(actor, spans, frame, 60);
      const double second = std::min(9.0, (frame + gone - 60) / 60.0);
      CHECK(now.inside && now.fallen && std::fabs(now.seconds - second) < 1e-3);
      if (now.span < 0) continue;
      WalkPoint place{};
      float heading = 0;
      CHECK(reader.At(track, now.seconds, &pose));
      CHECK(BodyPlace(track, &other, actor.walks[0], BlocksOf(actor)[0], spans[static_cast<size_t>(now.span)], pose.body, &place, &heading));
      for (size_t i = 0; i < 3; ++i) CHECK(std::fabs(place[i] - FallsAt(second)[i]) < 0.03f);
    }
  };
  Shot cut = shot;
  CHECK(TrimShot(&cut, 380, 1199, 60, MeasuredGaits()));
  CHECK(cut.items.size() == 1 && cut.items[0].dies_at == 0 && cut.items[0].walks.size() == 1);
  lies(cut, 380);
  Shot again = cut;
  CHECK(TrimShot(&again, 300, 700, 60, MeasuredGaits()));
  lies(again, 680);
  again = cut;
  CHECK(TrimShot(&again, 2, 700, 60, MeasuredGaits()));
  lies(again, 382);
  // One whose take begins apart from the mark (Walk::apart), and who has no parachute any more once they lie.
  Shot far = shot;
  Item& moved = far.items[0];
  const WalkBlock begins = BlocksOf(moved)[0];
  for (float& at : moved.position) at += 7;
  moved.heading += 50;
  SetApart(&moved.walks[0], MarkOf(moved), MarkHeading(moved), begins.from, begins.from_heading);
  moved.walks[0].chute = {{0.0f, ChuteState::Worn}};
  CHECK(TrimShot(&far, 380, 1199, 60, MeasuredGaits()));
  CHECK(!far.items.empty() && far.items[0].walks[0].chute.empty());
  lies(far, 380);
  CHECK(TrimShot(&far, 300, 700, 60, MeasuredGaits()));
  lies(far, 680);
  // Without a recorded movement the body is still there, where it fell.
  shot.items[0].walks[0].body = {};
  CHECK(TrimShot(&shot, 500, 1199, 60, MeasuredGaits()));
  CHECK(shot.items.size() == 1 && shot.items[0].dies_at == 0 && InScene(shot, shot.items[0], 10, 60, MeasuredGaits()));
}

// Hurt, and cut out of the film before they die.
void TestACutBeforeTheDeathKeepsTheHurt() {
  const BodyTrack track = FallOver(9, true);
  Shot shot;
  shot.length = 1200;
  shot.items.push_back(Falls());
  shot.items[0].dies_at = 800;
  CHECK(TrimShot(&shot, 420, 600, 60, MeasuredGaits()));
  CHECK(shot.items.size() == 1);
  if (shot.items.empty()) return;
  const Item& actor = shot.items[0];
  CHECK(actor.dies_at == 380 && InScene(shot, actor, 100, 60, MeasuredGaits()));
  const std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, [&](const BodyUse&) { return &track; });
  const BodyMoment now = RealBodyAt(actor, spans, 30, 60);
  CHECK(now.inside && !now.fallen && std::fabs(now.seconds - 6.5) < 1e-3);
}

// The plan the director has of an actor of a shot.
std::shared_ptr<const ActorPlan> PlanOf(const Shot& shot, const Item& actor, const BodyTrackFor& track_for, const PerformanceFor& performance_for) {
  return std::make_shared<const ActorPlan>(
      PlanActor(shot.items, actor, RideRestart(shot, actor, nullptr), 60, MeasuredGaits(), performance_for, {}, track_for));
}

// The body of the film cut from `first` on is at every frame what it is in the whole.
void SameAfterACut(const Shot& whole, const BodyTrack& track, int first, int last, const PerformanceFor& performance_for) {
  const auto all = [&](const BodyUse&) { return &track; };
  Shot cut = whole;
  CHECK(TrimShot(&cut, first, last < 0 ? whole.length - 1 : last, 60, MeasuredGaits(),
                 [&](const Item& actor) { return PlanOf(whole, actor, all, performance_for); }));
  CHECK(cut.items.size() == 1);
  if (cut.items.size() != 1) {
    std::printf("  nobody is left, cut from %d\n", first);
    return;
  }
  struct Seen {
    BodyMoment now;
    bool placed = false;
    WalkPoint place{};
    float heading = 0;
  };
  const auto look = [&](const Shot& film, double frame) {
    const Item& actor = film.items[0];
    const std::shared_ptr<const ActorPlan> plan = PlanOf(film, actor, all, performance_for);
    const std::vector<WalkBlock> blocks = BlocksByPlan(actor, *plan, 60, MeasuredGaits());
    const std::vector<BodySpan> spans = BodySpansOf(actor, blocks, 60, all, plan.get());
    Seen seen;
    seen.now = RealBodyAt(actor, spans, frame, 60);
    if (!seen.now.inside) return seen;
    const BodySpan& span = spans[static_cast<size_t>(seen.now.span)];
    BodyReader reader, other;
    BodyPose pose;
    CHECK(reader.At(track, seen.now.seconds, &pose));
    seen.placed = BodyPlace(track, &other, actor.walks[static_cast<size_t>(span.walk)], blocks[static_cast<size_t>(span.walk)], span, pose.body,
                            &seen.place, &seen.heading);
    return seen;
  };
  // A clip that was over by the cut still has some of them for a moment in the whole, as their pose comes back.
  const auto fades = [&](double frame) {
    const std::vector<Clip>& clips = whole.items[0].clips;
    return std::any_of(clips.begin(), clips.end(), [&](const Clip& clip) {
      const int over = clip.start + clip.length;
      return over <= first && frame <= over + kBodyBlend * 60;
    });
  };
  int off = 0;
  for (int frame = 0; frame < cut.length; frame += 7) {
    if (fades(first + frame)) continue;
    const Seen was = look(whole, first + frame), is = look(cut, frame);
    bool same = was.now.inside == is.now.inside && was.now.fallen == is.now.fallen && was.placed == is.placed;
    // After its last second the track has the pose of that.
    const auto second = [&](const Seen& one) { return std::min(one.now.seconds, track.last()); };
    if (same && was.now.inside) same = std::fabs(second(was) - second(is)) < 2e-3 && was.now.body == is.now.body;
    for (size_t i = 0; same && was.placed && i < 3; ++i) same = std::fabs(was.place[i] - is.place[i]) < 0.03f;
    if (!same && off++ == 0) std::printf("  cut from %d: another at frame %d\n", first, frame);
  }
  CHECK(off == 0);
}

// Hurt, and lying still where their track ends long before they die: held so until then and after, cut or not.
void TestTheHurtAreHeldWhereTheirTrackEnds() {
  Shot shot;
  shot.length = 1500;
  shot.items.push_back(Falls());
  shot.items[0].dies_at = 60 + 60 * 14;
  const BodyTrack track = FallOver(8, true);
  const std::vector<BodySpan> spans = BodySpansOf(shot.items[0], BlocksOf(shot.items[0]), 60, [&](const BodyUse&) { return &track; });
  for (const int frame : {500, 540, 545, 700, 899, 900, 1400}) {
    const BodyMoment now = RealBodyAt(shot.items[0], spans, frame, 60);
    CHECK(now.inside && now.body == 1 && now.fallen == (frame >= 900) && std::fabs(now.seconds - std::min(8.0, (frame - 60) / 60.0)) < 1e-3);
  }
  for (const bool passing : {true, false}) {
    shot.items[0].passing = passing;
    for (const int first : {1, 200, 350, 358, 359, 360, 361, 420, 545, 700, 899, 900, 901, 1200}) SameAfterACut(shot, track, first);
    // Over before they die.
    SameAfterACut(shot, track, 0, 700);
    SameAfterACut(shot, track, 420, 700);
  }
  // Who got up again before their track ends is not held.
  const BodyTrack early = FallOver(4, true);
  CHECK(!RealBodyAt(shot.items[0], BodySpansOf(shot.items[0], BlocksOf(shot.items[0]), 60, [&](const BodyUse&) { return &early; }), 700, 60).any());
}

// Somebody the person played, who is down as their recording ends, 9 s long from frame 60 on, and lives in the film.
Item Lies(double seconds = 9) {
  Item actor = Walker(kDies, 60);
  std::vector<BodySample> samples = Samples(0, seconds);
  for (BodySample& sample : samples) {
    sample.place = FallsAt(sample.seconds);
    sample.heading = BowHeading(std::min(sample.seconds, kDies + 1));
  }
  actor.walks[0].take = KeysOfBody(samples);
  return actor;
}

void TestWhoLiesAsTheTakeEndsLiesOn() {
  const BodyTrack track = FallOver(9, true);
  const auto all = [&](const BodyUse&) { return &track; };
  const auto at = [&](const Item& actor, double frame, const ActorPlan* plan = nullptr) {
    return RealBodyAt(actor, BodySpansOf(actor, BlocksOf(actor), 60, all, plan), frame, 60);
  };
  const auto lies = [&](const Item& actor, double frame, const ActorPlan* plan = nullptr) {
    const BodyMoment now = at(actor, frame, plan);
    return now.inside && now.body == 1 && now.face == 1 && !now.fallen && std::fabs(now.seconds - 9) < 1e-3;
  };
  const Item actor = Lies();
  // The take is over at frame 600. The place is the one they came to lie at, to the centimetre.
  BodyReader reader, other;
  BodyPose pose;
  for (const double frame : {601.0, 603.0, 616.0, 660.0, 4000.0}) {
    CHECK(lies(actor, frame));
    const std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, all);
    const BodyMoment now = RealBodyAt(actor, spans, frame, 60);
    if (now.span < 0) continue;
    const BodySpan& span = spans[static_cast<size_t>(now.span)];
    // In a street full of people who move they have their place, and give it to none of them.
    const bool fallen = HasTheRoomOfTheFallen(span, now);
    CHECK(RoomForABody(fallen, span.holds, {kMostUpPlayed, 0, 3}) && !NeedsAHeldPlace(fallen, span.holds, {kMostUpPlayed - 1, 1, 3}));
    WalkPoint place{};
    float heading = 0;
    CHECK(span.holds && reader.At(track, now.seconds, &pose) && BodyPlace(track, &other, actor.walks[0], BlocksOf(actor)[0], span, pose.body, &place, &heading));
    for (size_t i = 0; i < 3; ++i) CHECK(std::fabs(place[i] - FallsAt(9)[i]) < 0.02f);
  }
  CHECK(std::fabs(at(actor, 599.5).seconds - 8.99) < 0.01);
  const std::vector<BodySpan> up = BodySpansOf(actor, BlocksOf(actor), 60, all);
  CHECK(up.size() == 2 && !HasTheRoomOfTheFallen(up[0], RealBodyAt(actor, up, 300, 60)));
  // They walk again, or get into a vehicle: that has them then, and they get in by the game's own movement.
  Item walks = actor;
  Walk second;
  second.start = 900;
  second.points = {{-1840, 4, 1921}};
  walks.walks.push_back(second);
  CHECK(lies(walks, 899) && !at(walks, 901).inside && !at(walks, 930).any());
  Item rides = actor;
  rides.rides = 9;
  rides.rides_from = 900;
  CHECK(lies(rides, 899) && !at(rides, 901).inside && !at(rides, 930).any());
  CHECK(!RealUpTo(BodySpansOf(rides, BlocksOf(rides), 60, all), 900, RideReach(rides, 60)));
  rides.rides_from = 550;
  CHECK(!at(rides, 700).any());
  // A performance has them for as long as it lasts. From one that took them somewhere else they do not come back.
  Item acts = actor;
  Clip clip;
  clip.start = 800;
  clip.length = 100;
  acts.clips.push_back(clip);
  CHECK(lies(acts, 780) && !at(acts, 850).any() && lies(acts, 920));
  GamePerformance goes;
  goes.seconds = 2;
  goes.way = {{0.5f, 0, 1}, {1.0f, 0, 2}};
  ActorPlan plan;
  Carried carry;
  carry.clip = 0;
  carry.one = &goes;
  carry.from = 800;
  carry.until = 900;
  carry.into_until = 1;
  carry.place = FallsAt(9);
  plan.carries.push_back(carry);
  CHECK(lies(acts, 780, &plan) && !at(acts, 850, &plan).any() && !at(acts, 920, &plan).any());
  goes.way = {{0.5f, 0, 0.3f}, {1.0f, 0, 0.1f}};
  CHECK(lies(acts, 780, &plan) && lies(acts, 920, &plan));
  // What the film has them do underneath, it has them do.
  Item under = actor;
  under.under = "sleep";
  CHECK(!at(under, 700).any());
  // One of the street is gone by then, and who stands at the end goes over to standing, as ever.
  Item passes = actor;
  passes.passing = true;
  CHECK(!at(passes, 700).any());
  const Item stands = Walker(9, 60);
  const BodyTrack upright = TrackOver({{0, 9}});
  const auto standing = [&](const BodyUse&) { return &upright; };
  const std::vector<BodySpan> once = BodySpansOf(stands, BlocksOf(stands), 60, standing);
  CHECK(once.size() == 1 && !RealBodyAt(stands, once, 700, 60).any());
  // So does who crouches there, their hips as low as those of one who lies.
  BodyTrack low;
  low.feet_below = kFeetBelow;
  BodyWriter writer(&low);
  BodyLayout layout;
  layout.groups = {{1, 1}};
  for (int i = 0; i <= 270; ++i) {
    BodyBone hips;
    hips.place[2] = i > 150 ? -0.5f : 0.0f;
    hips.place_is = hips.turn_is = BodyIs::Value;
    writer.Add(i / 30.0, layout, BodyOf(std::min(i / 30.0, kDies + 1)), &hips, 1);
  }
  writer.Finish();
  CHECK(low.ends == BodyEnd::Lies && !LiesAtTheEnd(low) && LiesAtTheEnd(track) && !low.lies_down && track.lies_down);
  CHECK(BodySpansOf(actor, BlocksOf(actor), 60, [&](const BodyUse&) { return &low; }).size() == 1);
  // That was worked out with the track: a film that is played asks for it with every step, and no pose is read for it.
  BodyTrack told = track;
  told.lies_down = false;
  CHECK(BodySpansOf(actor, BlocksOf(actor), 60, [&](const BodyUse&) { return &told; }).size() == 1);
  // Lost sight of before the take was over, or there after it.
  CHECK(!at(Lies(12), 1000).any() && !at(Lies(7), 700).any());
  // One who dies in the film has it as before.
  Item dies = actor;
  dies.dies_at = 600;
  const std::vector<BodySpan> dead = BodySpansOf(dies, BlocksOf(dies), 60, all);
  CHECK(dead.size() == 1 && dead[0].falls && !dead[0].holds && RealBodyAt(dies, dead, 700, 60).fallen);
  // The same in a film cut anywhere, once and again.
  Shot shot;
  shot.length = 1200;
  shot.items.push_back(actor);
  for (const int first : {1, 400, 598, 599, 600, 601, 700, 1100}) SameAfterACut(shot, track, first);
  Shot cut = shot;
  CHECK(TrimShot(&cut, 700, 1199, 60, MeasuredGaits()));
  for (const int first : {1, 5, 6, 200}) SameAfterACut(cut, track, first);
}

// Somebody the person played, who after five seconds comes down by so much at so many seconds since and lies there as their
// recording ends, 9 s long from frame 60 on: their track, and a shot of 1200 frames with them. `seen`: the recorder's looks.
BodyTrack CameDown(const std::function<double(double)>& by, Shot* shot, std::vector<BodySample>* seen = nullptr) {
  BodyTrack track;
  track.feet_below = kFeetBelow;
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups = {{1, 1}};
  std::vector<BodySample> samples;
  for (int i = 0; i <= 540; ++i) {
    const double t = i / 60.0, since = std::max(0.0, t - kDies);
    BodySample sample;
    sample.seconds = t;
    sample.place = BowAt(std::min(t, kDies));
    sample.place[1] -= static_cast<float>(by(since));
    sample.heading = BowHeading(std::min(t, kDies));
    samples.push_back(sample);
    if (i % 2) continue;
    BodyBone body = BodyOf(std::min(t, kDies)), hips;
    body.place[1] = sample.place[1] + kFeetBelow;
    const float lean = static_cast<float>(std::min(since, 1.0)) * kPi / 4;
    hips.turn[0] = std::sin(lean);
    hips.turn[3] = std::cos(lean);
    hips.turn_is = BodyIs::Value;
    writer.Add(t, layout, body, &hips, 1);
  }
  writer.Finish();
  Item actor = Walker(9, 60);
  actor.walks[0].take = KeysOfBody(samples);
  shot->length = 1200;
  shot->items = {actor};
  if (seen) *seen = samples;
  return track;
}

// However they came down, they lie in a film cut after that as they lie in the whole, up to where they walk or ride again, and
// where a performance on the spot left them beside it.
void TestWhoLiesOnLiesInACutFilmToo() {
  const auto all_of = [](const BodyTrack& track) { return [&track](const BodyUse&) { return &track; }; };
  const auto falls = [](double metres, double seconds) { return [=](double since) { return metres * std::min(1.0, since / seconds); }; };
  Shot shot;
  // As one falls over; as one sinks down slowly; off a roof; off a bridge.
  for (const auto& by : {falls(0.8, 1), falls(0.8, 2), falls(1.5, 1), falls(3, 1), falls(57, 3)}) {
    const BodyTrack track = CameDown(by, &shot);
    CHECK(track.lies_down);
    const std::vector<BodySpan> spans = BodySpansOf(shot.items[0], BlocksOf(shot.items[0]), 60, all_of(track));
    CHECK(RealBodyAt(shot.items[0], spans, 1100, 60).inside);
    for (const int first : {1, 400, 598, 599, 600, 601, 700, 1100}) SameAfterACut(shot, track, first);
    Shot cut = shot;
    CHECK(TrimShot(&cut, 700, 1199, 60, MeasuredGaits(), [&](const Item& actor) { return PlanOf(shot, actor, all_of(track), {}); }));
    for (const int first : {1, 5, 6, 200}) SameAfterACut(cut, track, first);
  }
  const BodyTrack track = CameDown(falls(3, 1), &shot);
  // A walk after it, drawn or another take, and a ride.
  Shot walks = shot;
  Walk second;
  second.start = 900;
  second.points = {{-1840, 1, 1921}};
  walks.items[0].walks.push_back(second);
  for (const int first : {1, 599, 600, 601, 700, 893, 895, 897, 899, 900, 930}) SameAfterACut(walks, track, first);
  second.points.clear();
  second.take = KeysOfBody(Samples(0, 2));
  walks.items[0].walks[1] = second;
  for (const int first : {600, 700, 897, 899, 900, 930}) SameAfterACut(walks, track, first);
  // One that goes right on where they lay has no frame in which they would.
  walks.items[0].walks[1].start = 602;
  for (const int first : {599, 600, 601, 602}) SameAfterACut(walks, track, first);
  Shot rides = shot;
  rides.items[0].rides = 9;
  rides.items[0].rides_from = 900;
  // Not from 899 on: a ride that begins in a film's second frame is shown from its start (core/ride.h RidesOf).
  for (const int first : {600, 700, 897, 898, 900, 930}) SameAfterACut(rides, track, first);
  // Clips on the spot, one that leaves them a step beside where they lay and turned, and one that takes them away.
  GamePerformance goes;
  goes.seconds = 1;
  const PerformanceFor all_go = [&](const Item&, const Clip&) { return &goes; };
  Clip clip;
  clip.start = 800;
  clip.length = 100;
  Shot acts = shot;
  acts.items[0].clips.push_back(clip);
  for (const PerformanceWay& way : {PerformanceWay{{0, 0, 0, 0}, {1, 0.1f, 0.3f, 1.2f}}, PerformanceWay{{0, 0, 0, 0}, {1, 0, 2, 0}}}) {
    goes.way = way;
    for (const int first : {600, 700, 799, 801, 850, 899, 900, 901, 950, 1100}) SameAfterACut(acts, track, first, -1, all_go);
    // Cut in the middle of it, it goes on from where it has got to.
    Shot cut = acts;
    CHECK(TrimShot(&cut, 850, 1199, 60, MeasuredGaits(), [&](const Item& actor) { return PlanOf(acts, actor, all_of(track), all_go); }));
    for (const int frame : {0, 3, 7, 30, 49}) {
      const Stand was = BodyAt(acts.items[0], *PlanOf(acts, acts.items[0], all_of(track), all_go), 850 + frame, 60, MeasuredGaits());
      const Stand is = BodyAt(cut.items[0], *PlanOf(cut, cut.items[0], all_of(track), all_go), frame, 60, MeasuredGaits());
      CHECK(std::hypot(was.position[0] - is.position[0], was.position[1] - is.position[1], was.position[2] - is.position[2]) < 0.01f);
      CHECK(std::fabs(std::remainder(was.heading - is.heading, 2 * kPi)) < 0.01f);
    }
  }
  // Who stands there, or only crouches, has no take left of it, and one of the street is gone.
  Shot stands = shot;
  stands.items[0] = Walker(9, 60);
  const BodyTrack upright = TrackOver({{0, 9}});
  CHECK(TrimShot(&stands, 700, 1199, 60, MeasuredGaits(), [&](const Item& actor) { return PlanOf(shot, actor, all_of(upright), {}); }));
  CHECK(stands.items.size() == 1 && stands.items[0].walks.empty());
  Shot passes = shot;
  passes.items[0].passing = true;
  CHECK(TrimShot(&passes, 700, 1199, 60, MeasuredGaits(), [&](const Item& actor) { return PlanOf(passes, actor, all_of(track), {}); }) && passes.items.empty());
}

// The game takes one who was killed far away from one tick to the next, and the recorder may see them there once more than
// their body was looked at. That look is not of the one who lies: neither a new recording has it, nor does a film made with it
// go by it.
void TestTheLastLookElsewhereIsNotTheirs() {
  Shot shot;
  std::vector<BodySample> seen;
  const BodyTrack track = CameDown([](double since) { return 3 * std::min(1.0, since); }, &shot, &seen);
  const auto all = [&](const BodyUse&) { return &track; };
  std::vector<BodySample> with = seen;
  with.push_back(seen.back());
  with.back().seconds += 1 / 15.0;
  with.back().place[0] += 54;
  with.back().place[2] -= 294;
  // The recorder's clock is another than the track's.
  const auto left = [](const std::vector<BodySample>& samples, const BodyTrack& of) {
    std::vector<OtherSample> way;
    for (const BodySample& sample : samples) {
      way.emplace_back().body = sample;
      way.back().body.seconds += 100;
    }
    EndWhereTheyLie(&way, of, 100);
    return way.size();
  };
  CHECK(left(with, track) == seen.size() && left(seen, track) == seen.size());
  // Who is there for longer is there, and so is who did not lie before it; a step aside is no other place.
  std::vector<BodySample> longer = with;
  while (longer.back().seconds < 9.5) {
    longer.push_back(longer.back());
    longer.back().seconds += 1 / 15.0;
  }
  CHECK(left(longer, track) == longer.size());
  std::vector<BodySample> stood = Samples(0, 9);
  stood.push_back(with.back());
  CHECK(left(stood, TrackOver({{0, 9}})) == stood.size());
  std::vector<BodySample> beside = with;
  beside.back().place = seen.back().place;
  beside.back().place[0] += 0.3f;
  CHECK(left(beside, track) == beside.size());
  // A film that has it: they are where they lie, and what they do later begins there.
  const auto there = [&](const WalkPoint& at) { return std::hypot(at[0] - seen.back().place[0], at[1] - seen.back().place[1], at[2] - seen.back().place[2]) < 0.05f; };
  GamePerformance goes;
  goes.seconds = 1;
  goes.way = {{0, 0, 0, 0}, {1, 0.1f, 0.3f, 1.2f}};
  const PerformanceFor all_go = [&](const Item&, const Clip&) { return &goes; };
  for (const bool walked_over : {false, true}) {
    Shot film = shot;
    Item& actor = film.items[0];
    actor.walks[0].take = KeysOfBody(walked_over ? WalkedOver(with) : with);
    CHECK(TakeSeconds(actor.walks[0].take) > 9.05);
    const auto stands = [&](double frame) {
      return there(BodyAt(actor, *PlanOf(film, actor, all, all_go), frame, 60, MeasuredGaits()).position);
    };
    const double lies = PlanOf(film, actor, all, {})->lies[0];
    CHECK(lies > 9 - 1e-3 && lies < TakeSeconds(actor.walks[0].take) - 1e-3);
    CHECK(stands(604) && stands(700) && stands(1100));
    for (const int first : {1, 400, 598, 599, 600, 601, 602, 603, 604, 700, 1100}) SameAfterACut(film, track, first);
    Shot later = film;
    Walk second;
    second.start = 900;
    second.points = {{-1840, 1, 1921}};
    later.items[0].walks.push_back(second);
    CHECK(there(PlanOf(later, later.items[0], all, {})->blocks[1].from));
    for (const int first : {600, 602, 604, 700, 899, 930}) SameAfterACut(later, track, first);
    // A performance on the spot is played there, and they lie as they lay before it and after it.
    Clip clip;
    clip.start = 800;
    clip.length = 100;
    actor.clips.push_back(clip);
    const std::shared_ptr<const ActorPlan> plan = PlanOf(film, actor, all, all_go);
    CHECK(plan->carries.size() == 1 && there(plan->carries[0].place));
    const std::vector<BodySpan> spans = BodySpansOf(actor, BlocksByPlan(actor, *plan, 60, MeasuredGaits()), 60, all, plan.get());
    CHECK(RealBodyAt(actor, spans, 780, 60).inside && !RealBodyAt(actor, spans, 850, 60).any() && RealBodyAt(actor, spans, 1000, 60).inside);
    for (const int first : {600, 602, 604, 700, 799, 850, 901, 1000}) SameAfterACut(film, track, first, -1, all_go);
  }
}

// The plan says after which of their takes they lie on, once their movement is there.
void TestThePlanSaysWhoLiesOn() {
  Shot shot;
  const BodyTrack track = CameDown([](double since) { return 3 * std::min(1.0, since); }, &shot);
  const auto all = [&](const BodyUse&) { return &track; };
  Item& actor = shot.items[0];
  std::vector<double> lies = PlanOf(shot, actor, all, {})->lies;
  CHECK(lies.size() == 1 && std::fabs(lies[0] - 9) < 1e-3);
  CHECK(PlanOf(shot, actor, {}, {})->lies.empty() && PlanOf(shot, actor, [](const BodyUse&) { return nullptr; }, {})->lies.empty());
  Walk second;
  second.start = 900;
  second.points = {{-1840, 1, 1921}};
  actor.walks.push_back(second);
  lies = PlanOf(shot, actor, all, {})->lies;
  CHECK(lies.size() == 2 && lies[0] > 8.9 && lies[1] < 0);
  const LyingTime on = LyingAfter(actor, BlocksOf(actor), 0, 60, nullptr);
  CHECK(std::fabs(on.from - 600) < 0.01 && on.until == 900);
  actor.dies_at = 1000;
  CHECK(PlanOf(shot, actor, all, {})->lies.empty());
}

// What tells a fall from a step down says nothing of a death long after the track: the same in the whole and in a cut.
void TestACutTellsAFallAsTheWholeDoes() {
  Shot shot;
  shot.length = 1500;
  shot.items.push_back(Falls());
  shot.items[0].passing = false;
  for (const bool leans : {true, false}) {
    for (const int dies : {350, 360, 420, 900}) {
      shot.items[0].dies_at = dies;
      const BodyTrack track = FallOver(8, leans);
      for (const int first : {1, 300, 352, 359, 361, 430, 700, 1000}) SameAfterACut(shot, track, first);
    }
  }
  // Lost sight of from the end of their take until they died.
  BodyTrack track = FallOver(5.2, true);
  for (const BodyBlock& block : FallOver(16, true, 12).blocks) track.blocks.push_back(block);
  track.seen = SeenStretches(track);
  track.ends = EndOf(track);
  shot.items[0].walks[0].take = KeysOfBody(Samples(0, 9));
  shot.items[0].dies_at = 60 + 60 * 13;
  for (const int first : {1, 300, 590, 620, 700, 839, 841, 1000}) SameAfterACut(shot, track, first);
}

// The film begins with the last frame of the take of somebody who dies then or later.
void TestACutOnTheLastFrameKeepsTheBody() {
  Shot shot;
  shot.length = 1200;
  Item actor = Falls();
  actor.walks[0].start = 0;
  actor.walks[0].take = KeysOfBody(Samples(0, 4.9));
  actor.walks[0].take.back().seconds = 4.9f;
  for (const int dies : {294, 300, 800}) {
    actor.dies_at = dies;
    shot.items.assign(1, actor);
    const BodyTrack track = FallOver(20, true);
    for (const int first : {292, 293, 294, 295, 296}) SameAfterACut(shot, track, first);
  }
}

// A fall the game made is shown from the death on. Who is dead in the film's first frame lay there before it began.
void TestAKeptFall() {
  CHECK(KeptFallSecond(120, 120, 60, 2.5) == 0 && std::fabs(KeptFallSecond(120, 180, 60, 2.5) - 1) < 1e-9);
  CHECK(KeptFallSecond(120, 270, 60, 2.5) == 2.5 && KeptFallSecond(120, 5000, 60, 2.5) == 2.5);
  for (const double frame : {0.0, 1.0, 40.0, 5000.0}) CHECK(KeptFallSecond(0, frame, 60, 2.5) == 2.5);
}

// Cut in two, the two halves go on as the whole did, and no blend shows where they meet.
void TestATrimmedTakeGoesOn() {
  const BodyTrack track = TrackOver({{0, 10}});
  const auto all = [&](const BodyUse&) { return &track; };
  Shot shot;
  shot.length = 600;
  shot.items.push_back(Walker(10));
  Shot cut = shot;
  CHECK(TrimShot(&cut, 150, 449, 60, MeasuredGaits()));
  const Item& actor = cut.items[0];
  CHECK(actor.walks.size() == 1 && actor.walks[0].body.has() && std::fabs(actor.walks[0].body.from - 2.5f) < 1e-4f);
  const std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, all);
  CHECK(spans.size() == 1);
  BodyReader reader;
  BodyPose pose;
  for (int frame = 0; frame < 300; frame += 7) {
    const BodyMoment now = RealBodyAt(actor, spans, frame, 60);
    CHECK(now.inside && std::fabs(now.seconds - (frame + 150) / 60.0) < 1e-3);
    CHECK(reader.At(track, now.seconds, &pose) && std::fabs(SecondOf(pose.bones[0]) - (frame + 150) / 60.0) < 0.02);
  }
  // Two takes side by side, one from the other's end.
  Item two = Walker(10);
  Walk second = two.walks[0];
  second.start = 300;
  second.body.from = 5;
  second.take = KeysOfBody(Samples(5, 10));
  two.walks[0].take = KeysOfBody(Samples(0, 5));
  two.walks.push_back(second);
  const std::vector<BodySpan> both = BodySpansOf(two, BlocksOf(two), 60, all);
  CHECK(both.size() == 2);
  for (double frame = 290; frame < 310; frame += 0.5) {
    const BodyMoment now = RealBodyAt(two, both, frame, 60);
    CHECK(now.body == 1 && std::fabs(now.seconds - frame / 60) < 0.01);
  }
}

void TestInASeat() {
  const BodyTrack track = TrackOver({{0, 20}});
  const auto all = [&](const BodyUse&) { return &track; };
  Item actor = NewItem(5, ItemKind::Actor, "You");
  actor.rides = 7;
  actor.rides_from = 120;
  actor.rides_until = 600;
  actor.later_rides.push_back({8, 0, 720, -1});
  actor.seat_body.file = kFile;
  actor.seat_body.from = 2;
  actor.seat_body_at = 120;
  std::vector<BodySpan> spans = BodySpansOf(actor, {}, 60, all);
  CHECK(spans.size() == 2);
  CHECK(!RealBodyAt(actor, spans, 118, 60).any());      // no blend on foot
  CHECK(std::fabs(RealBodyAt(actor, spans, 120, 60).seconds - 2) < 1e-6);
  CHECK(std::fabs(RealBodyAt(actor, spans, 900, 60).seconds - 15) < 1e-6 && RealBodyAt(actor, spans, 900, 60).span == 1);
  CHECK(!RealBodyAt(actor, spans, 1300, 60).any());     // the recording is over
  // Cut to begin in the first ride.
  Shot shot;
  shot.length = 1200;
  Item car = NewItem(7, ItemKind::Vehicle, "Car"), other = NewItem(8, ItemKind::Vehicle, "Other");
  shot.items = {car, other, actor};
  CHECK(TrimShot(&shot, 300, 1000, 60, MeasuredGaits()));
  const Item& cut = shot.items[2];
  spans = BodySpansOf(cut, {}, 60, all);
  CHECK(!spans.empty() && std::fabs(RealBodyAt(cut, spans, 0, 60).seconds - 5) < 1e-4);
  CHECK(std::fabs(RealBodyAt(cut, spans, 600, 60).seconds - 15) < 1e-4);
  // Another seat has nothing of it; nor a copy, who is on foot.
  Film film;
  film.fps = 60;
  Shot open;
  open.length = 1200;
  open.items = {car, other, actor};
  film.shots.push_back(open);
  Document doc(film);
  CHECK(!CopyOfActor(actor, {1, 0, 0}).seat_body.has());
  CHECK(SeatActor(&doc, 5, 8, 0));
  CHECK(!doc.shot().items[2].seat_body.has());
}

// In the seat before the walk to the vehicle is over, as when the bar of its drive was moved to the film's start: they move as they
// did in the seat, and before it as they walked. Fails if the walk has them until it ends, and nothing recorded is played till then.
void TestInItBeforeTheWalkIsOver() {
  const BodyTrack track = TrackOver({{0, 20}});
  const auto all = [&](const BodyUse&) { return &track; };
  Item actor = Walker(4);
  actor.rides = 7;
  actor.seat_body.file = kFile;
  actor.seat_body.from = 5;
  for (const int from : {110, 0}) {
    actor.rides_from = actor.seat_body_at = from;
    const std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, all);
    for (const int frame : {0, 60, 110, 170, 239, 240, 400}) {
      const BodyMoment now = RealBodyAt(actor, spans, frame, 60);
      const bool sits = frame >= actor.seat_body_at;
      CHECK(now.inside && now.body == 1 && (spans[static_cast<size_t>(now.span)].walk < 0) == sits);
      CHECK(std::fabs(now.seconds - (sits ? 5 + (frame - actor.seat_body_at) / 60.0 : frame / 60.0)) < 1e-4);
    }
  }
}

void TestGettingInByTheRecording() {
  const BodyTrack track = TrackOver({{0, 20}});
  const auto all = [&](const BodyUse&) { return &track; };
  Item actor = Walker(3);
  std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, all);
  // On foot in the recording, the seat set by hand: ten frames on they get in by the game's own movement.
  const double by_hand = RideReach(actor, 60);
  CHECK(RealUpTo(spans, 180, by_hand) && !RealUpTo(spans, 190, by_hand) && !RealUpTo(spans, 100, by_hand));
  CHECK(RealFrom(spans, 0, by_hand) && !RealFrom(spans, -10, by_hand) && !RealFrom(spans, 50, by_hand));
  CHECK(!RealUpTo({}, 0, by_hand) && !RealFrom({}, 0, by_hand));
  actor.seat_body.file = kFile;
  CHECK(RealUpTo(spans, 190, RideReach(actor, 60)) && !RealUpTo(spans, 200, RideReach(actor, 60)) && !RealUpTo(spans, 100, RideReach(actor, 60)));
  // The seat is the recorder's next look after the walk's last: at 30, 20 and 15 frames a second of the game, or with a
  // short hitch between them.
  for (const double seconds : {0.0382, 0.05, 1.0 / 15, 0.2}) {
    for (const int fps : {24, 30, 60}) {
      const std::vector<BodySpan> one = BodySpansOf(actor, BlocksOf(actor, fps), fps, all);
      CHECK(!one.empty());
      if (one.empty()) continue;
      CHECK(RealUpTo(one, one.back().until + seconds * fps, RideReach(actor, fps)));
      CHECK(RealFrom(one, one.front().from - seconds * fps, RideReach(actor, fps)));
    }
  }
}

void TestTheSwitchAndTheFilesOfAFilm() {
  Film film;
  film.fps = 60;
  Shot shot;
  shot.length = 600;
  shot.items = {Walker(10)};
  shot.items[0].seat_body.file = kFile;
  Item second = Walker(10);
  second.id = 6;
  second.walks[0].body.file = "fedcba9876543210";
  shot.items.push_back(second);
  film.shots.push_back(shot);
  CHECK((MovementFilesOf(film) == std::vector<std::string>{kFile, "fedcba9876543210"}));
  Document doc(film);
  CHECK(!PlayRealMovement(&doc, 5, kFile, true));
  CHECK(PlayRealMovement(&doc, 5, kFile, false));
  CHECK(!doc.shot().items[0].walks[0].body.on && !doc.shot().items[0].seat_body.on && doc.shot().items[1].walks[0].body.on);
  CHECK(MovementFilesOf(doc.film()).size() == 2);   // kept for when it is switched on again
  CHECK(doc.Undo() && doc.shot().items[0].walks[0].body.on && doc.shot().items[0].seat_body.on);
  CHECK(doc.Redo() && !doc.shot().items[0].walks[0].body.on);
  CHECK(!PlayRealMovement(&doc, 5, "", false) && !PlayRealMovement(&doc, 99, kFile, true));
  CHECK(CopyOfActor(doc.shot().items[1], {1, 0, 0}).walks[0].body.has());   // a copy moves as its source
}

void TestTheFilmsFile() {
  Film film;
  film.fps = 60;
  Shot shot;
  shot.length = 600;
  Item actor = Walker(10);
  actor.walks[0].body.track = 3;
  actor.walks[0].body.from = 1.25f;
  actor.walks[0].body.meets = 0.75f;
  actor.walks[0].body.died = 2.5f;
  actor.rides = 7;
  actor.rides_from = 600;
  actor.seat_body.file = "fedcba9876543210";
  actor.seat_body.on = false;
  actor.seat_body_at = 600;
  shot.items = {actor, NewItem(7, ItemKind::Vehicle, "Car")};
  film.shots.push_back(shot);
  Film back;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &back, &error));
  const Item& read = back.shots[0].items[0];
  CHECK(read.walks.size() == 1 && read.walks[0].body == actor.walks[0].body);
  CHECK(read.seat_body == actor.seat_body && read.seat_body_at == 600);
  // A film without any says nothing of it, and one that says nonsense has none.
  film.shots[0].items[0].walks[0].body = {};
  film.shots[0].items[0].seat_body = {};
  CHECK(FilmToText(film).find("movement") == std::string::npos);
  const auto with = [&](const std::string& movement) {
    std::string text = FilmToText(film);
    const std::string before = "\"take\": ";
    text.insert(text.find(before), "\"movement\": " + movement + ", ");
    Film odd;
    CHECK(FilmFromText(text, &odd, &error));
    return odd.shots[0].items[0].walks.empty() ? BodyUse{} : odd.shots[0].items[0].walks[0].body;
  };
  CHECK(!with("{\"file\": \"../../../etc/passwd\"}").has());
  CHECK(!with("7").has() && !with("{\"track\": 2}").has());
  const BodyUse use = with("{\"file\": \"0123456789abcdef\", \"track\": -4, \"from\": -3, \"walk_again\": 1}");
  CHECK(use.has() && use.track == 0 && use.from == 0 && use.on && use.meets == -1 && use.died == -1);
  CHECK(with("{\"file\": \"0123456789abcdef\", \"track\": 100000}").track == static_cast<int>(kBodyMostTracks) - 1);
}

// A recording on foot, with someone beside: each item gets its own track, from its own first moment.
void TestARecordingBringsItsMovement() {
  Recording recording;
  recording.seconds = 8;
  recording.body = Samples(100, 108);
  recording.movement = kFile;
  recording.movement_track = 0;
  recording.movement_from = 99.5;
  OtherTrack other;
  other.kit = "a_m_y_beach_01";
  other.name = "Passer-by";
  other.movement = 2;
  other.movement_from = 0.5;
  for (BodySample sample : Samples(3, 7)) {
    OtherSample one;
    one.body = sample;
    one.body.place[0] += 3;
    other.samples.push_back(one);
  }
  recording.others.push_back(other);
  Document doc{Film(GameFilm())};
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "", recording, MeasuredGaits());
  CHECK(made.item != 0 && made.others.size() == 1);
  const Item* you = nullptr;
  const Item* passer = nullptr;
  for (const Item& item : doc.shot().items) {
    if (item.id == made.item) you = &item;
    if (!made.others.empty() && item.id == made.others[0]) passer = &item;
  }
  CHECK(you && you->walks.size() == 1 && you->walks[0].body.file == kFile && std::fabs(you->walks[0].body.from - 0.5f) < 1e-5f);
  CHECK(passer && passer->walks[0].body.track == 2 && std::fabs(passer->walks[0].body.from - 3.5f) < 1e-3f);
  // Without it a recording is as it was.
  recording.movement.clear();
  Document old{Film(GameFilm())};
  AddRecordedWalk(&old, 0, "player_story000_00", "You", "", recording, MeasuredGaits());
  CHECK(MovementFilesOf(old.film()).empty());
}

void TestADriveBringsItsMovement() {
  Recording recording;
  recording.seconds = 14;
  recording.body = Samples(50, 64);
  recording.car = Samples(54, 60);
  recording.car_from = 4;
  recording.movement = kFile;
  recording.movement_track = 0;
  recording.movement_from = 50;
  RecordedDriver driver;
  driver.kit = "player_story000_00";
  driver.name = "You";
  Document doc{Film(GameFilm())};
  const Recorded made = AddRecordedDrive(&doc, 0, "Game/Car", "Car", "", recording, MeasuredGaits(), &driver);
  const Item* you = nullptr;
  for (const Item& item : doc.shot().items) {
    if (item.id == made.driver) you = &item;
  }
  CHECK(you && you->walks.size() == 2 && you->seat_body.has());
  if (!you || you->walks.size() != 2) return;
  const int fps = doc.film().fps;
  CHECK(you->walks[0].body.from == 0);
  CHECK(std::fabs(you->walks[1].body.from - 10.0f) < 0.05f);
  CHECK(you->seat_body_at == you->rides_from && std::fabs(you->seat_body.from - static_cast<float>(you->rides_from) / static_cast<float>(fps)) < 1e-3f);
  // The whole film long the body's second is the film's.
  const BodyTrack track = TrackOver({{0, 14}});
  const std::vector<BodySpan> spans = BodySpansOf(*you, WalkBlocksOf(*you, fps, MeasuredGaits()), fps, [&](const BodyUse&) { return &track; });
  CHECK(spans.size() == 3);
  for (int frame = 0; frame < 13 * fps; frame += 11) {
    const BodyMoment now = RealBodyAt(*you, spans, frame, fps);
    CHECK(now.body == 1 && std::fabs(now.seconds - static_cast<double>(frame) / fps) < 0.04);
  }
  CHECK(RealUpTo(spans, you->rides_from, RideReach(*you, fps)) && RealFrom(spans, you->rides_until, RideReach(*you, fps)));
}

// Who was first seen a moment into the recording moves as they did at each moment, and is in their first pose before that. Fails if
// the whole movement comes by that moment too early.
void TestWhoWasSeenALittleLateMovesInTime() {
  for (const double from : {0.1, 0.2}) {
    Recording recording;
    recording.seconds = 7;
    recording.body = Samples(3, 10);
    recording.movement = kFile;
    recording.movement_from = 3;
    OtherTrack other;
    other.kit = "ped";
    other.key = 5;
    other.movement = 2;
    for (const BodySample& sample : Samples(from, 7)) {
      OtherSample one;
      one.body = sample;
      other.samples.push_back(one);
    }
    recording.others.push_back(other);
    Document doc{Film(GameFilm())};
    const int fps = doc.film().fps;
    const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "", recording, MeasuredGaits());
    const Item* they = nullptr;
    for (const Item& item : doc.shot().items) {
      if (item.id == made.Of(5)) they = &item;
    }
    CHECK(they && they->walks.size() == 1 && they->walks[0].start == 0);
    if (!they) continue;
    const BodyTrack track = TrackOver({{from, 7}});
    const std::vector<BodySpan> spans = BodySpansOf(*they, WalkBlocksOf(*they, fps, MeasuredGaits()), fps, [&](const BodyUse&) { return &track; });
    CHECK(spans.size() == 1);
    for (int frame = 0; frame < 6.9 * fps; frame += 5) {
      const BodyMoment now = RealBodyAt(*they, spans, frame, fps);
      CHECK(now.body == 1 && std::fabs(now.seconds - static_cast<double>(frame) / fps) < 1e-3);
    }
  }
}

// Which moment the poses belong to is told by the foot that stands.
void TestFeetTellTheMoment() {
  for (const int late : {-1, 0, 1}) {
    FootSlide slide;
    // Now faster, now slower, each foot stands for half a second where the body is in the middle of it.
    const auto along = [](double t) { return 1.5 * t + 0.25 * std::sin(4.0 * t); };
    const auto gait = [&](double t, int foot, float out[3]) {
      const double begun = std::floor(t - 0.5 * foot) + 0.5 * foot, into = t - begun;
      const double stands = along(begun + 0.25), next = along(begun + 1.25);
      const double part = std::clamp((into - 0.5) * 2.0, 0.0, 1.0), swung = part * part * (3 - 2 * part);
      out[0] = foot ? 0.1f : -0.1f;
      out[1] = static_cast<float>(-0.98 + 0.13 * std::sin(part * kPi) * std::sin(part * kPi));
      out[2] = static_cast<float>(-(stands + (next - stands) * swung - along(t)));
    };
    const float heading = 0.7f;
    for (int i = 0; i < 400; ++i) {
      const double t = i / 60.0;
      const WalkPoint body{static_cast<float>(-std::sin(heading) * along(t)), 1, static_cast<float>(-std::cos(heading) * along(t))};
      float left[3], right[3];
      gait(t - late / 60.0, 0, left);
      gait(t - late / 60.0, 1, right);
      slide.Add(t, body, heading, left, right);
    }
    int best = -1;
    for (int shift = 0; shift <= 1; ++shift) {
      if (slide.Speed(shift) < slide.Speed(best)) best = shift;
    }
    CHECK(best == late);
    CHECK(slide.Speed(late) >= 0 && slide.Speed(late) < 0.1f);
  }
  FootSlide none;
  CHECK(none.Speed(0) < 0);
}

}  // namespace

namespace {

// Those who have fallen lie there to the end of the film: who comes later has as much room as if they were not there.
void TestTheFallenTakeNoRoomOfTheOthers() {
  CHECK(RoomForABody(false, false, {0, 0, kMostFallenPlayed}) && RoomForABody(false, false, {kMostUpPlayed - 1, 0, 24}));
  CHECK(!RoomForABody(false, false, {kMostUpPlayed, 0, 0}));
  CHECK(RoomForABody(true, false, {kMostUpPlayed, 0, 24}) && !RoomForABody(true, false, {0, 0, kMostFallenPlayed}));
}

// A room full of people who only stand there, and the lead comes in: he moves as recorded, and one of them gives his place.
void TestWhoStandsThereTakesNoRoomOfWhoMoves() {
  for (int moving = 0; moving <= kMostUpPlayed; ++moving) {
    const BodiesPlayed full = {moving, kMostUpPlayed - moving, 3};
    CHECK(RoomForABody(false, false, full) == (moving < kMostUpPlayed) && !RoomForABody(false, true, full));
    CHECK(NeedsAHeldPlace(false, false, full) == (moving < kMostUpPlayed) && !NeedsAHeldPlace(false, true, full));
    CHECK(!NeedsAHeldPlace(true, false, full));
  }
  CHECK(RoomForABody(false, true, {3, 4, 0}) && !NeedsAHeldPlace(false, false, {3, 4, 0}));
}

// The lead's other body goes along with them unseen: never in the place of somebody in the scene, nor in the last one free.
void TestWhoGoesAlongUnseenLeavesRoom() {
  for (int moving = 0; moving <= kMostUpPlayed; ++moving) {
    CHECK(RoomForOneUnseen({moving, 0, kMostFallenPlayed}) == (moving <= kMostUpPlayed - 2));
    CHECK(RoomForOneUnseen({0, moving, 0}) == (moving <= kMostUpPlayed - 2));
    CHECK(RoomForOneUnseen({moving, 0, 0, 1}) == (moving <= kMostUpPlayed - 3));
  }
}

// Whoever is in the scene comes first, also one who only holds a pose, and also when the unseen ones had their places before them.
void TestTheUnseenGiveTheirsFirst() {
  for (int unseen = 1; unseen <= 3; ++unseen) {
    for (int moving = 0; moving + unseen <= kMostUpPlayed; ++moving) {
      const BodiesPlayed full = {moving, kMostUpPlayed - unseen - moving, 3, unseen};
      for (const bool holds : {false, true}) CHECK(RoomForABody(false, holds, full) && !NeedsAHeldPlace(false, holds, full));
      CHECK(NeedsAnUnseenPlace(false, full) && !NeedsAnUnseenPlace(true, full));
    }
  }
  // While there is room they keep what they have, and without them it is as it was.
  CHECK(!NeedsAnUnseenPlace(false, {kMostUpPlayed - 2, 0, 0, 1}) && !NeedsAnUnseenPlace(false, {3, kMostUpPlayed - 3, 0}));
  CHECK(!RoomForABody(false, true, {3, kMostUpPlayed - 3, 0}));
}

// Asked for tick by tick, where a take and its track meet is worked out once, and the body is to the last bit where BodyPlace
// has it. Anything that follows from changes, and it is worked out anew.
void TestTheKeptPlaceIsTheSame() {
  const BodyTrack track = TrackOver({{0.05, 10}});
  Film film;
  film.shots.emplace_back();
  film.shots[0].length = 1200;
  film.shots[0].items.push_back(Walker(10));
  film.shots.push_back(film.shots[0]);
  Document doc(film);
  Item actor = doc.shot().items[0];   // changed without the document's knowing
  std::vector<WalkBlock> blocks = BlocksOf(actor);
  std::vector<BodySpan> spans = BodySpansOf(actor, blocks, 60, [&](const BodyUse&) { return &track; });
  CHECK(spans.size() == 1);
  if (spans.size() != 1) return;
  KeptBodyPlace kept;
  BodyReader reader, other;
  BodyPose pose;
  uint64_t made = 0;
  // How many times it was worked out for these moments of the track.
  const auto anew = [&](const BodyTrack& of) {
    for (double at = 0.1; at < 10; at += 0.37) {
      CHECK(reader.At(of, at, &pose));
      WalkPoint should{}, is{};
      float should_face = 0, faces = 0;
      const bool can = BodyPlace(of, &other, actor.walks[0], blocks[0], spans[0], pose.body, &should, &should_face);
      CHECK(kept.Of(doc, of, &other, actor.walks[0], blocks[0], spans[0], pose.body, &is, &faces) == can);
      CHECK(is == should && faces == should_face);
    }
    const uint64_t more = kept.made() - made;
    made = kept.made();
    return more;
  };
  CHECK(anew(track) == 1 && anew(track) == 0);
  const auto changed = [&](const auto& change) {
    change();
    CHECK(anew(track) == 1 && anew(track) == 0);
  };
  // The document: an edit, its undo, another shot, another film.
  changed([&] { doc.EditItem(5, "Rename")->name = "Other"; });
  changed([&] { doc.Undo(); });
  changed([&] { doc.SelectShot(1); });
  changed([&] { doc = Document(film); });
  // Where the take is played from, where its span begins, and its own words about its track.
  changed([&] { blocks[0].from[0] += 30; });
  changed([&] { blocks[0].from[1] += 1; });
  changed([&] { blocks[0].from[2] -= 4; });
  changed([&] { blocks[0].from_heading += 1; });
  changed([&] { spans[0].at += 0.5; });
  changed([&] { actor.walks[0].body.from = 0.25f; });
  changed([&] { actor.walks[0].body.meets = 2; });
  changed([&] { actor.walks[0].body.died = 1; });
  changed([&] { actor.walks[0].take.pop_back(); });
  const std::vector<BodyKey> before = std::move(actor.walks[0].take);
  changed([&] {
    actor.walks[0].take = before;
    for (BodyKey& key : actor.walks[0].take) key.place[0] *= 0.5f;
  });
  // Another track.
  const BodyTrack second = TrackOver({{1, 10}});
  spans[0].use.track = 1;
  CHECK(anew(second) == 1 && anew(second) == 0);
  spans[0].use.file = "fedcba9876543210";
  CHECK(anew(track) == 1 && anew(track) == 0);
  // A body that has no place then has none, and asks for nothing.
  WalkPoint place{};
  float heading = 0;
  CHECK(!KeptBodyPlace().Of(doc, track, &other, actor.walks[0], blocks[0], spans[0], BodyBone{}, &place, &heading));
}

}  // namespace

int main() {
  TestTheFallenTakeNoRoomOfTheOthers();
  TestWhoStandsThereTakesNoRoomOfWhoMoves();
  TestWhoGoesAlongUnseenLeavesRoom();
  TestTheUnseenGiveTheirsFirst();
  TestATakePlaysItsBody();
  TestWhatWasNotSeenIsWalked();
  TestWhoGotUpMeanwhileWalks();
  TestWhatElseMovesTheBody();
  TestTheBodyIsWhereItWas();
  TestTheKeptPlaceIsTheSame();
  TestTheFeetAreOnTheGround();
  TestAWalkFromASeat();
  TestATrimmedTakeGoesOn();
  TestTheDeadFallAsTheyDid();
  TestAFallNotSeenIsTheGames();
  TestAFallTheRecordingStoppedInIsKept();
  TestWhoLiesAsTheTakeEndsLiesOn();
  TestWhoLiesOnLiesInACutFilmToo();
  TestThePlanSaysWhoLiesOn();
  TestTheLastLookElsewhereIsNotTheirs();
  TestTheHurtLieUntilTheyDie();
  TestACutAfterTheDeathKeepsTheBody();
  TestACutBeforeTheDeathKeepsTheHurt();
  TestTheHurtAreHeldWhereTheirTrackEnds();
  TestACutTellsAFallAsTheWholeDoes();
  TestACutOnTheLastFrameKeepsTheBody();
  TestAKeptFall();
  TestInASeat();
  TestInItBeforeTheWalkIsOver();
  TestGettingInByTheRecording();
  TestTheSwitchAndTheFilesOfAFilm();
  TestTheFilmsFile();
  TestARecordingBringsItsMovement();
  TestWhoWasSeenALittleLateMovesInTime();
  TestADriveBringsItsMovement();
  TestFeetTellTheMoment();
  return test::Finish("body_play_tests");
}
