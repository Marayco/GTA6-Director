#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/actor_copy.h"
#include "core/body_play.h"
#include "core/film_io.h"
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

void TestGettingInByTheRecording() {
  const BodyTrack track = TrackOver({{0, 20}});
  const auto all = [&](const BodyUse&) { return &track; };
  Item actor = Walker(3);
  std::vector<BodySpan> spans = BodySpansOf(actor, BlocksOf(actor), 60, all);
  CHECK(RealUpTo(spans, 180) && !RealUpTo(spans, 200) && !RealUpTo(spans, 100));
  CHECK(RealFrom(spans, 0) && !RealFrom(spans, 50));
  CHECK(!RealUpTo({}, 0) && !RealFrom({}, 0));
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
  CHECK(use.has() && use.track == 0 && use.from == 0 && use.on);
  CHECK(with("{\"file\": \"0123456789abcdef\", \"track\": 100000}").track == 63);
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
  CHECK(RealUpTo(spans, you->rides_from) && RealFrom(spans, you->rides_until));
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

int main() {
  TestATakePlaysItsBody();
  TestWhatWasNotSeenIsWalked();
  TestWhatElseMovesTheBody();
  TestTheBodyIsWhereItWas();
  TestAWalkFromASeat();
  TestATrimmedTakeGoesOn();
  TestInASeat();
  TestGettingInByTheRecording();
  TestTheSwitchAndTheFilesOfAFilm();
  TestTheFilmsFile();
  TestARecordingBringsItsMovement();
  TestADriveBringsItsMovement();
  TestFeetTellTheMoment();
  return test::Finish("body_play_tests");
}
