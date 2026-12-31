// Who goes along with a film vehicle without a seat in it (core/goes_along.h).

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "check.h"
#include "core/drive_plan.h"
#include "core/film.h"
#include "core/goes_along.h"
#include "core/performance_carry.h"
#include "core/vehicle_place.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr int kFps = 60;
constexpr char kSchafter[] = "Vehicles/Coupes & Sedans/schafters/Schafter S";

// Where a vehicle is at a second.
struct Pose {
  float ground[3] = {};
  float turn[3] = {};   // nose up, lean, heading
};
using Way = std::function<Pose(double seconds)>;

// The feet of somebody at a place on it.
WalkPoint FeetAt(const Pose& pose, const VehiclePlace& at) {
  const float ch = std::cos(pose.turn[2]), sh = std::sin(pose.turn[2]), cp = std::cos(pose.turn[0]), sp = std::sin(pose.turn[0]), cr = std::cos(pose.turn[1]), sr = std::sin(pose.turn[1]);
  const float up = at.up + 1.0f - kOriginOverGround;   // of the middle over the vehicle's origin
  const float side = at.across * cr + up * sr, over = up * cr - at.across * sr;
  const float level = at.along * cp - over * sp, z = at.along * sp + over * cp;
  const float x = side * ch - level * sh, y = side * sh + level * ch;
  return {pose.ground[0] + x, pose.ground[1] + kOriginOverGround + z - 1.0f, pose.ground[2] - y};
}

// Sets off after five seconds, up to `most` and down to a stand again in the last five, in curves, over hills.
Way Driving(double most, double seconds) {
  const auto metres = [=](double t) {
    const double ramp = 10, from = 5, until = seconds - 5;
    const auto eased = [&](double s) { return most * s * s / (2 * ramp); };
    if (t <= from) return 0.0;
    if (t < from + ramp) return eased(t - from);
    if (t < until - ramp) return eased(ramp) + most * (t - from - ramp);
    const double all = 2 * eased(ramp) + most * (until - from - 2 * ramp);
    return t < until ? all - eased(until - t) : all;
  };
  return [=](double t) {
    Pose pose;
    // Along a way of small steps, the heading and the slope of which change with the metres.
    const double at = metres(t);
    double x = 0, y = 0, z = 0;
    const auto heading = [](double m) { return 0.5 * std::sin(m / 120.0); };
    const auto slope = [](double m) { return 0.08 * std::sin(m / 90.0); };
    constexpr double kStep = 0.5;
    for (double m = 0; m < at; m += kStep) {
      const double by = std::min(kStep, at - m), h = heading(m), up = slope(m);
      x -= std::sin(h) * std::cos(up) * by;
      z -= std::cos(h) * std::cos(up) * by;
      y += std::sin(up) * by;
    }
    pose.ground[0] = static_cast<float>(x);
    pose.ground[1] = static_cast<float>(y);
    pose.ground[2] = static_cast<float>(z);
    pose.turn[0] = static_cast<float>(slope(at));
    pose.turn[2] = static_cast<float>(heading(at));
    return pose;
  };
}

Item Car(int id, const Way& way, double seconds) {
  Item car;
  car.id = id;
  car.kind = ItemKind::Vehicle;
  car.kit = kSchafter;
  std::vector<BodySample> samples;
  for (double t = 0; t <= seconds; t += 1.0 / 30) {
    const Pose pose = way(t);
    BodySample sample;
    sample.seconds = t;
    sample.place = {pose.ground[0], pose.ground[1], pose.ground[2]};
    sample.pitch = pose.turn[0];
    sample.roll = pose.turn[1];
    sample.heading = pose.turn[2];
    samples.push_back(sample);
  }
  Drive drive;
  drive.name = "Recording 1";
  drive.take = KeysOfBody(samples);
  car.drives.push_back(drive);
  for (int i = 0; i < 3; ++i) car.position[i] = samples.front().place[static_cast<size_t>(i)];
  car.heading = samples.front().heading * 57.29578f;
  return car;
}

Item Someone(int id, const std::vector<BodySample>& samples) {
  Item who;
  who.id = id;
  who.kind = ItemKind::Actor;
  who.passing = who.marked = true;
  Walk walk;
  walk.name = "Recording 1";
  walk.take = KeysOfBody(samples);
  who.walks.push_back(walk);
  for (int i = 0; i < 3; ++i) who.position[i] = samples.front().place[static_cast<size_t>(i)];
  who.heading = samples.front().heading * 57.29578f;
  return who;
}

// Read as late as the game may have them: `late` seconds, and by the next tick as much more or less as `varies`.
std::vector<BodySample> OnIt(const Way& way, const std::function<VehiclePlace(double)>& at, double seconds, double late, double varies = 0) {
  std::vector<BodySample> samples;
  int tick = 0;
  for (double t = 0; t <= seconds; t += 1.0 / 30, ++tick) {
    const VehiclePlace place = at(t);
    const Pose pose = way(t - late + (tick % 3 - 1) * varies);
    BodySample sample;
    sample.seconds = t;
    sample.place = FeetAt(pose, place);
    sample.heading = std::remainder(pose.turn[2] + place.turn, 6.2831853f);
    samples.push_back(sample);
  }
  return samples;
}

struct Set {
  Shot shot;
  DriveTracks tracks;
  std::vector<AlongWith> Along(int actor) const {
    for (const Item& item : shot.items) {
      if (item.id == actor) return GoesAlongWith(shot, item, WalkBlocksOf(item, kFps, GaitTable{}), tracks, kFps);
    }
    return {};
  }
};
Set With(std::vector<Item> items) {
  Set set;
  set.shot.items = std::move(items);
  set.tracks = BakeDrives(set.shot.items, kFps, DriveWorld{});
  return set;
}

constexpr VehiclePlace kInTheBoot{-0.02f, -2.15f, -0.42f, 0.05f};
VehiclePlace InTheBoot(double) { return kInTheBoot; }

bool Near(const VehiclePlace& a, const VehiclePlace& b, float metres) {
  return std::hypot(a.across - b.across, a.along - b.along, a.up - b.up) <= metres && std::fabs(std::remainder(a.turn - b.turn, 6.2831853f)) <= 0.05f;
}

// Somebody lies in the boot of a car, and the recording has them back from it by 0.043 s: 1.7 m at 40 m/s.
void TestWhoIsInTheBootStaysInIt() {
  const double seconds = 60;
  const Way way = Driving(40, seconds);
  const Set set = With({Car(1, way, seconds), Someone(2, OnIt(way, InTheBoot, seconds, 0.043))});
  const std::vector<AlongWith> along = set.Along(2);
  CHECK(along.size() == 1);
  if (along.empty()) return;
  CHECK(along[0].vehicle == 1);
  // From before it sets off until it stands again.
  CHECK(along[0].from <= 1 && along[0].until >= (seconds - 0.2) * kFps);
  CHECK(Near(along[0].at, kInTheBoot, 0.05f));
  // So fastened they are where they were on it, at every speed.
  float furthest = 0, slid = 0;
  const Item& who = set.shot.items[1];
  const std::vector<WalkBlock> blocks = WalkBlocksOf(who, kFps, GaitTable{});
  for (double t = 0; t <= seconds; t += 0.25) {
    const WalkPoint is = FeetAt(way(t), along[0].at), was = FeetAt(way(t), kInTheBoot);
    const OnPath read = TakeAt(who.walks[0].take, blocks[0].from, blocks[0].from_heading, t);
    furthest = std::max(furthest, std::hypot(is[0] - was[0], is[1] - was[1], is[2] - was[2]));
    slid = std::max(slid, std::hypot(read.position[0] - was[0], read.position[1] - was[1], read.position[2] - was[2]));
  }
  CHECK(furthest <= 0.05f);
  CHECK(slid > 1.5f);   // and this is what the film showed
}

// They are not late by the same time in every tick.
void TestATickMoreOrLess() {
  const double seconds = 60;
  const Way way = Driving(38, seconds);
  const Set set = With({Car(1, way, seconds), Someone(2, OnIt(way, InTheBoot, seconds, 0.043, 0.012))});
  const std::vector<AlongWith> along = set.Along(2);
  CHECK(along.size() == 1);
  CHECK(!along.empty() && Near(along[0].at, kInTheBoot, 0.08f));
  CHECK(!along.empty() && along[0].until - along[0].from > (seconds - 1) * kFps);
}

// One who sits in it, only that the film does not have them on the seat, is not late at all.
void TestWhoIsNotLate() {
  const VehiclePlace seat{0.42f, 0.22f, -0.33f, 0};
  const Way way = Driving(15, 40);
  const Set set = With({Car(1, way, 40), Someone(2, OnIt(way, [&](double) { return seat; }, 40, 0))});
  const std::vector<AlongWith> along = set.Along(2);
  CHECK(along.size() == 1);
  CHECK(!along.empty() && Near(along[0].at, seat, 0.02f));
}

// The film begins and ends while it drives at one speed: nothing tells how late they are, and in the boot is where they are.
void TestAtOneSpeed() {
  const Way way = [](double t) {
    Pose pose;
    pose.ground[2] = static_cast<float>(-35 * t);
    return pose;
  };
  const Set set = With({Car(1, way, 20), Someone(2, OnIt(way, InTheBoot, 20, 0.043))});
  const std::vector<AlongWith> along = set.Along(2);
  CHECK(along.size() == 1);
  CHECK(!along.empty() && Near(along[0].at, kInTheBoot, 0.25f));
}

// They stood behind it and were put in before it drove, and were taken out of it again afterwards.
void TestOnlyWhileTheyAreInIt() {
  const double seconds = 60;
  const Way way = Driving(30, seconds);
  const auto at = [&](double t) {
    if (t < 3) return VehiclePlace{0.1f, -2.6f, 0, 0};
    if (t > 57.5) return VehiclePlace{2.5f, -2.0f, 0, 1.5f};
    return kInTheBoot;
  };
  const Set set = With({Car(1, way, seconds), Someone(2, OnIt(way, at, seconds, 0.04))});
  const std::vector<AlongWith> along = set.Along(2);
  CHECK(along.size() == 1);
  if (along.empty()) return;
  CHECK(Near(along[0].at, kInTheBoot, 0.05f));
  CHECK(std::fabs(along[0].from / kFps - 3) <= 0.5);
  CHECK(std::fabs(along[0].until / kFps - 57.5) <= 0.5);
  CHECK(!AlongAt(along, 2 * kFps) && AlongAt(along, 30 * kFps) == &along[0] && !AlongAt(along, 58.5 * kFps));
}

// Beside a car that goes as fast as they run nobody goes along with it, nor does one whom it passes, or behind whom it comes.
void TestARunnerIsFree() {
  const Way slow = Driving(5, 40);
  for (const VehiclePlace& at : {VehiclePlace{1.5f, 0.2f, 0, 0}, VehiclePlace{-1.6f, -1, 0, 0}, VehiclePlace{0.3f, 3.6f, 0, 0}, VehiclePlace{0, -3.4f, 0, 0}}) {
    const Set beside = With({Car(1, slow, 40), Someone(2, OnIt(slow, [&](double) { return at; }, 40, 0))});
    CHECK(beside.Along(2).empty());
  }
  // It goes through where they run, as it may in a film.
  const Way fast = Driving(20, 40);
  std::vector<BodySample> runs, stands;
  for (double t = 0; t <= 40; t += 1.0 / 30) {
    BodySample sample;
    sample.seconds = t;
    sample.place = {0, 0, static_cast<float>(-20 - 4 * t)};
    runs.push_back(sample);
    sample.place = {0, 0, -60};
    stands.push_back(sample);
  }
  const Set passed = With({Car(1, fast, 40), Someone(2, runs), Someone(3, stands)});
  CHECK(passed.Along(2).empty());
  CHECK(passed.Along(3).empty());
}

// Who has a seat is on that.
void TestASeatGoesBefore() {
  const Way way = Driving(20, 40);
  Item who = Someone(2, OnIt(way, InTheBoot, 40, 0.04));
  who.rides = 1;
  who.seat = 1;
  const Set set = With({Car(1, way, 40), who});
  CHECK(set.Along(2).empty());
  // Until they are out of it.
  who.rides_until = 20 * kFps;
  const std::vector<AlongWith> after = With({Car(1, way, 40), who}).Along(2);
  CHECK(after.size() == 1 && after[0].from >= 20 * kFps);
}

// How far the film has them from where they are fastened on it, metres and radians.
void Apart(const Set& set, const Way& way, const AlongWith& with, double frame, float* metres, float* turned) {
  const Item& who = set.shot.items[1];
  const std::vector<WalkBlock> blocks = WalkBlocksOf(who, kFps, GaitTable{});
  const OnPath film = TakeAt(who.walks[0].take, blocks[0].from, blocks[0].from_heading, frame / kFps);
  const VehiclePlace at = PlaceAlong(with, frame, kFps);
  const Pose pose = way(frame / kFps);
  const WalkPoint is = FeetAt(pose, at);
  *metres = std::hypot(is[0] - film.position[0], is[1] - film.position[1], is[2] - film.position[2]);
  *turned = std::fabs(std::remainder(pose.turn[2] + at.turn - film.heading, 6.2831853f));
}

// The film cuts to them twenty metres off, or from there, at any moment between two looks at them: they are off the vehicle
// from that frame on, and on it from the frame they are there.
void TestACutTakesThemOffAtOnce() {
  const double seconds = 60;
  const Way way = Driving(38, seconds);
  for (int tick = 0; tick < 4; ++tick) {
    const double goes = 40 + tick / 30.0, comes = 12 + tick / 30.0;
    std::vector<BodySample> samples = OnIt(way, InTheBoot, seconds, 0.043);
    for (BodySample& sample : samples) {
      if (sample.seconds > comes - 0.01 && sample.seconds < goes - 0.01) continue;
      sample.place[0] += 15;
      sample.place[2] += 13;
    }
    const Set set = With({Car(1, way, seconds), Someone(2, samples)});
    const std::vector<AlongWith> along = set.Along(2);
    CHECK(along.size() == 1);
    if (along.empty()) continue;
    // With the tick that has them there: up to it they are held where they were (core/walk_plan.cpp), as the picture is.
    CHECK(along[0].until <= goes * kFps && along[0].until >= goes * kFps - 0.15);
    CHECK(along[0].from <= comes * kFps && along[0].from >= comes * kFps - 0.15);
    for (double frame = goes * kFps; frame < goes * kFps + 7; ++frame) CHECK(!AlongAt(along, frame));
    // And until then they are in it, not on the way to where they are next.
    CHECK(Near(PlaceAlong(along[0], along[0].until - 1, kFps), kInTheBoot, 0.2f));
    CHECK(Near(PlaceAlong(along[0], along[0].from + 1, kFps), kInTheBoot, 0.2f));
  }
}

// Out of it they get as it stands, turning at 1.5 radians a second and stepping off: no tick puts them round or aside.
void TestNoTickPutsThemRound() {
  const double seconds = 60;
  const Way way = Driving(30, seconds);
  const auto at = [&](double t) {
    VehiclePlace place = kInTheBoot;
    const float out = static_cast<float>(std::max(0.0, t - 56.5)), in = static_cast<float>(std::max(0.0, 3 - t));
    place.turn += std::min(1.5f, 1.5f * out) - std::min(1.5f, 1.5f * in);
    place.across += std::min(2.0f, 0.8f * out) + std::min(2.0f, 0.8f * in);
    return place;
  };
  const Set set = With({Car(1, way, seconds), Someone(2, OnIt(way, at, seconds, 0.04))});
  const std::vector<AlongWith> along = set.Along(2);
  CHECK(along.size() == 1);
  if (along.empty()) return;
  float metres = 0, turned = 0;
  Apart(set, way, along[0], along[0].from, &metres, &turned);
  CHECK(metres <= 0.02f && turned <= 0.02f);
  Apart(set, way, along[0], along[0].until - 0.01, &metres, &turned);
  CHECK(metres <= 0.02f && turned <= 0.02f);
  VehiclePlace before = PlaceAlong(along[0], along[0].from, kFps);
  for (double frame = along[0].from; frame < along[0].until; ++frame) {
    const VehiclePlace now = PlaceAlong(along[0], frame, kFps);
    CHECK(Near(now, before, 0.04f));
    before = now;
  }
  CHECK(Near(PlaceAlong(along[0], 30 * kFps, kFps), kInTheBoot, 0.05f));
}

// On the bed they move over a little as it drives, and are held in the new place too.
void TestTheyMoveOverALittle() {
  const double seconds = 60;
  const Way way = Driving(30, seconds);
  for (const float over : {0.2f, 0.35f, 0.45f, 0.8f}) {
    const auto at = [&](double t) {
      VehiclePlace place = kInTheBoot;
      place.across += over * static_cast<float>(std::clamp((t - 38) / 0.5, 0.0, 1.0));
      return place;
    };
    const Set set = With({Car(1, way, seconds), Someone(2, OnIt(way, at, seconds, 0.043))});
    const std::vector<AlongWith> along = set.Along(2);
    CHECK(!along.empty());
    for (const double t : {20.0, 37.0, 39.5, 45.0, 58.0}) {
      const AlongWith* const with = AlongAt(along, t * kFps);
      CHECK(with && Near(PlaceAlong(*with, t * kFps, kFps), at(t), over <= 0.2f ? 0.21f : 0.06f));
    }
  }
}

// What an edit of something else leaves as it was is not reckoned again; what they are told from is.
void TestWhatIsReckonedAgain() {
  const Way way = Driving(20, 40);
  Film film;
  film.shots.emplace_back();
  film.shots[0].items = {Car(1, way, 40), Someone(2, OnIt(way, InTheBoot, 40, 0.04)), Someone(3, OnIt(way, InTheBoot, 40, 0.04))};
  Document doc(film);
  const auto made_of = [&](int id) {
    for (const Item& item : doc.shot().items) {
      if (item.id == id) return AlongMadeOf(item, PlanActor(doc.shot().items, item, WalkRestart{}, kFps, GaitTable{}, {}));
    }
    return uint64_t{0};
  };
  const uint64_t was = made_of(2);
  CHECK(was != 0 && was == made_of(2) && was != made_of(3));
  doc.EditItem(3, "Move")->walks[0].start = 60;
  doc.EditItem(1, "Name")->name = "The car";
  doc.EditItem(2, "Name")->name = "The one in it";
  CHECK(was == made_of(2));
  doc.EditItem(2, "Ride")->rides = 1;
  const uint64_t rides = made_of(2);
  CHECK(rides != was);
  doc.EditItem(2, "Ride")->rides_until = 300;
  const uint64_t until = made_of(2);
  CHECK(until != rides);
  doc.EditItem(2, "Move")->walks[0].start = 60;
  const uint64_t later = made_of(2);
  CHECK(later != until);
  doc.EditItem(2, "Cut")->walks[0].take.pop_back();
  CHECK(made_of(2) != later);
}

// Another car that stands, or is somewhere else, has nobody.
void TestTheRightCar() {
  const Way way = Driving(25, 40);
  const Way beside = [&](double t) {
    Pose pose = way(t);
    pose.ground[0] += 3.0f;
    return pose;
  };
  const Way stands = [&](double) { return way(0); };
  const Set set = With({Car(1, stands, 40), Car(4, beside, 40), Car(7, way, 40), Someone(2, OnIt(way, InTheBoot, 40, 0.04))});
  const std::vector<AlongWith> along = set.Along(2);
  CHECK(along.size() == 1 && along[0].vehicle == 7);
}

// Fragmented short walks (0.2-0.8 s chunks) inside a 30 m/s bus with ±0.55 m recording-tick beat sawtooth in `along`
// must stay continuously attached as one rock-solid ride with zero sawtooth jitter.
void TestBusCabinSawtoothAndFragmentedWalks() {
  const double seconds = 30;
  const Way way = Driving(30, seconds);
  Item bus = Car(1, way, seconds);
  bus.kit = "Vehicles/Vans & Buses/bus2_dmg/Bus (Damaged)";
  const VehiclePlace spot{-0.46f, 0.40f, 0.25f, 0.0f};
  // ±0.018 s timing beat at 30 m/s = ±0.54 m sawtooth in `along`, split into short consecutive walks.
  const std::vector<BodySample> all = OnIt(way, [&](double) { return spot; }, seconds, 0.04f, 0.018);
  Item who;
  who.id = 2;
  who.kind = ItemKind::Actor;
  who.passing = who.marked = true;
  const double cuts[] = {0.0, 6.0, 6.3, 6.6, 6.9, 7.2, 7.5, 7.8, 8.1, 8.4, 9.0, 10.0, 15.0, 30.0};
  for (size_t c = 0; c + 1 < std::size(cuts); ++c) {
    std::vector<BodySample> chunk;
    for (const BodySample& s : all) {
      if (s.seconds >= cuts[c] - 1e-4 && s.seconds <= cuts[c + 1] + 1e-4) {
        BodySample copy = s;
        copy.seconds -= cuts[c];
        chunk.push_back(copy);
      }
    }
    Walk walk;
    walk.name = "Recording 1";
    walk.start = static_cast<int>(std::lround(cuts[c] * kFps));
    walk.take = KeysOfBody(chunk);
    who.walks.push_back(std::move(walk));
  }
  for (int i = 0; i < 3; ++i) who.position[i] = all.front().place[static_cast<size_t>(i)];
  who.heading = all.front().heading * 57.29578f;

  const Set set = With({bus, who});
  const std::vector<AlongWith> along = set.Along(2);
  CHECK(!along.empty());
  for (double t = 6.0; t <= 25.0; t += 0.1) {
    const AlongWith* with = AlongAt(along, t * kFps);
    CHECK(with != nullptr);
    if (with) CHECK(Near(PlaceAlong(*with, t * kFps, kFps), spot, 0.15f));
  }
}

// Actor walking down the aisle of a 30 m/s bus with ±0.50 m sawtooth noise: rides smoothly without frame-to-frame shake.
void TestBusCabinMovingActor() {
  const double seconds = 30;
  const Way way = Driving(30, seconds);
  Item bus = Car(1, way, seconds);
  bus.kit = "Vehicles/Vans & Buses/bus2_dmg/Bus (Damaged)";
  const auto aisle = [](double t) {
    const float u = static_cast<float>(std::clamp((t - 8.0) / 10.0, 0.0, 1.0));
    return VehiclePlace{-0.90f * u, -2.0f + 4.0f * u, 0.20f, 0.8f * u};
  };
  const Set set = With({bus, Someone(2, OnIt(way, aisle, seconds, 0.04f, 0.017))});
  const std::vector<AlongWith> along = set.Along(2);
  CHECK(!along.empty());
  VehiclePlace prev{};
  bool has_prev = false;
  int covered = 0;
  for (double t = 9.0; t <= 17.0; t += 1.0 / kFps) {
    const AlongWith* with = AlongAt(along, t * kFps);
    if (!with) {
      has_prev = false;
      continue;
    }
    ++covered;
    const VehiclePlace now = PlaceAlong(*with, t * kFps, kFps);
    if (has_prev) {
      CHECK(std::hypot(now.across - prev.across, now.along - prev.along, now.up - prev.up) <= 0.15f);
    }
    prev = now;
    has_prev = true;
  }
  CHECK(covered >= 450);   // >93% of the 480-frame moving aisle walk covered continuously
}

// The same walk in a scene of the game, which has them and the bus at one moment: they are put where they walked, not a tick farther on.
void TestInASceneNobodyIsLate() {
  const double seconds = 30;
  const Way way = [](double t) {   // it never stands, so nothing else tells
    Pose pose;
    pose.ground[2] = static_cast<float>(-20 * t);
    return pose;
  };
  Item bus = Car(1, way, seconds);
  bus.kit = "Vehicles/Vans & Buses/bus2_dmg/Bus (Damaged)";
  const auto aisle = [](double t) {
    const float u = static_cast<float>(std::clamp((t - 8.0) / 10.0, 0.0, 1.0));
    return VehiclePlace{-0.90f * u, -2.0f + 4.0f * u, 0.20f, 0.8f * u};
  };
  const auto worst = [&](double late, double varies, bool scene) {
    Set set = With({bus, Someone(2, OnIt(way, aisle, seconds, late, varies))});
    for (double t = 0; scene && t <= seconds; t += 1.0 / 30) set.shot.scene_clock.push_back({t, 0.0});
    const std::vector<AlongWith> along = set.Along(2);
    double most = 0;
    int covered = 0;
    for (double t = 9.5; t <= 16.5; t += 1.0 / kFps) {
      const AlongWith* with = AlongAt(along, t * kFps);
      if (!with) continue;
      ++covered;
      most = std::max(most, std::fabs(static_cast<double>(PlaceAlong(*with, t * kFps, kFps).along) - aisle(t).along));
    }
    CHECK(covered > 380);
    return most;
  };
  CHECK(worst(0, 0, true) < 0.02);           // 0.8 m as if they were late, or held in one place and then in the next
  CHECK(worst(0.04, 0.017, false) < 2);      // in play they are late, and held so
}

}  // namespace

int main() {
  TestInASceneNobodyIsLate();
  TestWhoIsInTheBootStaysInIt();
  TestATickMoreOrLess();
  TestWhoIsNotLate();
  TestAtOneSpeed();
  TestOnlyWhileTheyAreInIt();
  TestARunnerIsFree();
  TestASeatGoesBefore();
  TestTheRightCar();
  TestACutTakesThemOffAtOnce();
  TestNoTickPutsThemRound();
  TestTheyMoveOverALittle();
  TestWhatIsReckonedAgain();
  TestBusCabinSawtoothAndFragmentedWalks();
  TestBusCabinMovingActor();
  return test::Finish("goes_along_tests");
}
