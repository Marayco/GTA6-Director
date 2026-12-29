#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/gunplay.h"
#include "core/ride.h"
#include "core/shot_point.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr int kFps = 60;
constexpr float kPi = 3.14159265f;

// Of a recording: from `place`, facing `heading`, `seconds` long and `far_on` metres along x.
Walk ATake(const char* name, int start, float seconds, const WalkPoint& place, float heading = 0, float far_on = 0) {
  Walk walk;
  walk.start = start;
  walk.name = name;
  BodyKey first, last;
  first.place = last.place = place;
  first.heading = last.heading = heading;
  last.seconds = seconds;
  last.place[0] += far_on;
  walk.take = {first, last};
  return walk;
}

Item AnActor(int id, const Walk& take) {
  Item actor;
  actor.id = id;
  actor.kind = ItemKind::Actor;
  actor.marked = true;
  for (size_t i = 0; i < 3; ++i) actor.position[i] = take.take.front().place[i];
  actor.heading = take.take.front().heading * 180.0f / kPi;
  actor.walks = {take};
  return actor;
}

// The one who fires stands at the street's edge, whom it is at 20 m on along x.
Item Shooter() { return AnActor(1, ATake("Recording 1", 0, 100, {100, 5, 200})); }
Item Target() { return AnActor(2, ATake("Recording 1", 0, 100, {120, 5, 200}, 1.2f)); }

GunShot AShot(int frame, float x, float y, float z) {
  GunShot shot;
  shot.frame = frame;
  shot.target = 2;
  shot.at[0] = x;
  shot.at[1] = y;
  shot.at[2] = z;
  return shot;
}

struct Point {
  float at[3] = {};
};
float Apart(const Point& a, const float b[3]) { return std::hypot(a.at[0] - b[0], a.at[1] - b[1], a.at[2] - b[2]); }

Point ChestOf(const Item& actor, double frame) {
  const Stand stand = StandOf(actor, frame, kFps, MeasuredGaits());
  return {{stand.position[0], stand.position[1] + 1.3f, stand.position[2]}};
}

// The film's shot as the director fires it: from the hand of `by` to where it goes.
struct Fired {
  Point hand, to;
  bool known = false;
  // How far the bullet goes by a place.
  float Misses(const float place[3]) const {
    float way[3], on = 0, all = 0;
    for (int i = 0; i < 3; ++i) way[i] = to.at[i] - hand.at[i];
    for (int i = 0; i < 3; ++i) all += way[i] * way[i];
    for (int i = 0; i < 3; ++i) on += (place[i] - hand.at[i]) * way[i] / all;
    on = std::clamp(on, 0.0f, 1.0f);
    float at[3];
    for (int i = 0; i < 3; ++i) at[i] = hand.at[i] + way[i] * on;
    return std::hypot(at[0] - place[0], at[1] - place[1], at[2] - place[2]);
  }
};
Point HandOf(const Item& by, int frame, const float to[3]) {
  const Stand stand = StandOf(by, frame, kFps, MeasuredGaits());
  const float x = to[0] - stand.position[0], z = to[2] - stand.position[2], flat = std::max(0.01f, std::hypot(x, z));
  return {{stand.position[0] + x / flat * 0.45f, stand.position[1] + 1.35f, stand.position[2] + z / flat * 0.45f}};
}
Fired Fires(const Item& by, const GunShot& shot, const Item& whom, bool kills = false) {
  Fired out;
  out.to = ChestOf(whom, shot.frame);
  float went[3] = {};
  bool since = false;
  out.known = WentTo(by, shot, whom, WalkBlocksOf(whom, kFps, MeasuredGaits()), went, &since);
  if (out.known) ShotGoes(HandOf(by, shot.frame, went).at, went, since, kills, out.to.at);
  out.hand = HandOf(by, shot.frame, out.to.at);
  return out;
}
bool AtTheChest(const Fired& fired, const Item& whom, int frame) { return Apart(ChestOf(whom, frame), fired.to.at) < 0.001f; }

// A miss is one again, a head shot goes to the head and one at the shin to the shin; each a little past where it met something.
void AShotGoesWhereItWent() {
  const float places[][3] = {{140, 6, 202}, {120, 6.63f, 200.1f}, {119.9f, 5.3f, 200}, {298, 5, 206}, {119.8f, 6.3f, 200}};
  for (const auto& at : places) {
    const Fired fired = Fires(Shooter(), AShot(300, at[0], at[1], at[2]), Target());
    CHECK(fired.known);
    CHECK(fired.Misses(at) < 0.01f);
    CHECK(Apart(fired.to, at) > 0.29f && Apart(fired.to, at) < 0.55f);
  }
}

// Whom it was at was moved and turned by hand: what the shot met goes along.
void ItGoesWithWhomItWasAt() {
  Item moved = Target();
  moved.position[0] += 2;
  moved.position[2] -= 1;
  moved.heading += 90;
  // Beside them by 0.4 m the way they face and 0.2 m to its side, 1.6 m over their feet, as they were and as they are.
  const auto beside = [](float x, float z, float heading) {
    const float ahead[2] = {-std::sin(heading), -std::cos(heading)};
    return Point{{x + ahead[0] * 0.4f - ahead[1] * 0.2f, 6.6f, z + ahead[1] * 0.4f + ahead[0] * 0.2f}};
  };
  const Point was = beside(120, 200, 1.2f), is = beside(122, 199, 1.2f + kPi / 2);
  float went[3] = {};
  bool since = true;
  CHECK(WentTo(Shooter(), AShot(300, was.at[0], was.at[1], was.at[2]), moved, WalkBlocksOf(moved, kFps, MeasuredGaits()), went, &since));
  CHECK(!since);
  CHECK(Apart(is, went) < 0.01f);
  CHECK(Fires(Shooter(), AShot(300, was.at[0], was.at[1], was.at[2]), moved).Misses(is.at) < 0.01f);
}

// Walks that begin elsewhere than on the mark: it was never moved, so the shot is where it was. (By the mark alone it was 80 m off.)
void AWalkOfItsOwnPlaceMovesNothing() {
  Item later = AnActor(2, ATake("Recording 1", 0, 2, {40, 5, 170}, 0.3f));
  Walk again = ATake("Recording 1", 240, 60, {120, 5, 200}, 2.5f);
  SetApart(&again, MarkOf(later), MarkHeading(later), again.take.front().place, again.take.front().heading);
  later.walks.push_back(again);
  Item rode = AnActor(2, ATake("Recording 1", 0, 1, {40, 5, 170}, 0.3f));
  rode.rides = 9;
  rode.rides_from = 60;
  rode.rides_until = 240;
  rode.walks.push_back(ATake("Recording 1", 240, 60, {120, 5, 200}, 2.5f));
  const float head[3] = {120, 6.63f, 200.1f}, wall[3] = {190, 9, 207};
  for (const Item& whom : {later, rode}) {
    for (const auto& at : {head, wall}) {
      float went[3] = {};
      bool since = true;
      CHECK(WentTo(Shooter(), AShot(300, at[0], at[1], at[2]), whom, WalkBlocksOf(whom, kFps, MeasuredGaits()), went, &since));
      CHECK(Apart({{at[0], at[1], at[2]}}, went) < 0.01f);
    }
  }
}

// One shot dead lies where their take left them, and is shot at there: 0.3 m over the ground.
void TheDeadAreShotWhereTheyLie() {
  Item dead = AnActor(2, ATake("Recording 1", 0, 4, {119, 5, 200}, 1.2f, 1));
  dead.dies_at = 240;
  for (const int frame : {240, 300}) {
    const float at[3] = {119.6f, 5.3f, 200.7f};
    const Fired fired = Fires(Shooter(), AShot(frame, at[0], at[1], at[2]), dead);
    CHECK(fired.known && fired.Misses(at) < 0.01f);
  }
}

void WithoutAPlaceItGoesToTheChest() {
  CHECK(!Fires(Shooter(), AShot(300, 0, 0, 0), Target()).known);
  // On a seat, and in walks nobody recorded.
  Item seated = Target();
  seated.rides = 9;
  seated.rides_from = 200;
  CHECK(!Fires(Shooter(), AShot(300, 120, 6.6f, 200), seated).known);
  CHECK(Fires(Shooter(), AShot(100, 120, 6.6f, 200), seated).known);
  Item drawn = Target();
  drawn.walks.front().take.clear();
  drawn.walks.front().points = {{130, 5, 200}};
  CHECK(!Fires(Shooter(), AShot(300, 120, 6.6f, 200), drawn).known);
  Item later = Target();
  later.walks.front().start = 400;
  CHECK(!Fires(Shooter(), AShot(300, 120, 6.6f, 200), later).known);
  // What the line met at the weapon, or behind who fires.
  CHECK(AtTheChest(Fires(Shooter(), AShot(300, 100.5f, 6.3f, 200), Target()), Target(), 300));
  CHECK(AtTheChest(Fires(Shooter(), AShot(300, 97, 6.3f, 200.2f), Target()), Target(), 300));
}

// The shot that kills meets them: on the leg it was at, and at the chest when the line of the aim went by them.
void TheOneThatKillsMeetsThem() {
  const float shin[3] = {119.9f, 5.5f, 200.1f}, by_them[3] = {122, 6.35f, 200.47f};
  CHECK(Fires(Shooter(), AShot(300, shin[0], shin[1], shin[2]), Target(), true).Misses(shin) < 0.01f);
  CHECK(AtTheChest(Fires(Shooter(), AShot(300, by_them[0], by_them[1], by_them[2]), Target(), true), Target(), 300));
  CHECK(Fires(Shooter(), AShot(300, by_them[0], by_them[1], by_them[2]), Target()).Misses(by_them) < 0.01f);
}

// A window before them lets the bullet through: it goes on to the body behind it, and only then a little past that.
void ItGoesOnThroughAWindow() {
  const float window[3] = {116.5f, 6.32f, 200.05f};
  for (const bool kills : {false, true}) {
    const Fired fired = Fires(Shooter(), AShot(300, window[0], window[1], window[2]), Target(), kills);
    CHECK(fired.Misses(window) < 0.01f);
    CHECK(fired.to.at[0] > 120.2f && fired.to.at[0] < 120.4f);
  }
  const float post[3] = {116.5f, 6.32f, 200.5f};   // before the wall beside them it ends
  CHECK(Fires(Shooter(), AShot(300, post[0], post[1], post[2]), Target()).to.at[0] < 116.9f);
}

// Where the line of the game's camera, 1.8 m behind who fires and 0.6 m to the side of the hand, met something `far_on` metres along
// the street. It passes 32 m on `beside` metres beside the middle of who stands there.
Point MetByTheCamera(float far_on, float beside) {
  const float from[3] = {98.2f, 6.6f, 200.6f}, to[3] = {132, 6.3f, 200 + beside};
  const float part = (100 + far_on - from[0]) / (to[0] - from[0]);
  Point out;
  for (int i = 0; i < 3; ++i) out.at[i] = from[i] + (to[i] - from[i]) * part;
  return out;
}

// The aim was on them through a leaf or a pane 11 m off, 21 m before them. The hand's line through that place goes a metre by them:
// they are shot at the chest. What went by them on the camera's line too is a miss again.
void WhatOnlyTheCameraLookedThroughLeadsNoShotAside() {
  const Item whom = AnActor(2, ATake("Recording 1", 0, 100, {132, 5, 200}, 1.2f));
  const auto fires = [&](const Point& met) { return Fires(Shooter(), AShot(300, met.at[0], met.at[1], met.at[2]), whom); };
  for (const float beside : {-0.2f, 0.0f, 0.2f}) {
    CHECK(AtTheChest(fires(MetByTheCamera(11, beside)), whom, 300));
    CHECK(AtTheChest(fires(MetByTheCamera(16, beside)), whom, 300));
    // On them it stays where it was.
    const Point on = MetByTheCamera(31.8f, beside);
    CHECK(fires(on).Misses(on.at) < 0.01f);
  }
  // By them at 11 m, and into the wall behind them.
  for (const Point& met : {MetByTheCamera(11, -1.2f), MetByTheCamera(45, 0.8f), MetByTheCamera(45, -0.8f), MetByTheCamera(60, 0.9f)}) {
    CHECK(fires(met).Misses(met.at) < 0.01f);
    CHECK(fires(met).Misses(ChestOf(whom, 300).at) > 0.3f);
  }
  // The ground just before them.
  const float ground[3] = {129.5f, 5.0f, 200.4f};
  CHECK(Fires(Shooter(), AShot(300, ground[0], ground[1], ground[2]), whom).Misses(ground) < 0.01f);
}

// A take recorded while the film played: the film had them moved already, and the shot is where they stood then.
void AShotOfATakeIsWhereTheFilmHadThem() {
  Item moved = Target();
  moved.position[2] += 2;
  Item by = Shooter();
  by.walks.push_back(ATake("Take 2", 6000, 10, {100, 5, 200}));
  const float head[3] = {120, 6.6f, 202.1f};
  CHECK(Fires(by, AShot(6100, head[0], head[1], head[2]), moved).Misses(head) < 0.01f);
  // Before that take, and in a seat before their first walk, it is one of the recording's own.
  by.walks.erase(by.walks.begin());
  by.walks.front().name = "Recording 1";
  const float then[3] = {120, 6.6f, 200.1f}, now[3] = {120, 6.6f, 202.1f};
  CHECK(Fires(by, AShot(300, then[0], then[1], then[2]), moved).Misses(now) < 0.01f);
}

// They were moved by hand after that take, 2 m across its line: what met them does so again. What went by them into a wall far
// behind goes by them, and into the ground beside one who was dead it goes there.
void WhoWasMovedAfterTheTakeIsShotAtTheChest() {
  Item by = AnActor(1, ATake("Take 2", 0, 100, {100, 5, 200}));
  Item whom = Target();
  const float head[3] = {120, 6.6f, 200.1f}, wall[3] = {140, 6, 202}, near_by[3] = {120.3f, 6.2f, 200.5f}, ground[3] = {120, 5.1f, 201};
  CHECK(Fires(by, AShot(300, head[0], head[1], head[2]), whom).Misses(head) < 0.01f);
  CHECK(Fires(by, AShot(300, near_by[0], near_by[1], near_by[2]), whom).Misses(near_by) < 0.01f);
  CHECK(Fires(by, AShot(300, wall[0], wall[1], wall[2]), whom).Misses(wall) < 0.01f);
  whom.dies_at = 200;
  CHECK(Fires(by, AShot(300, ground[0], ground[1], ground[2]), whom).Misses(ground) < 0.01f);
  whom.dies_at = -1;
  for (const float across : {-2.5f, -1.0f, 2.0f}) {
    Item moved = whom;
    moved.position[0] += 1;
    moved.position[2] += across;
    CHECK(AtTheChest(Fires(by, AShot(300, head[0], head[1], head[2]), moved), moved, 300));
  }
}

// Who got a take of their own after the shots were recorded was never shot at as they are now.
void WhoWasRecordedAnewIsShotAtTheChest() {
  const auto known = [](const char* by, const char* whom) {
    return Fires(AnActor(1, ATake(by, 0, 100, {100, 5, 200})), AShot(300, 140, 6, 202), AnActor(2, ATake(whom, 0, 100, {120, 5, 200}))).known;
  };
  CHECK(known("Recording 1", "Recording 1"));
  CHECK(known("Take 1", "Recording 1"));
  CHECK(known("Take 10", "Take 9"));
  CHECK(known("Recording 2", "Recording 1"));
  CHECK(!known("Recording 1", "Take 1"));
  CHECK(!known("Recording 1", "Recording 2"));
  CHECK(!known("Take 9", "Take 10"));
}

// Moved in time they are elsewhere at that frame: at the chest as they are, not at the empty street.
void WhoIsNotThereAnyMoreIsShotAtTheChest() {
  Item runs = AnActor(2, ATake("Recording 1", 0, 100, {120, 5, 200}, 0));
  runs.walks.front().take.back().place = {120, 5, 700};   // 5 m a second across the line of fire
  const float head[3] = {120, 6.6f, 205};
  CHECK(Fires(Shooter(), AShot(60, head[0], head[1], head[2]), runs).Misses(head) < 0.01f);
  runs.walks.front().start = 60;
  CHECK(AtTheChest(Fires(Shooter(), AShot(180, 120, 6.6f, 215), runs), runs, 180));
}

}  // namespace

int main() {
  AShotGoesWhereItWent();
  ItGoesWithWhomItWasAt();
  AWalkOfItsOwnPlaceMovesNothing();
  TheDeadAreShotWhereTheyLie();
  WithoutAPlaceItGoesToTheChest();
  TheOneThatKillsMeetsThem();
  ItGoesOnThroughAWindow();
  WhatOnlyTheCameraLookedThroughLeadsNoShotAside();
  AShotOfATakeIsWhereTheFilmHadThem();
  WhoWasMovedAfterTheTakeIsShotAtTheChest();
  WhoWasRecordedAnewIsShotAtTheChest();
  WhoIsNotThereAnyMoreIsShotAtTheChest();
  return test::Finish("shot_point_tests");
}
