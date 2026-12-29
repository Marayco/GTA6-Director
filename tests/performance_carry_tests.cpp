// Performances that carry an actor over the ground (core/performance_ways.h, core/performance_carry.h): the film's time says
// where the body is at every frame, through a clip, round after round of one that loops, over a slope, and after it.
//
// The limits: 1 mm and a hundredth of a degree between where one clip ends and what comes after it begins, and none of it
// depends on which frames were seen before or how long they took.

#include "core/performance_carry.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/act_clips.h"
#include "core/camera_rig.h"
#include "core/drive_plan.h"
#include "core/ride.h"
#include "core/timeline_snap.h"
#include "core/trim.h"
#include "core/way_ground.h"

using namespace gta6d;

namespace {

constexpr float kMostMetres = 0.001f;
constexpr float kMostRadians = 0.0002f;
constexpr float kPi = 3.14159265f;
constexpr int kFps = 30;

struct Body {
  float place[3] = {};
  float heading = 0;
};

bool Same(const Body& a, const Body& b, float metres = kMostMetres, float radians = kMostRadians) {
  return std::fabs(a.place[0] - b.place[0]) <= metres && std::fabs(a.place[1] - b.place[1]) <= metres &&
         std::fabs(a.place[2] - b.place[2]) <= metres && std::fabs(std::remainder(a.heading - b.heading, 2 * kPi)) <= radians;
}

PerformanceWay StormsOff() {
  PerformanceWay way;
  CHECK(ParseWay("250:0,40,-300;600:-300,900,-1200;1000:-900,2600,-1468", &way));
  return way;
}
// One made for a chair: it begins 0.9 m from the place it is told at, and turned.
PerformanceWay OutOfAChair() {
  PerformanceWay way;
  CHECK(ParseWay("0:300,-850,400;500:200,-300,900;1000:-100,1200,1800", &way));
  return way;
}

GamePerformance Going(const PerformanceWay& way, bool loops = false) {
  GamePerformance one;
  one.path = "Performances/Gestures/Storm off/Storm off";
  one.seconds = 4;
  one.loops = loops;
  one.way = way;
  return one;
}
GamePerformance Storming(bool loops = false) { return Going(StormsOff(), loops); }

Clip ClipOf(const GamePerformance& one, int start, int length) {
  Clip clip;
  clip.label = one.path;
  clip.start = start;
  clip.length = length;
  return clip;
}

Item ActorAt(float x, float y, float z, float degrees) {
  Item item;
  item.id = 3;
  item.kind = ItemKind::Actor;
  item.marked = true;
  item.faced = true;
  item.position[0] = x;
  item.position[1] = y;
  item.position[2] = z;
  item.heading = degrees;
  return item;
}

Item CarAt(int id, float x, float y, float z, float degrees) {
  Item item = ActorAt(x, y, z, degrees);
  item.id = id;
  item.kind = ItemKind::Vehicle;
  item.kit = "Vehicles/Cars/banshee/Banshee";
  return item;
}

Walk WalkTo(int start, std::vector<WalkPoint> points) {
  Walk walk;
  walk.start = start;
  walk.points = std::move(points);
  return walk;
}

Walk TakeFrom(int start, const WalkPoint& first, const WalkPoint& last) {
  Walk walk;
  walk.start = start;
  for (int i = 0; i <= 30; ++i) {
    BodyKey key;
    key.seconds = static_cast<float>(i) / 10.0f;
    for (size_t k = 0; k < 3; ++k) key.place[k] = first[k] + (last[k] - first[k]) * static_cast<float>(i) / 30.0f;
    walk.take.push_back(key);
  }
  return walk;
}

struct Film {
  Shot shot;
  PerformanceFor of;
  GroundAfter ground;

  const Item& actor() const {
    return *std::find_if(shot.items.begin(), shot.items.end(), [](const Item& item) { return item.kind == ItemKind::Actor; });
  }
  Item& actor() { return const_cast<Item&>(static_cast<const Film*>(this)->actor()); }
  ActorPlan Plan() const {
    return PlanActor(shot.items, actor(), RideRestart(shot, actor(), nullptr), kFps, MeasuredGaits(), of, ground);
  }
  std::shared_ptr<const ActorPlan> Shared() const { return std::make_shared<const ActorPlan>(Plan()); }
  // Where the film has the body at `frame`. The director tells the game a round of the clip from its own start, and the game
  // has the body where the clip has it at its moment: that has to be the same place.
  Body At(double frame) const { return At(Plan(), frame); }
  Body At(const ActorPlan& plan, double frame) const {
    const Stand stand = BodyAt(actor(), plan, frame, kFps, MeasuredGaits());
    Body body;
    for (size_t i = 0; i < 3; ++i) body.place[i] = stand.position[i];
    body.heading = stand.heading;
    if (const Carried* carry = CarriedAt(plan, frame)) {
      const double into =
          PerformanceInto(actor().clips[static_cast<size_t>(carry->clip)], frame, kFps, carry->one->seconds, carry->loops);
      const int round = carry->loops ? static_cast<int>(std::floor(into)) : 0;
      Body told;
      StartOfRound(*carry, round, told.place, &told.heading);
      CarryBy(SpotAt(carry->one->way, into - round), told.place, &told.heading);
      if (ground) told.place[1] = body.place[1];
      CHECK(Same(body, told, 0.002f, 0.001f));
    }
    return body;
  }
};

Film FilmOf(const Item& actor, const GamePerformance& one, std::vector<Item> others = {}) {
  Film film;
  film.shot.length = 900;
  film.shot.items = std::move(others);
  film.shot.items.push_back(actor);
  const auto kept = std::make_shared<const GamePerformance>(one);
  film.of = [kept](const Item&, const Clip& clip) { return clip.label == kept->path ? kept.get() : nullptr; };
  return film;
}

// From one quarter of a frame to the next the body is moved no further than this.
void NoStep(const Film& film, double from, double until, float metres, float radians) {
  const ActorPlan plan = film.Plan();
  Body before = film.At(plan, from);
  for (double frame = from; frame < until; frame += 0.25) {
    const Body now = film.At(plan, frame);
    CHECK(Same(now, before, metres, radians));
    before = now;
  }
}

void TestSpots() {
  const PerformanceWay way = StormsOff();
  CHECK(way.size() == 4 && way.front().phase == 0 && way.back().phase == 1);
  CHECK(SpotAt(way, 0).along == 0 && SpotAt(PerformanceWay{}, 0.7).along == 0);
  CHECK(std::fabs(SpotAt(way, 0.125).along - 0.02f) < 1e-5f);
  CHECK(std::fabs(SpotAt(way, 0.8).across + 0.6f) < 1e-5f);
  CHECK(std::fabs(SpotAt(way, 7).along - 2.6f) < 1e-5f);
  CHECK(FormatWay(way) == "250:0,40,-300;600:-300,900,-1200;1000:-900,2600,-1468");
  PerformanceWay none;
  for (const char* bad : {"", "250", "250:1,2", "250:1,2,3,", "250:1,2,3,4,5", "600:0,1,2;250:0,1,2", "1200:0,1,2", "250:0,1,2;x"}) {
    CHECK(!ParseWay(bad, &none));
    CHECK(none.empty());
  }
  // There and back, in either order.
  const WaySpot spot = SpotAt(way, 0.7);
  for (const WaySpot& round : {Then(spot, Back(spot)), Then(Back(spot), spot)}) {
    CHECK(std::fabs(round.across) < 1e-5f && std::fabs(round.along) < 1e-5f && std::fabs(round.turned) < 1e-5f);
  }
  // Three rounds are the way three times over, each from where the last one ended.
  WaySpot thrice;
  for (int i = 0; i < 3; ++i) thrice = Then(thrice, SpotAt(way, 1));
  CHECK(std::fabs(GoneBy(way, 3.0).across - thrice.across) < 1e-4f && std::fabs(GoneBy(way, 3.0).turned - thrice.turned) < 1e-4f);
  CHECK(std::fabs(GoneBy(way, 1.0).along - 2.6f) < 1e-5f);
}

// One that begins beside the place it is told at: written with its start, and round after round without a step.
void TestAWayWithAStart() {
  const PerformanceWay way = OutOfAChair();
  CHECK(way.size() == 3 && way.front().phase == 0);
  CHECK(std::fabs(SpotAt(way, 0).across - 0.3f) < 1e-6f && std::fabs(SpotAt(way, 0).along + 0.85f) < 1e-6f);
  CHECK(FormatWay(way) == "0:300,-850,400;500:200,-300,900;1000:-100,1200,1800");
  for (int round = 1; round < 5; ++round) {
    const WaySpot ends = GoneBy(way, round - 1e-7), begins = GoneBy(way, round + 1e-7);
    CHECK(std::fabs(ends.across - begins.across) < 1e-3f && std::fabs(ends.along - begins.along) < 1e-3f);
    CHECK(std::fabs(ends.turned - begins.turned) < 1e-3f);
  }
}

void TestThinned() {
  PerformanceWay way;
  for (int i = 0; i <= 32; ++i) {
    WaySpot spot;
    spot.phase = static_cast<float>(i) / 32;
    spot.along = 1.2f * std::sin(spot.phase * kPi / 2);
    spot.turned = 0.5f * spot.phase;
    way.push_back(spot);
  }
  const PerformanceWay thin = ThinnedWay(way, 0.01f, 0.01f);
  CHECK(thin.size() > 3 && thin.size() < 14);
  for (const WaySpot& spot : way) {
    CHECK(std::fabs(SpotAt(thin, spot.phase).along - spot.along) <= 0.0101f);
    CHECK(std::fabs(SpotAt(thin, spot.phase).turned - spot.turned) <= 0.0101f);
  }
  for (WaySpot& spot : way) spot.along *= 0.005f, spot.turned = 0;
  CHECK(ThinnedWay(way, 0.01f, 0.01f).empty());
}

// A clip out of the story goes up a stage's steps: the way knows how far its floor is up by then, and the other ways read as before.
void TestTheFloorOfAClip() {
  PerformanceWay way;
  CHECK(ParseWay("250:0,1000,0;500:0,2000,0,1200;1000:0,3000,0,1180", &way));
  CHECK(way.size() == 4 && way[1].up == 0 && std::fabs(way[2].up - 1.2f) < 1e-6f);
  CHECK(std::fabs(SpotAt(way, 0.375).up - 0.6f) < 1e-5f && std::fabs(SpotAt(way, 1).up - 1.18f) < 1e-5f);
  CHECK(FormatWay(way) == "250:0,1000,0;500:0,2000,0,1200;1000:0,3000,0,1180");
  CHECK(std::fabs(Then(SpotAt(way, 0.5), Back(SpotAt(way, 0.5))).up) < 1e-6f);
  // A floor alone keeps a spot.
  CHECK(ThinnedWay(way, 0.01f, 0.01f).size() == 4);
  CHECK(!ParseWay("250:0,1000,0,", &way) && !ParseWay("250:0,1000,0,5,6", &way) && !ParseWay("250:0,1000", &way));
}

// Ahead is the way a walk goes: the heading of the film's walks, not a sense of its own.
void TestAheadIsAhead() {
  const GaitTable gaits = MeasuredGaits();
  for (const WalkPoint& to : {WalkPoint{0, 0, -4}, WalkPoint{-4, 0, 0}, WalkPoint{3, 0, 2}, WalkPoint{-1, 0, 5}}) {
    Walk walk;
    walk.start = 0;
    walk.points = {to};
    const Stand end = StandAt({walk}, WalkPoint{}, 0, 100000, 30, gaits);
    float place[3] = {}, heading = end.heading;
    WaySpot ahead;
    ahead.along = std::hypot(to[0], to[2]);
    CarryBy(ahead, place, &heading);
    CHECK(std::fabs(place[0] - to[0]) < 1e-3f && std::fabs(place[2] - to[2]) < 1e-3f);
  }
  // And to the right of someone who looks along -z is +x.
  float place[3] = {}, heading = 0;
  WaySpot right;
  right.across = 1;
  CarryBy(right, place, &heading);
  CHECK(std::fabs(place[0] - 1) < 1e-6f && std::fabs(place[2]) < 1e-6f);
}

void TestStaysWhereItWent() {
  const GamePerformance storm = Storming();
  Film film = FilmOf(ActorAt(-1640, 4.1f, 2224, 130), storm);
  film.actor().clips = {ClipOf(storm, 30, 120), ClipOf(storm, 200, 120)};
  const Body mark = film.At(0);
  CHECK(Same(film.At(30), mark));
  // Where the clip has it at its end is where the actor stands, and where the next clip begins.
  CHECK(Same(film.At(149.9999), film.At(150)));
  CHECK(Same(film.At(150), film.At(199)));
  CHECK(Same(film.At(199), film.At(200)));
  CHECK(Same(film.At(319.9999), film.At(500)));
  Body once = mark;
  CarryBy(SpotAt(storm.way, 1), once.place, &once.heading);
  CHECK(Same(film.At(170), once));
  CarryBy(SpotAt(storm.way, 1), once.place, &once.heading);
  CHECK(Same(film.At(400), once, 0.002f));
  // Over the upper body alone it carries nobody.
  film.actor().clips[0].upper_body = true;
  CHECK(Same(film.At(170), mark));
  // Cut short, it leaves the actor where it was cut.
  film.actor().clips = {ClipOf(storm, 30, 60)};
  Body half = mark;
  CarryBy(SpotAt(storm.way, 0.5), half.place, &half.heading);
  CHECK(Same(film.At(300), half));
}

void TestBeginsWhereItStands() {
  for (const GamePerformance& one : {Storming(), Going(OutOfAChair())}) {
    Film film = FilmOf(ActorAt(10, 1, -20, -75), one);
    // From its middle on (its start trimmed), and backwards: at the clip's first frame the body is on its mark all the same.
    for (const bool reverse : {false, true}) {
      for (const int in : {0, 90}) {
        film.actor().clips = {ClipOf(one, 40, 50)};
        film.actor().clips[0].in = in;
        film.actor().clips[0].reverse = reverse;
        CHECK(Same(film.At(40), film.At(0)));
        CHECK(Same(film.At(89.9999), film.At(90)));
      }
      CHECK(!Same(film.At(89), film.At(0), 0.3f));
    }
  }
}

void TestRoundAfterRound() {
  for (const GamePerformance& one : {Storming(true), Going(OutOfAChair(), true)}) {
    Film film = FilmOf(ActorAt(0, 0, 0, 20), one);
    film.actor().clips = {ClipOf(one, 10, 420)};   // three rounds and a half
    NoStep(film, 0, 440, 0.012f, 0.012f);
    Body gone;
    gone.heading = 20 * kPi / 180;
    CarryBy(Then(Back(SpotAt(one.way, 0)), GoneBy(one.way, 3.5)), gone.place, &gone.heading);
    CHECK(Same(film.At(600), gone, 0.002f));
  }
}

void TestWalksOnFromThere() {
  const GamePerformance storm = Storming();
  Film film = FilmOf(ActorAt(0, 0, 0, 0), storm);
  film.actor().clips = {ClipOf(storm, 0, 120)};
  film.actor().walks = {WalkTo(150, {WalkPoint{6, 0, 6}})};
  CHECK(Same(film.At(149.9999), film.At(130)));
  const Body there = film.At(5000);
  CHECK(std::fabs(there.place[0] - 6) < 1e-3f && std::fabs(there.place[2] - 6) < 1e-3f);
  // A walk that begins in the clip takes the legs from there.
  film.actor().walks[0].start = 60;
  Body half;
  CarryBy(SpotAt(storm.way, 0.5), half.place, &half.heading);
  CHECK(Same(film.At(60), half, kMostMetres, 0.01f));
  CHECK(Same(film.At(59.9999), half));
  // A clip that begins on a walk carries the body from the walk's end on only.
  film.actor().walks = {WalkTo(0, {WalkPoint{0, 0, -2}})};
  const Stand end = StandAt(film.actor().walks, WalkPoint{}, 0, 5000, kFps, MeasuredGaits());
  const std::vector<WalkBlock> blocks = WalkBlocksOf(film.actor(), kFps, MeasuredGaits());
  CHECK(blocks[0].frames > 10 && blocks[0].frames < 100);
  const Body stops = film.At(blocks[0].frames);
  CHECK(std::fabs(stops.place[2] - end.position[2]) < kMostMetres && std::fabs(stops.place[0] - end.position[0]) < kMostMetres);
  CHECK(Same(film.At(119.9999), film.At(120)));
  CHECK(!Same(film.At(120), stops, 0.2f));
}

// A walk in the middle of a long clip: the clip has the body on either side of it, and goes on from the walk's end.
void TestEveryStretchOfAClip() {
  const GamePerformance storm = Storming(true);
  Film film = FilmOf(ActorAt(0, 0, 0, 0), storm);
  film.actor().clips = {ClipOf(storm, 0, 600)};
  film.actor().walks = {WalkTo(120, {WalkPoint{0, 0, 3}})};
  const ActorPlan plan = film.Plan();
  CHECK(plan.carries.size() == 2);
  if (plan.carries.size() != 2) return;
  const std::vector<WalkBlock> blocks = WalkBlocksOf(film.actor(), kFps, MeasuredGaits(), &plan.restart);
  CHECK(blocks.size() == 1 && blocks[0].start == 120);
  const double over = blocks[0].start + blocks[0].frames;
  CHECK(plan.carries[0].from == 0 && plan.carries[0].until == 120 && plan.carries[1].from == over && plan.carries[1].until == 600);
  Body once;
  CarryBy(SpotAt(storm.way, 1), once.place, &once.heading);
  CHECK(Same(film.At(119.9999), once) && Same(film.At(120), once, kMostMetres, 0.01f));
  const Body arrives = film.At(over);
  CHECK(std::fabs(arrives.place[0]) < kMostMetres && std::fabs(arrives.place[2] - 3) < kMostMetres);
  CHECK(Same(film.At(over - 0.0001), arrives, 0.002f, 0.01f));
  CHECK(!Same(film.At(over + 60), arrives, 0.2f));   // not left standing for the rest of the clip
  CHECK(Same(film.At(599.9999), film.At(600)));
  NoStep(film, over, 600, 0.012f, 0.012f);
}

// A recording after a performance is played from where the performance left its actor, moved and turned as one piece.
void TestATakeAfterAClip() {
  const GamePerformance storm = Storming();
  Film film = FilmOf(ActorAt(4, 0, 4, 0), storm);
  film.actor().clips = {ClipOf(storm, 0, 120)};
  film.actor().walks = {TakeFrom(150, WalkPoint{4, 0, 4}, WalkPoint{4, 0, 1})};
  const Body left = film.At(140);
  CHECK(Same(film.At(149.9999), left) && Same(film.At(150), left, 0.002f, 0.002f));
  const Body ends = film.At(400);
  CHECK(std::fabs(std::hypot(ends.place[0] - left.place[0], ends.place[2] - left.place[2]) - 3.0f) < 0.01f);
}

// A clip that runs into a ride or an aim gives the body up there; a ride in a vehicle that is no more is none.
void TestWhatElseHasThem() {
  const GamePerformance storm = Storming();
  Item actor = ActorAt(0, 0, 0, 0);
  actor.clips = {ClipOf(storm, 30, 120)};
  actor.rides = 9;
  actor.rides_from = 90;
  actor.rides_until = 200;
  Film film = FilmOf(actor, storm, {CarAt(9, 12, 0, 0, 0)});
  ActorPlan plan = film.Plan();
  CHECK(plan.carries.size() == 1 && plan.carries[0].until == 90);
  const WalkRestart rides = RideRestart(film.shot, film.actor(), nullptr);
  CHECK(rides.frame == 200 && rides.placed);
  const Body out = film.At(250);
  for (size_t i = 0; i < 3; ++i) CHECK(std::fabs(out.place[i] - rides.place[i]) < kMostMetres);
  // The car is taken out of the film: the whole clip again.
  film.shot.items.erase(film.shot.items.begin());
  plan = film.Plan();
  CHECK(plan.carries.size() == 1 && plan.carries[0].until == 150);
  // An aim under it is not played (KeepGuns): the clip has the body all through.
  film.actor().rides = 0;
  film.actor().rides_from = 0;
  film.actor().rides_until = -1;
  GunAim aim;
  aim.from = 60;
  aim.until = 90;
  film.actor().gun.aims = {aim};
  plan = film.Plan();
  CHECK(plan.carries.size() == 1 && plan.carries[0].from == 30 && plan.carries[0].until == 150);
  // An act for two on another's row has them meanwhile: they stand where they were until it is over.
  Item leads = ActorAt(2, 0, 0, 0);
  leads.id = 4;
  Clip act;
  act.label = ActClipLabel("attack", 3);
  act.start = 60;
  act.length = 30;
  leads.clips = {act};
  film.shot.items.push_back(leads);
  plan = film.Plan();
  CHECK(plan.carries.size() == 2 && plan.carries[0].until == 60 && plan.carries[1].from == 90 && plan.carries[1].until == 150);
  CHECK(Same(film.At(59.9999), film.At(75)) && Same(film.At(75), film.At(90)));
  film.shot.items.pop_back();
  // Perched on a vehicle, it is the vehicle that has them.
  film.actor().gun.aims.clear();
  film.actor().perch = 9;
  film.shot.items.push_back(CarAt(9, 0, 0, 0, 0));
  CHECK(film.Plan().carries.empty());
}

void TestDiesInAClip() {
  const GamePerformance storm = Storming();
  Film film = FilmOf(ActorAt(0, 0, 0, 0), storm);
  film.actor().clips = {ClipOf(storm, 30, 120)};
  film.actor().dies_at = 90;
  const ActorPlan plan = film.Plan();
  CHECK(plan.carries.size() == 1 && plan.carries[0].until == 90);
  Body half;
  CarryBy(SpotAt(storm.way, 0.5), half.place, &half.heading);
  CHECK(Same(film.At(90), half) && Same(film.At(800), half));
}

// Walks drawn one after the other stay so when the first gets longer because a performance took its actor further off.
void TestWalksDoNotOverlap() {
  const GamePerformance storm = Storming();
  Film film = FilmOf(ActorAt(0, 0, 0, 0), storm);
  film.actor().walks = {WalkTo(130, {WalkPoint{0, 0, 1}}), WalkTo(170, {WalkPoint{0, 0, 3}})};
  film.actor().clips = {ClipOf(storm, 0, 120)};
  const ActorPlan plan = film.Plan();
  const std::vector<WalkBlock> blocks = WalkBlocksOf(film.actor(), kFps, MeasuredGaits(), &plan.restart);
  CHECK(blocks.size() == 2 && blocks[0].start == 130 && blocks[1].start >= blocks[0].start + blocks[0].frames);
  NoStep(film, 121, 500, 0.05f, 1.6f);
  const Body there = film.At(900);
  CHECK(std::fabs(there.place[0]) < 1e-3f && std::fabs(there.place[2] - 3) < 1e-3f);
}

// The same at every frame however it is come to: in order, backwards, or in jumps as long as a hitch of two seconds.
void TestTheSameHoweverItIsPlayed() {
  const GamePerformance storm = Storming(true);
  Film film = FilmOf(ActorAt(3, 1, 3, 40), storm);
  film.actor().clips = {ClipOf(storm, 20, 300), ClipOf(storm, 420, 200)};
  film.actor().walks = {WalkTo(180, {WalkPoint{5, 1, 0}}), WalkTo(330, {WalkPoint{0, 1, 0}})};
  std::vector<Body> steady;
  for (int frame = 0; frame < 700; ++frame) steady.push_back(film.At(frame));
  for (int frame = 699; frame >= 0; --frame) CHECK(Same(film.At(frame), steady[static_cast<size_t>(frame)], 0, 0));
  const int hitches[] = {1, 2, 3, 15, 1, 60, 4, 7, 1, 1, 30};
  for (int frame = 0, i = 0; frame < 700; frame += hitches[i++ % 11]) {
    CHECK(Same(film.At(frame), steady[static_cast<size_t>(frame)], 0, 0));
  }
}

void CheckCut(const Film& film, int first, int last) {
  Film cut = film;
  CHECK(TrimShot(&cut.shot, first, last, kFps, MeasuredGaits(), [&](const Item&) { return film.Shared(); }));
  for (int frame = first; frame <= last; frame += 7) CHECK(Same(cut.At(frame - first), film.At(frame), 0.01f, 0.004f));
}

// A film cut round a moment in the middle of a clip: the actor is where they were.
void TestTrimmed() {
  const GamePerformance storm = Storming();
  Film film = FilmOf(ActorAt(5, 2, 7, 60), storm);
  film.actor().clips = {ClipOf(storm, 30, 120), ClipOf(storm, 200, 120)};
  film.actor().walks = {WalkTo(360, {WalkPoint{9, 2, 9}})};
  for (const int first : {90, 170, 250, 340}) CheckCut(film, first, 599);
  // Backwards, cut at its end and at its start: the same moments of it.
  film.actor().clips[0].reverse = true;
  CheckCut(film, 0, 100);
  CheckCut(film, 60, 599);
  CheckCut(film, 60, 100);
  // After a ride: where they got out, not the mark they had before it.
  Item rider = ActorAt(0, 0, 0, 0);
  rider.rides = 9;
  rider.rides_from = 40;
  rider.rides_until = 100;
  rider.clips = {ClipOf(storm, 200, 120)};
  film = FilmOf(rider, storm, {CarAt(9, 12, 0, 0, 30)});
  CheckCut(film, 150, 599);
  CheckCut(film, 260, 599);
}

// --- the ground under a way ---

Carried CarryOver(const GamePerformance* one, const WalkPoint& place, double into, double until) {
  Carried carry;
  carry.one = one;
  carry.loops = one->loops;
  carry.from = 0;
  carry.until = 120;
  carry.into = into;
  carry.into_until = until;
  carry.place = place;
  return carry;
}

struct Terrain {
  std::function<float(float x, float z)> height;
  int casts = 0;
  // What one stands on near a place: half a metre up or down from it.
  std::function<bool(const float place[3], float* height)> Look() {
    return [this](const float place[3], float* found) {
      ++casts;
      const float there = height(place[0], place[2]);
      if (std::fabs(there - place[1]) > 0.5f) return false;
      *found = there;
      return true;
    };
  }
};

void ReadAll(WayGrounds* grounds, Terrain* terrain) {
  for (int i = 0; i < 400; ++i) grounds->Read(24, terrain->Look());
}

void TestOverASlope() {
  const GamePerformance storm = Storming(true);
  // One in five, and a kerb of 14 cm across the way.
  Terrain terrain;
  terrain.height = [](float x, float z) { return 0.2f * z + (x < -0.5f ? 0.14f : 0.0f); };
  for (const bool backwards : {false, true}) {
    WayGrounds grounds;
    const Carried carry = CarryOver(&storm, WalkPoint{0, 0, 0}, backwards ? 2.0 : 0.0, backwards ? 0.0 : 2.0);
    float height = 0;
    CHECK(!grounds.At(carry, carry.into, &height));   // not known before it was looked for
    CHECK(!grounds.At(carry, carry.into_until, &height));
    const uint64_t before = grounds.serial();
    ReadAll(&grounds, &terrain);
    CHECK(grounds.serial() != before);
    const uint64_t known = grounds.serial();
    int over = 0;
    for (int i = 0; i <= 240; ++i) {
      const double into = carry.into + (carry.into_until - carry.into) * i / 240.0;
      CHECK(grounds.At(carry, into, &height));
      float place[3] = {}, heading = 0;
      CarryBy(GoneSince(carry, into), place, &heading);
      over += std::fabs(height - terrain.height(place[0], place[2])) > 0.03f ? 1 : 0;   // but for the 10 cm the kerb lies in
    }
    CHECK(over <= 12);
    // All of it known: nothing more to look for, and the number stays, so that no plan is made again.
    terrain.casts = 0;
    ReadAll(&grounds, &terrain);
    CHECK(terrain.casts == 0 && grounds.serial() == known);
  }
}

// Sought, a moment has the height it has when it is played to, whichever was asked for first.
void TestSoughtAsPlayed() {
  const GamePerformance storm = Storming();
  Terrain terrain;
  terrain.height = [](float x, float z) { return 0.1f * std::sin(3.0f * x) + 0.15f * z; };
  const Carried carry = CarryOver(&storm, WalkPoint{0, 0, 0}, 0, 1);
  WayGrounds played, sought;
  float height = 0;
  for (int i = 0; i <= 100; ++i) {
    played.At(carry, i / 100.0, &height);
    played.Read(24, terrain.Look());
  }
  sought.At(carry, 1.0, &height);
  ReadAll(&sought, &terrain);
  for (double into = 0; into <= 1.0; into += 0.037) {
    float one = 0, other = 0;
    CHECK(played.At(carry, into, &one) && sought.At(carry, into, &other));
    CHECK(std::fabs(one - other) < 0.02f);
  }
}

void TestOffTheGround() {
  const GamePerformance storm = Storming();
  Terrain terrain;
  terrain.height = [](float, float) { return 0.0f; };
  WayGrounds grounds;
  float height = 0;
  // On a table 40 cm up: it keeps the height its film gives it.
  const Carried table = CarryOver(&storm, WalkPoint{0, 0.4f, 0}, 0, 1);
  CHECK(!grounds.At(table, 1, &height));
  ReadAll(&grounds, &terrain);
  CHECK(!grounds.At(table, 1, &height) && terrain.casts >= 1 && terrain.casts <= 5 && grounds.serial() == 0);
  // Ground that is not there yet (the place streams in): looked for again after a while.
  bool there = false;
  int asked = 0;
  const Carried far = CarryOver(&storm, WalkPoint{50, 0, 50}, 0, 1);
  CHECK(!grounds.At(far, 1, &height));
  const auto look = [&](const float*, float* found) {
    ++asked;
    *found = 0.02f;
    return there;
  };
  for (int i = 0; i < 50; ++i) grounds.Read(24, look);
  CHECK(asked == 1 && !grounds.At(far, 1, &height));
  there = true;
  for (int i = 0; i < 50; ++i) grounds.Read(24, look);
  CHECK(grounds.At(far, 1, &height) && std::fabs(height - 0.02f) < 1e-6f);
}

// The map comes in while the way is read: what was not there is looked for again. A real drop is taken for one in the end.
void TestTheMapComesInLate() {
  const GamePerformance storm = Storming();
  Terrain terrain;
  terrain.height = [](float x, float z) { return std::hypot(x, z) > 1.0f ? -50.0f : 0.0f; };
  const Carried carry = CarryOver(&storm, WalkPoint{0, 0, 0}, 0, 1);
  WayGrounds late, drop;
  float height = 0;
  CHECK(!late.At(carry, 1, &height) && !drop.At(carry, 1, &height));
  for (int i = 0; i < 100; ++i) late.Read(24, terrain.Look());
  CHECK(late.At(carry, 1, &height) && std::fabs(height) < 1e-6f);   // as high as it was meanwhile
  ReadAll(&drop, &terrain);
  CHECK(drop.At(carry, 1, &height) && std::fabs(height) < 1e-6f);
  const int looks = terrain.casts;
  ReadAll(&drop, &terrain);
  CHECK(terrain.casts == looks);                                    // and is not looked for over and over
  terrain.height = [](float x, float z) { return -0.1f * std::hypot(x, z); };
  ReadAll(&late, &terrain);
  float place[3] = {}, heading = 0;
  CarryBy(GoneSince(carry, 1), place, &heading);
  CHECK(late.At(carry, 1, &height) && std::fabs(height - terrain.height(place[0], place[2])) < 0.02f);
}

// The heights go into the plan: where the clip leaves its actor, and the next begins, at the height of the ground there.
void TestAPlanOnASlope() {
  const GamePerformance storm = Storming();
  Film film = FilmOf(ActorAt(0, 0, 0, 0), storm);
  film.actor().clips = {ClipOf(storm, 0, 120), ClipOf(storm, 150, 120)};
  Terrain terrain;
  terrain.height = [](float x, float z) { return 0.15f * z - 0.1f * x; };
  WayGrounds grounds;
  film.ground = [&](const Carried& carry, double into, float* height) { return grounds.At(carry, into, height); };
  for (int i = 0; i < 6; ++i) {
    film.Plan();
    ReadAll(&grounds, &terrain);
  }
  for (const double frame : {0.0, 60.0, 119.9999, 120.0, 140.0, 150.0, 200.0, 270.0, 500.0}) {
    const Body body = film.At(frame);
    CHECK(std::fabs(body.place[1] - terrain.height(body.place[0], body.place[2])) < 0.015f);
  }
  CHECK(Same(film.At(119.9999), film.At(120), 0.002f) && Same(film.At(269.9999), film.At(270), 0.002f));
}

// --- who else asks for the plan ---

void TestPlansAreKept() {
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  const int bob = doc.AddItem(ItemKind::Actor, "Bob");
  const auto find = [&](int id) -> const Item& {
    return *std::find_if(doc.shot().items.begin(), doc.shot().items.end(), [&](const Item& item) { return item.id == id; });
  };
  ActorPlans plans;
  int made = 0;
  const auto make = [&](const Item&) {
    ++made;
    return ActorPlan{};
  };
  for (int i = 0; i < 100; ++i) {
    plans.Get(doc, find(ann), nullptr, 1, make);
    plans.Get(doc, find(bob), nullptr, 1, make);
  }
  CHECK(made == 2 && plans.made() == 2);
  plans.Get(doc, find(ann), nullptr, 2, make);   // more of the ground is known
  CHECK(made == 3);
  plans.Get(doc, find(ann), &made, 2, make);     // other tracks
  CHECK(made == 4);
  doc.EditItem(ann, "Turn")->heading += 1;
  plans.Get(doc, find(ann), &made, 2, make);
  CHECK(made == 5);
  const Item copy = find(ann);                   // not the film's own: worked out for it, and none of the film's is lost
  plans.Get(doc, copy, &made, 2, make);
  plans.Get(doc, find(ann), &made, 2, make);
  CHECK(made == 6 && plans.made() == 5);
  // One who rides beside one who never does: neither's plan is lost to the other's.
  for (int i = 0; i < 100; ++i) {
    plans.Get(doc, find(ann), &made, 2, make);
    plans.Get(doc, find(bob), nullptr, 2, make);
  }
  CHECK(plans.made() == 6);
}

// A camera that keeps to someone sees them from the same side at the same moment of a clip when the film is cut to begin or
// end in the middle of a turn; and never leaps.
void TestCamerasAfterACut() {
  GamePerformance flex = Storming();
  CHECK(ParseWay("200:0,0,0;400:0,100,1800;700:0,100,1800;900:0,0,0;1000:0,0,0", &flex.way));   // turned round and back
  Film film = FilmOf(ActorAt(5, 2, 7, 60), flex);
  film.actor().clips = {ClipOf(flex, 30, 120), ClipOf(flex, 200, 60)};   // the second ends turned round
  const auto steady = [](const Film& of, double frame) { return SteadyAt(of.actor(), of.Plan(), frame, kFps, MeasuredGaits()); };
  for (const int first : {60, 90, 120}) {
    Film cut = film;
    CHECK(TrimShot(&cut.shot, first, 599, kFps, MeasuredGaits(), [&](const Item&) { return film.Shared(); }));
    for (int frame = first; frame < 190; ++frame) {
      const float off = std::remainder(steady(film, frame).heading - steady(cut, frame - first).heading, 2 * kPi);
      CHECK(std::fabs(off) < kMostRadians * 5);
    }
  }
  float last = steady(film, 0).heading;
  for (double frame = 0; frame <= 400; frame += 0.5) {
    const float now = steady(film, frame).heading;
    CHECK(std::fabs(std::remainder(now - last, 2 * kPi)) < 0.3f);   // half a turn in 0.3 s at the most, eased
    last = now;
  }
  CHECK(std::fabs(std::remainder(last - film.At(400).heading, 2 * kPi)) < kMostRadians);
}

// A camera that keeps to someone a clip carries goes with them, evenly.
void TestCamerasFollow() {
  GamePerformance dance = Storming();
  CHECK(ParseWay("200:300,0,1800;400:0,300,3600;600:-300,0,5400;800:0,300,7200;1000:0,1500,7200", &dance.way));
  Film film = FilmOf(ActorAt(0, 0, 0, 0), dance);
  film.actor().clips = {ClipOf(dance, 30, 120)};
  PlanSource source;
  source.fps = kFps;
  source.gaits = MeasuredGaits();
  source.plan_for = [&](const Item&) { return film.Shared(); };
  const SubjectPlan plan = PlanOf(film.shot, 3, source);
  const SubjectAt before = plan(0), after = plan(400);
  CHECK(before.known && after.known);
  const Body ends = film.At(400);
  CHECK(std::fabs(after.place.position[0] - ends.place[0]) < 1e-3f && std::fabs(after.place.position[2] - ends.place[2]) < 1e-3f);
  float turned = 0;
  SubjectAt last = before;
  for (double frame = 0; frame <= 200; frame += 0.5) {
    const SubjectAt now = plan(frame);
    const Body body = film.At(frame);
    CHECK(std::hypot(now.place.position[0] - body.place[0], now.place.position[2] - body.place[2]) < 0.2f);
    CHECK(std::hypot(now.place.position[0] - last.place.position[0], now.place.position[2] - last.place.position[2]) < 0.04f);
    turned = std::max(turned, std::fabs(std::remainder(now.place.heading - last.place.heading, 2 * kPi)));
    last = now;
  }
  CHECK(turned < 0.02f);   // two spins in it do not turn the camera
}

// A camera on someone in a car is where the car is, not on the mark they had before.
void TestCamerasRide() {
  const GamePerformance storm = Storming();
  Item rider = ActorAt(0, 0, 0, 0);
  rider.rides = 9;
  rider.rides_from = 60;
  rider.rides_until = 200;
  const Film film = FilmOf(rider, storm, {CarAt(9, 12, 0, 5, 90)});
  PlanSource source;
  source.fps = kFps;
  source.gaits = MeasuredGaits();
  source.plan_for = [&](const Item&) { return film.Shared(); };
  const SubjectPlan plan = PlanOf(film.shot, 3, source);
  const Placement stood = plan(59).place, seated = plan(120).place, got_out = plan(300).place;
  CHECK(std::hypot(stood.position[0], stood.position[2]) < 1e-3f);
  CHECK(std::hypot(seated.position[0] - 12, seated.position[2] - 5) < 0.6f);
  const Body out = film.At(300);
  CHECK(std::hypot(got_out.position[0] - out.place[0], got_out.position[2] - out.place[2]) < 1e-3f);
  CHECK(std::hypot(out.place[0] - 12, out.place[2] - 5) < 3.0f);
}

// The timeline's blocks snap to a walk as long as it is after the performance before it.
void TestTheTimelineKnows() {
  const GamePerformance storm = Storming();
  Film film = FilmOf(ActorAt(0, 0, 0, 0), storm);
  film.actor().clips = {ClipOf(storm, 0, 120)};
  film.actor().walks = {WalkTo(150, {WalkPoint{0, 0, 8}})};
  const ActorPlan plan = film.Plan();
  const WalkBlock block = WalkBlocksOf(film.actor(), kFps, MeasuredGaits(), &plan.restart)[0];
  const WalkBlock drawn = WalkBlocksOf(film.actor(), kFps, MeasuredGaits())[0];
  CHECK(block.frames != drawn.frames);
  const std::vector<int> edges = SnapEdges(film.shot, 0, kFps, 0, -1, -1, -1, [&](const Item&) { return film.Shared(); });
  CHECK(std::count(edges.begin(), edges.end(), block.start + block.frames) == 1);
  CHECK(std::count(edges.begin(), edges.end(), drawn.start + drawn.frames) == 0);
}

// A plan's own walk blocks are the ones worked out anew, and an actor changed since the plan was made gets new ones.
void TestThePlansBlocks() {
  const GamePerformance storm = Storming();
  Film film = FilmOf(ActorAt(1, 2, 0, 30), storm);
  film.actor().clips = {ClipOf(storm, 0, 120)};
  film.actor().walks = {WalkTo(150, {WalkPoint{0, 0, 8}, WalkPoint{3, 0, 11}}), WalkTo(900, {WalkPoint{-4, 0, 2}})};
  const GaitTable gaits = MeasuredGaits();
  const ActorPlan plan = film.Plan();
  const auto same = [&](const Item& actor) {
    const std::vector<WalkBlock> anew = WalkBlocksOf(actor, kFps, gaits, &plan.restart), kept = BlocksByPlan(actor, plan, kFps, gaits);
    bool all = anew.size() == kept.size();
    for (size_t i = 0; all && i < anew.size(); ++i) {
      all = anew[i].start == kept[i].start && anew[i].frames == kept[i].frames && anew[i].metres == kept[i].metres &&
            anew[i].from == kept[i].from && anew[i].from_heading == kept[i].from_heading;
    }
    for (int frame = 0; all && frame < 1400; frame += 7) {
      const Stand a = StandOf(actor, frame, kFps, gaits, &plan.restart), b = StandByPlan(actor, plan, frame, kFps, gaits);
      all = a.position == b.position && a.heading == b.heading && a.walk == b.walk && a.metres == b.metres;
    }
    return all;
  };
  CHECK(plan.blocks.size() == 2 && plan.made_of != 0);
  CHECK(same(film.actor()));
  Item changed = film.actor();
  changed.walks[0].points[1] = WalkPoint{9, 0, 20};
  CHECK(same(changed));
  changed = film.actor();
  changed.walks[1].start = 1000;
  CHECK(same(changed));
  changed = film.actor();
  changed.walks[0].pace = 0.7f;
  CHECK(same(changed));
  changed = film.actor();
  changed.walks[0].gait_keys = {GaitKey{40, Gait::Run}};
  CHECK(same(changed));
  changed = film.actor();
  changed.walks.pop_back();
  CHECK(same(changed));
  changed = film.actor();
  changed.walks[0].take = {BodyKey{0, WalkPoint{0, 0, 0}, 0}, BodyKey{2, WalkPoint{0, 0, 3}, 0}};
  CHECK(same(changed));
}

// A copy of the actor lies elsewhere, its takes too: with a plan of its own it has the very blocks of the film's, not such as are worked
// out again at every look.
void TestACopyHasThePlansBlocks() {
  const GamePerformance storm = Storming();
  Film film = FilmOf(ActorAt(1, 2, 0, 30), storm);
  film.actor().clips = {ClipOf(storm, 0, 120)};
  film.actor().walks = {WalkTo(150, {WalkPoint{0, 0, 8}}), WalkTo(900, {WalkPoint{-4, 0, 2}})};
  film.actor().walks[0].take = {BodyKey{0, WalkPoint{0, 0, 0}, 0}, BodyKey{2, WalkPoint{0, 0, 3}, 0}};
  const GaitTable gaits = MeasuredGaits();
  ActorPlan plan = film.Plan();
  CHECK(plan.blocks.size() == 2);
  if (plan.blocks.size() != 2) return;
  plan.blocks[0].metres = 1234;   // to know them again
  const Item copy = film.actor();
  const ActorPlan its = PlanOfACopy(plan, film.actor(), copy, kFps);
  CHECK(BlocksByPlan(copy, its, kFps, gaits)[0].metres == 1234 && BlocksByPlan(film.actor(), plan, kFps, gaits)[0].metres == 1234);
  CHECK(BlocksByPlan(copy, plan, kFps, gaits)[0].metres != 1234);
  // The actor or the copy changed since: nothing old is taken.
  Item changed = copy;
  changed.walks[1].start = 1000;
  CHECK(BlocksByPlan(changed, its, kFps, gaits)[0].metres != 1234);
  film.actor().walks[1].start = 1000;
  CHECK(BlocksByPlan(copy, PlanOfACopy(plan, film.actor(), copy, kFps), kFps, gaits)[0].metres != 1234);
}

// A drive is told of someone a performance left in its way, and not of one it took out of it.
void TestDrivesMeetThemThere() {
  const GamePerformance storm = Storming();
  Item stays = ActorAt(0, 0, 0, 0);          // ends 2.6 m on from the mark, 0.9 m to its side
  stays.clips = {ClipOf(storm, 0, 120)};
  Item car = CarAt(9, -0.9f, 0, 40, 0);
  Drive drive;
  drive.start = 200;
  drive.points = {WalkPoint{-0.9f, 0, -40}};
  const auto warned = [&](const Item& actor, float at_x) {
    const Film film = FilmOf(actor, storm);
    Item mover = car;
    mover.position[0] = at_x;
    mover.drives = {drive};
    mover.drives[0].points[0][0] = at_x;
    DriveWorld world;
    world.performance_for = film.of;
    return !BakeDrives({mover, actor}, kFps, world).warnings.empty();
  };
  stays.position[0] = 20;                     // out of the car's way by far, but for where the clip takes them
  stays.heading = 0;
  CHECK(warned(stays, 19.1f));
  Item still = stays;
  still.clips.clear();
  CHECK(!warned(still, 17.0f) && !warned(stays, 15.0f));
  // What keeps them from getting there is known at once: dead before it, the warning goes.
  Item mover = car;
  stays.heading = 90;                         // 2.6 m to the side: into a lane well off their mark
  mover.position[0] = 16.6f;
  mover.drives = {drive};
  mover.drives[0].points[0][0] = 16.6f;
  Document doc(GameFilm());
  stays.clips = {ClipOf(storm, 0, 4 * doc.film().fps)};   // the whole of it
  doc.EditShot("Both")->items = {mover, stays};
  DriveBakery bakery;
  DriveWorld world;
  world.performance_for = [&](const Item&, const Clip&) { return &storm; };
  CHECK(!bakery.Get(doc, world)->warnings.empty());
  doc.EditItem(stays.id, "Dies")->dies_at = 5;
  CHECK(bakery.Get(doc, world)->warnings.empty());
}

void TestTheShippedWays() {
  std::ifstream file("data/performance_ways.txt", std::ios::binary);
  CHECK(file.good());
  std::stringstream text;
  text << file.rdbuf();
  PerformanceWays ways;
  ways.Parse(text.str());
  CHECK(ways.size() > 300);
  size_t lines = 0;
  std::string line;
  std::istringstream each(text.str());
  while (std::getline(each, line)) lines += !line.empty() && line[0] != '#' && line[0] != '\r' ? 1 : 0;
  CHECK(lines == ways.size());   // every one of them could be read
  std::ifstream performances("data/performances.txt", std::ios::binary);
  std::stringstream list;
  list << performances.rdbuf();
  size_t going = 0;
  for (const GamePerformance& one : ParsePerformances(list.str())) {
    const PerformanceWay& way = ways.Of(one.dict, one.clip);
    if (way.empty()) continue;
    ++going;
    CHECK(way.front().phase == 0 && way.back().phase == 1);
    for (const WaySpot& spot : way) CHECK(std::hypot(spot.across, spot.along) < 60.0f && std::fabs(spot.turned) < 40.0f);
  }
  CHECK(going > 300);
  const PerformanceWay& back = ways.Of("gameplay@interaction_ped@intimidation@on_ass@back_away@var_a", "back_away_fwd_0");
  CHECK(!back.empty() && std::fabs(SpotAt(back, 1).along + 0.969f) < 0.01f);
}

}  // namespace

int main() {
  TestTheFloorOfAClip();
  TestSpots();
  TestAWayWithAStart();
  TestThinned();
  TestAheadIsAhead();
  TestStaysWhereItWent();
  TestBeginsWhereItStands();
  TestRoundAfterRound();
  TestWalksOnFromThere();
  TestEveryStretchOfAClip();
  TestATakeAfterAClip();
  TestWhatElseHasThem();
  TestDiesInAClip();
  TestWalksDoNotOverlap();
  TestTheSameHoweverItIsPlayed();
  TestTrimmed();
  TestOverASlope();
  TestSoughtAsPlayed();
  TestOffTheGround();
  TestTheMapComesInLate();
  TestAPlanOnASlope();
  TestPlansAreKept();
  TestCamerasAfterACut();
  TestCamerasFollow();
  TestCamerasRide();
  TestTheTimelineKnows();
  TestThePlansBlocks();
  TestACopyHasThePlansBlocks();
  TestDrivesMeetThemThere();
  TestTheShippedWays();
  return test::Finish("performance_carry_tests");
}
