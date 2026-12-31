// A path that is recorded for an actor (core/record_path.h): it begins at the playhead and is gone where it was played, only what the
// actor did in its time gives way, and all of it is one step of undo.

#include <cmath>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/record_path.h"
#include "core/take_gun.h"
#include "core/trim.h"
#include "core/walk_plan.h"
#include "core/world_doors.h"

using namespace gta6d;

namespace {

constexpr int kFps = 60;
constexpr uint32_t kPistol = 0x5875B5DCu;
constexpr char kStep[] = "record-take";

bool Near(double a, double b, double within = 0.02) { return std::fabs(a - b) <= within; }
bool At(const WalkPoint& p, double x, double z, double within = 0.02) { return Near(p[0], x, within) && Near(p[2], z, within); }

Item AnActor() {
  Item actor;
  actor.id = 5;
  actor.kind = ItemKind::Actor;
  actor.name = "Jason";
  actor.marked = true;
  return actor;
}

Walk Drawn(int start, std::vector<WalkPoint> points) {
  Walk walk;
  walk.start = start;
  walk.points = std::move(points);
  return walk;
}

// A take of `seconds`, a metre a second along x from `place`.
Walk Taken(const char* name, int start, float seconds, WalkPoint place) {
  Walk walk;
  walk.start = start;
  walk.name = name;
  for (int i = 0; i <= static_cast<int>(seconds * 2); ++i) {
    BodyKey key;
    key.seconds = 0.5f * static_cast<float>(i);
    key.place = {place[0] + key.seconds, place[1], place[2]};
    key.heading = -1.5707963f;
    walk.take.push_back(key);
  }
  return walk;
}

Stand StandsAt(const Item& actor, double frame) { return StandOf(actor, frame, kFps, MeasuredGaits()); }

// As the director puts one on an actor's row.
void Record(Item* actor, Walk path) {
  SetAtItsPlace(&path, *actor);
  ClearForPath(actor, path, kFps, MeasuredGaits());
  PlaceTake(actor, std::move(path), {}, kFps, MeasuredGaits());
}

// Each of the walks where it says it begins: none was pushed along by the one before.
bool KeepsItsFrames(const Item& actor) {
  const std::vector<WalkBlock> blocks = WalkBlocksOf(actor, kFps, MeasuredGaits());
  for (size_t i = 0; i < blocks.size(); ++i) {
    if (blocks[i].start != actor.walks[i].start) return false;
    if (i > 0 && blocks[i].start < blocks[i - 1].start + blocks[i - 1].frames) return false;
  }
  return true;
}

void ItIsGoneWhereItWasPlayed() {
  Item actor = AnActor();
  actor.position[0] = 100;
  actor.heading = 40;
  Record(&actor, Taken("Take 1", 90, 4, {100.3f, 2, 7}));
  CHECK(actor.walks.size() == 1 && actor.walks[0].start == 90);
  CHECK(At(StandsAt(actor, 0).position, 100, 0));
  for (int i = 0; i <= 4; ++i) {
    const Stand stand = StandsAt(actor, 90 + i * 60);
    CHECK(At(stand.position, 100.3 + i, 7) && Near(stand.position[1], 2));
    CHECK(Near(std::remainder(stand.heading + 1.5707963, 6.2831853), 0));
  }
  // It goes with the mark.
  actor.position[2] += 10;
  CHECK(At(StandsAt(actor, 150).position, 101.3, 17));
}

// A drawn walk of 40 m along z, and a path recorded from 5 s into it.
void ADrawnWalkGivesWayInItsTime() {
  Item actor = AnActor();
  actor.walks.push_back(Drawn(0, {{0, 0, 10}, {0, 0, 20}, {0, 0, 40}}));
  const Item was = actor;
  OnPath begins;
  CHECK(PathBegins(actor, 300, kFps, MeasuredGaits(), nullptr, &begins));
  CHECK(begins.position[2] > 3 && begins.position[2] < StandsAt(was, 300).position[2] + 0.01);
  Record(&actor, Taken("Take 1", 300, 4, begins.position));
  CHECK(actor.walks.size() == 3 && KeepsItsFrames(actor));
  if (actor.walks.size() != 3) return;
  // Up to there it goes its way, and comes to a stand where the person was put.
  CHECK(actor.walks[0].start == 0 && !IsTake(actor.walks[0]) && actor.walks[0].points.size() == 1);
  CHECK(At(StandsAt(actor, 120).position, 0, StandsAt(was, 120).position[2]));
  CHECK(At(StandsAt(actor, 299.9).position, begins.position[0], begins.position[2], 0.05));
  // Then the path, from the playhead on.
  CHECK(actor.walks[1].start == 300 && At(StandsAt(actor, 420).position, 2, begins.position[2]));
  // And from where it ended on to what was ahead: at 9 s it was past the point at 10 m, not the one at 20 m.
  CHECK(actor.walks[2].start == 540 && actor.walks[2].points.size() == 2);
  CHECK(At(StandsAt(actor, 541).position, 4, begins.position[2]) && At(StandsAt(actor, 9000).position, 0, 40));
}

void AWalkThatHardlyBeganGoes() {
  Item actor = AnActor();
  actor.walks.push_back(Drawn(100, {{0, 0, 20}}));
  OnPath begins;
  CHECK(PathBegins(actor, 110, kFps, MeasuredGaits(), nullptr, &begins) && At(begins.position, 0, 0));
  Record(&actor, Taken("Take 1", 110, 30, {0, 0, 0}));
  CHECK(actor.walks.size() == 1 && actor.walks[0].start == 110);
}

// Before the path, after it, and nothing under way: the walks stay as they were.
void WhatIsNotInItsTimeStays() {
  Item actor = AnActor();
  actor.walks = {Drawn(0, {{0, 0, 3}}), Drawn(1200, {{5, 0, 5}})};
  OnPath begins;
  CHECK(!PathBegins(actor, 600, kFps, MeasuredGaits(), nullptr, &begins));
  Record(&actor, Taken("Take 1", 600, 3, {0, 0, 3}));
  CHECK(actor.walks.size() == 3 && actor.walks[0].points.size() == 1 && actor.walks[0].points[0][2] == 3);
  CHECK(actor.walks[1].start == 600 && actor.walks[2].start == 1200 && KeepsItsFrames(actor));
  CHECK(At(StandsAt(actor, 5000).position, 5, 5));
}

// Rounded corners and a change of gait: cut in time, gait keys with their walk.
void ARunRoundCorners() {
  Item actor = AnActor();
  Walk walk = Drawn(30, {{0, 0, 8}, {8, 0, 8}, {8, 0, 16}, {16, 0, 16}});
  walk.curve = 1;
  walk.gait_keys = {{120, Gait::Run}, {330, Gait::Walk}};
  actor.walks.push_back(walk);
  const int end = WalksEnd(WalkBlocksOf(actor, kFps, MeasuredGaits()));
  for (int frame = 60; frame < end; frame += 17) {
    Item one = actor;
    OnPath begins;
    CHECK(PathBegins(one, frame, kFps, MeasuredGaits(), nullptr, &begins));
    Record(&one, Taken("Take 1", frame, 0.5f, begins.position));
    CHECK(KeepsItsFrames(one));
    CHECK(StandsAt(one, frame).walk >= 0 && one.walks[static_cast<size_t>(StandsAt(one, frame).walk)].start == frame);
    CHECK(At(StandsAt(one, frame - 0.01).position, begins.position[0], begins.position[2], 0.05));
    // It gets there all the same, unless it was there but for a centimetre when the path ended.
    CHECK(At(StandsAt(one, 90000).position, 16, 16) || At(StandsAt(actor, frame + 30).position, 16, 16, 0.011));
  }
}

void ATakeIsRecordedAnew() {
  Item actor = AnActor();
  Record(&actor, Taken("Take 1", 60, 8, {0, 0, 0}));
  // From its beginning: all of it.
  Item again = actor;
  Record(&again, Taken("Take 2", 60, 2, {0, 0, 5}));
  CHECK(again.walks.size() == 1 && again.walks[0].name == "Take 2");
  // From its middle: up to there it stays, and what comes after goes, for the path ends elsewhere.
  Item half = actor;
  Record(&half, Taken("Take 2", 240, 2, {3, 0, 5}));
  CHECK(half.walks.size() == 2 && half.walks[0].name == "Take 1" && half.walks[1].start == 240 && KeepsItsFrames(half));
  CHECK(At(StandsAt(half, 180).position, 2, 0) && At(StandsAt(half, 300).position, 4, 5) && At(StandsAt(half, 5000).position, 5, 5));
  // It ends where the take has the actor then: the take goes on.
  Item in = actor;
  Record(&in, Taken("Take 2", 240, 2, {3.2f, 0, 0.5f}));
  CHECK(in.walks.size() == 3 && KeepsItsFrames(in));
  CHECK(At(StandsAt(in, 420).position, 6, 0) && At(StandsAt(in, 539).position, 8, 0, 0.05));
}

// A later take did not say where it is: it went on from where the actor was. Something before it is another way now.
void ALaterTakeStaysWhereItIs() {
  Item actor = AnActor();
  actor.walks = {Drawn(0, {{0, 0, 3}}), Taken("Take 1", 900, 4, {0, 0, 0})};
  const WalkPoint was = StandsAt(actor, 1000).position;
  Record(&actor, Taken("Take 2", 500, 3, {20, 0, 20}));
  CHECK(actor.walks.size() == 3 && At(StandsAt(actor, 1000).position, was[0], was[2]));
}

void PerformancesGiveWay() {
  Item actor = AnActor();
  Clip clip;
  clip.start = 0;
  clip.length = 600;
  clip.label = "Dance";
  clip.to_end = true;
  actor.clips = {clip};
  Record(&actor, Taken("Take 1", 120, 3, {0, 0, 0}));
  CHECK(actor.clips.size() == 2);
  if (actor.clips.size() != 2) return;
  CHECK(actor.clips[0].start == 0 && actor.clips[0].length == 120 && !actor.clips[0].to_end && actor.clips[0].in == 0);
  CHECK(actor.clips[1].start == 300 && actor.clips[1].length == 300 && actor.clips[1].to_end && actor.clips[1].in == 300);
}

// A gun with a shot in each second of a take of 8 s from frame 60.
Item WithShots() {
  Item actor = AnActor();
  Gunplay gun;
  gun.held = {{0, kPistol}};
  for (int i = 0; i < 8; ++i) {
    GunShot& shot = gun.shots.emplace_back();
    shot.frame = 30 + 60 * i;
    shot.weapon = kPistol;
  }
  Walk take = Taken("Take 1", 60, 8, {0, 0, 0});
  SetAtItsPlace(&take, actor);
  PlaceTake(&actor, std::move(take), gun, kFps, MeasuredGaits());
  return actor;
}
std::vector<int> Shots(const Item& actor) {
  std::vector<int> frames;
  for (const GunShot& shot : actor.gun.shots) frames.push_back(shot.frame);
  return frames;
}

Film WithActor(const Item& actor) {
  Film film = GameFilm();
  film.shots.front().items.push_back(actor);
  film.shots.front().length = 900;
  return film;
}
const Item& Its(const Document& doc) { return doc.shot().items.back(); }

void WhatWasDoneInATakeGoesWithWhatIsLeft() {
  Document doc(WithActor(WithShots()));
  WorldDoor door;
  door.id = 77;
  door.by = 5;
  door.keys = {{100, 0.0f}, {130, 1.0f}, {400, 1.0f}, {430, 0.0f}};
  doc.EditShot("door")->doors = {door};
  const std::string before = FilmToText(doc.film());
  Walk path = Taken("Take 2", 240, 2, {3, 0, 5});
  SetAtItsPlace(&path, Its(doc));
  ClearForPath(&doc, 5, path, MeasuredGaits(), nullptr, "Record path", kStep);
  PlaceTake(doc.EditItem(5, "Record path", kStep), path, {}, kFps, MeasuredGaits());
  doc.EndGesture();
  CHECK(Its(doc).walks.size() == 2);
  CHECK(Shots(Its(doc)) == (std::vector<int>{90, 150, 210}));   // those of the part that is gone went with it
  CHECK(doc.shot().doors.size() == 1 && doc.shot().doors[0].keys.size() == 2 && doc.shot().doors[0].keys.back().frame == 130);
  // Saved and opened it is the same, and one step takes it all back.
  const std::string text = FilmToText(doc.film());
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error) && FilmToText(read) == text);
  CHECK(At(StandsAt(read.shots.front().items.back(), 300).position, 4, 5));
  doc.Undo();
  CHECK(FilmToText(doc.film()) == before);
}

void APieceInTheMiddleKeepsTheShotsAround() {
  Item actor = WithShots();
  Document doc(WithActor(actor));
  Walk path = Taken("Take 2", 240, 2, {3, 0, 0.4f});
  SetAtItsPlace(&path, Its(doc));
  ClearForPath(&doc, 5, path, MeasuredGaits(), nullptr, "Record path", kStep);
  Item* edit = doc.EditItem(5, "Record path", kStep);
  PlaceTake(edit, path, {}, kFps, MeasuredGaits());
  CHECK(edit->walks.size() == 3 && Shots(*edit) == (std::vector<int>{90, 150, 210, 390, 450, 510}));
}

void AnEndIsDragged() {
  const Item actor = WithShots();
  // Two seconds off its beginning: what is left is where and when it was.
  Item cut = actor;
  cut.walks = TrimmedTake(actor, 0, 180, 540, kFps, MeasuredGaits());
  CHECK(cut.walks.size() == 1 && cut.walks[0].start == 180 && Near(TakeSeconds(cut.walks[0].take), 6));
  CHECK(At(StandsAt(cut, 300).position, 4, 0));
  CarryGun(&cut.gun, actor.walks, cut.walks, kFps, &cut);
  CHECK(Shots(cut) == (std::vector<int>{210, 270, 330, 390, 450, 510}));
  // Then three off its end.
  Item less = cut;
  less.walks = TrimmedTake(cut, 0, 180, 360, kFps, MeasuredGaits());
  CHECK(less.walks.size() == 1 && WalksEnd(WalkBlocksOf(less, kFps, MeasuredGaits())) == 360);
  CarryGun(&less.gun, cut.walks, less.walks, kFps, &less);
  CHECK(Shots(less) == (std::vector<int>{210, 270, 330}));
  // Never to nothing, never to more than it has; a drawn walk is not cut.
  CHECK(TrimmedTake(actor, 0, 60, 540, kFps, MeasuredGaits()).empty() && TrimmedTake(actor, 0, -50, 900, kFps, MeasuredGaits()).empty());
  const std::vector<Walk> least = TrimmedTake(actor, 0, 5000, 5000, kFps, MeasuredGaits());
  CHECK(least.size() == 1 && Near(TakeSeconds(least[0].take), 0.1));
  Item drawn = AnActor();
  drawn.walks = {Drawn(0, {{0, 0, 9}})};
  CHECK(TrimmedTake(drawn, 0, 10, 50, kFps, MeasuredGaits()).empty());
  // The recorded movement and the jumps go along.
  Item moved = actor;
  moved.walks[0].body.file = "0123456789abcdef";
  moved.walks[0].body.from = 1.5f;
  moved.walks[0].jumps = {1.0f, 3.0f, 7.5f};
  const std::vector<Walk> part = TrimmedTake(moved, 0, 180, 480, kFps, MeasuredGaits());
  CHECK(part.size() == 1 && Near(part[0].body.from, 3.5) && part[0].jumps == std::vector<float>{1.0f});
}

// Whatever the actor did: the path is there from the playhead on, where it was gone; a take before or after it is where and when it was,
// frame by frame; and one that is cut by an end stays there with those after it.
void WhateverWasThere() {
  std::mt19937 random(20261230);
  const auto any = [&](double from, double to) { return std::uniform_real_distribution<double>(from, to)(random); };
  for (int round = 0; round < 400; ++round) {
    Item actor = AnActor();
    for (int i = 0; i < 3; ++i) actor.position[i] = static_cast<float>(any(-30, 30));
    actor.heading = static_cast<float>(any(-180, 180));
    int start = static_cast<int>(any(0, 200));
    for (int i = 0; i < 4; ++i) {
      if (any(0, 1) < 0.5) {
        Walk walk = Drawn(start, {});
        for (int k = 0; k < 1 + round % 4; ++k) walk.points.push_back({static_cast<float>(any(-20, 20)), 0, static_cast<float>(any(-20, 20))});
        walk.curve = static_cast<float>(any(0, 1));
        walk.pace = static_cast<float>(any(0.5, 1));
        if (any(0, 1) < 0.5) walk.gait_keys = {{static_cast<int>(any(1, 200)), Gait::Run}};
        actor.walks.push_back(walk);
      } else {
        const std::string name = "Take " + std::to_string(i + 1);
        actor.walks.push_back(Taken(name.c_str(), start, static_cast<float>(1 + static_cast<int>(any(0, 8))), {static_cast<float>(any(-9, 9)), 0, 3}));
      }
      SettleWalks(&actor.walks, MarkOf(actor), MarkHeading(actor), kFps, MeasuredGaits());
      start = WalksEnd(WalkBlocksOf(actor, kFps, MeasuredGaits())) + static_cast<int>(any(0, 90));
    }
    const Item was = actor;
    const int frame = static_cast<int>(any(0, start));
    OnPath begins;
    if (!PathBegins(actor, frame, kFps, MeasuredGaits(), nullptr, &begins)) begins.position = StandsAt(actor, frame).position;
    const float seconds = static_cast<float>(1 + round % 6);
    Record(&actor, Taken("Take 9", frame, seconds, begins.position));
    CHECK(KeepsItsFrames(actor));
    const int until = frame + static_cast<int>(seconds) * kFps;
    const Stand begun = StandsAt(actor, frame), over = StandsAt(actor, until - 1);
    CHECK(begun.walk >= 0 && actor.walks[static_cast<size_t>(begun.walk)].name == "Take 9" && begun.seconds == 0);
    CHECK(At(over.position, begins.position[0] + seconds - 1.0 / kFps, begins.position[2]));
    // A tenth of a second of a take it was put into is not kept.
    if (frame > 1) CHECK(At(StandsAt(actor, frame - 0.01).position, begins.position[0], begins.position[2], 0.11));
    for (int at = 0; at < start; at += 7) {
      if (at >= frame - 1 && at < until) continue;
      const Stand then = StandsAt(was, at), now = StandsAt(actor, at);
      const bool take = then.walk >= 0 && IsTake(was.walks[static_cast<size_t>(then.walk)]);
      const bool still = now.walk >= 0 && IsTake(actor.walks[static_cast<size_t>(now.walk)]);
      const bool begun_before = at < frame && frame - was.walks[static_cast<size_t>(then.walk < 0 ? 0 : then.walk)].start >= kFps / 10;
      if (take && (begun_before || was.walks[static_cast<size_t>(then.walk)].start >= until)) CHECK(still);
      if (take && still) CHECK(At(now.position, then.position[0], then.position[2]) && Near(std::remainder(now.heading - then.heading, 6.2831853), 0));
    }
    // Any of the takes cut at its ends.
    for (size_t i = 0; i < was.walks.size(); ++i) {
      if (!IsTake(was.walks[i])) continue;
      const WalkBlock block = WalkBlocksOf(was, kFps, MeasuredGaits())[i];
      const int first = block.start + static_cast<int>(any(0, block.frames / 2)), end = first + static_cast<int>(any(10, block.frames / 2 + 1));
      Item cut = was;
      cut.walks = TrimmedTake(was, static_cast<int>(i), first, end, kFps, MeasuredGaits());
      if (cut.walks.empty()) continue;
      CHECK(cut.walks[i].start == first);
      for (int at = first; at < start; at += 11) {
        const Stand then = StandsAt(was, at), now = StandsAt(cut, at);
        if (now.walk < 0 || !IsTake(cut.walks[static_cast<size_t>(now.walk)])) continue;
        CHECK(now.walk == then.walk && At(now.position, then.position[0], then.position[2]));
      }
    }
  }
}

void WhoCanBePlayed() {
  Item actor = AnActor();
  Shot shot;
  Item car;
  car.id = 9;
  car.kind = ItemKind::Vehicle;
  shot.items = {actor, car};
  CHECK(WhyNoPath(shot, actor, 100).empty());
  actor.dies_at = 200;
  CHECK(WhyNoPath(shot, actor, 100).empty() && WhyNoPath(shot, actor, 200).find("Jason") == 0);
  actor.dies_at = -1;
  actor.rides = 9;
  actor.rides_from = 50;
  actor.rides_until = 150;
  CHECK(WhyNoPath(shot, actor, 40).empty() && !WhyNoPath(shot, actor, 100).empty() && WhyNoPath(shot, actor, 150).empty());
  actor.rides_from = 0;
  CHECK(WhyNoPath(shot, actor, 0).empty());   // a drive is recorded from the start
}

}  // namespace

int main() {
  ItIsGoneWhereItWasPlayed();
  ADrawnWalkGivesWayInItsTime();
  AWalkThatHardlyBeganGoes();
  WhatIsNotInItsTimeStays();
  ARunRoundCorners();
  ATakeIsRecordedAnew();
  ALaterTakeStaysWhereItIs();
  PerformancesGiveWay();
  WhatWasDoneInATakeGoesWithWhatIsLeft();
  APieceInTheMiddleKeepsTheShotsAround();
  AnEndIsDragged();
  WhateverWasThere();
  WhoCanBePlayed();
  return test::Finish("record_path");
}
