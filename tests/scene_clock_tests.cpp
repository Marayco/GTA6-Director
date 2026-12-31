// The clock of the game's own scenes (core/scene_clock.h): the rows of a recorded scene get the time the scene gave them, all
// of one tick the same, and what was recorded in play stays as it was.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/drive_plan.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/scene_clock.h"
#include "core/trim.h"

namespace {

using namespace gta6d;

constexpr int kFps = 60;

double Jitter(int i) { return std::fmod(static_cast<double>(i) * 0.6180339887, 1.0); }   // even over 0 to 1, always the same

struct Tick {
  double stamped = 0, is = 0;
};
// A recording's ticks: 21 to 55 ms apart. In a scene (`from` until `until`) everything is where it was at a whole step.
std::vector<Tick> Ticks(double seconds, double from, double until) {
  std::vector<Tick> ticks;
  double at = 0;
  for (int i = 0; at < seconds; ++i) {
    const double is = at >= from && at < until ? std::floor(at / kSceneStep) * kSceneStep : at;
    ticks.push_back({at, is});
    at += 0.021 + (i % 7 == 3 ? 0.034 : 0.012) * Jitter(i);
  }
  return ticks;
}
// How a bus goes: round a wide bend, faster and slower.
void BusAt(double t, double* x, double* z, double* heading) {
  const double s = 21 * t + 3 * std::sin(t * 0.7), r = 160;
  *x = r * std::cos(s / r), *z = r * std::sin(s / r);
  *heading = std::remainder(-s / r - 3.14159265358979, 6.28318530717959);
}
double PlaceIn(double t, double cut) { return t >= cut ? 300.0 : 0.0; }

Shot Recorded(const std::vector<Tick>& ticks, double cut) {
  Shot shot;
  shot.length = static_cast<int>(ticks.back().stamped * kFps) + 1;
  Item bus, other, rider, camera;
  bus.id = 1, other.id = 2, rider.id = 3, camera.id = 4;
  bus.kind = other.kind = ItemKind::Vehicle;
  bus.kit = other.kit = "blista";
  rider.kind = ItemKind::Actor;
  rider.kit = "a";
  camera.kind = ItemKind::Camera;
  Drive a, b;
  Walk walk;
  a.name = b.name = walk.name = "Recording 1";
  b.start = 31;   // a passing one, whose take begins on a whole frame: beside its first tick
  std::vector<PlayedView> seen;
  double first = -1;
  for (const Tick& tick : ticks) {
    double x, z, h;
    BusAt(tick.is, &x, &z, &h);
    const double aside = PlaceIn(tick.is, cut);
    BodyKey key;
    key.seconds = static_cast<float>(tick.stamped);
    key.place = {static_cast<float>(x + aside), 5, static_cast<float>(z)};
    key.heading = static_cast<float>(h);
    a.take.push_back(key);
    BodyKey man = key;
    man.place = {static_cast<float>(x + aside + 1), 6, static_cast<float>(z + 1)};
    walk.take.push_back(man);
    PlayedView view;
    view.frame = tick.stamped * kFps;
    view.position[0] = static_cast<float>(x + aside + 2), view.position[1] = 7, view.position[2] = static_cast<float>(z + 1);
    seen.push_back(view);
    if (tick.stamped >= 0.51) {
      if (first < 0) first = tick.stamped;
      BodyKey passing;
      passing.seconds = static_cast<float>(tick.stamped - first);
      passing.place = {static_cast<float>(-14.0 * tick.is), 5, static_cast<float>(400 + 3 * std::sin(tick.is))};
      b.take.push_back(passing);
    }
  }
  bus.drives = {a}, other.drives = {b}, rider.walks = {walk};
  camera.played = seen;
  shot.items = {bus, other, rider, camera};
  return shot;
}

// The most the speed of a drive's step changes by from one 60th to the next, but for the worst one in ten.
double Jolt(const Shot& shot, size_t item, double from, double until) {
  const DriveTracks tracks = BakeDrives({shot.items[item]}, kFps, DriveWorld{});
  const DriveTrack& track = *tracks.by_item.at(shot.items[item].id);
  std::vector<double> jolts;
  double was = -1;
  for (double t = from; t < until; t += 1.0 / 60) {
    const DriveStep step = StepAlong(track, (t + 1.0 / 60) * kFps, 1.0, 1.0 / 60, kFps);
    const double v = std::hypot(step.velocity[0], step.velocity[1], step.velocity[2]);
    if (was >= 0) jolts.push_back(std::fabs(v - was));
    was = v;
  }
  std::sort(jolts.begin(), jolts.end());
  return jolts[jolts.size() * 9 / 10];
}

void ASceneGoesEvenly() {
  const std::vector<Tick> ticks = Ticks(12, 0, 100);
  Shot shot = Recorded(ticks, 5.0);
  const Shot before = shot;
  // Dense-take longitudinal smoothing dampens part of the un-mended jolt, so the raw fixture stays well above 0.35 before mending drops it below 0.15.
  CHECK(Jolt(before, 0, 1, 11) > 0.35);
  CHECK(MendTheScenesClock(&shot, kFps));
  CHECK(Jolt(shot, 0, 1, 11) < 0.15);
  CHECK(Jolt(shot, 1, 1, 11) < 0.15);
  // All of a tick by the same: the camera and the rider have the very second of the bus.
  const auto& bus = shot.items[0].drives[0].take;
  const auto& man = shot.items[2].walks[0].take;
  bool same = bus.size() == man.size() && bus.size() == shot.items[3].played.size();
  CHECK(same);
  for (size_t i = 0; same && i < bus.size(); ++i) {   // a take counts from its first row, which is at 0 whatever it was
    same = std::fabs(bus[i].seconds - man[i].seconds) < 1e-5 && std::fabs(bus[i].seconds - shot.items[3].played[i].frame / kFps) < (i == 0 ? kSceneStep : 1e-4);
    CHECK(i == 0 || bus[i].seconds > bus[i - 1].seconds);
    CHECK(std::fabs(bus[i].seconds - ticks[i].stamped) < 0.02);
    CHECK(bus[i].place == before.items[0].drives[0].take[i].place);
  }
  CHECK(same);
  CHECK(bus.front().seconds == 0);
  // A body's own track goes on by the seconds it was stamped with.
  for (size_t i = 5; i + 5 < bus.size(); ++i) {
    CHECK(std::fabs(StampedThen(shot.scene_clock, bus[i].seconds) - ticks[i].stamped) < 1e-4);
    CHECK(std::fabs(WhenItWas(shot.scene_clock, ticks[i].stamped) - bus[i].seconds) < 1e-4);
  }
  // It is done once.
  const Shot once = shot;
  CHECK(!MendTheScenesClock(&shot, kFps));
  CHECK(shot.items[0].drives[0].take[40].seconds == once.items[0].drives[0].take[40].seconds);
}

void WhatIsPlayedStays() {
  Shot shot = Recorded(Ticks(12, 100, 101), 100);
  const Shot before = shot;
  CHECK(!MendTheScenesClock(&shot, kFps) && shot.scene_clock.empty());
  for (size_t i = 0; i < before.items[0].drives[0].take.size(); ++i) CHECK(shot.items[0].drives[0].take[i].seconds == before.items[0].drives[0].take[i].seconds);
}

// A scene from second 4 to 8, and the bus drives on: only the scene's rows are moved.
void OnlyTheSceneOfADrive() {
  const std::vector<Tick> ticks = Ticks(14, 4, 8);
  Shot shot = Recorded(ticks, 100);
  const Shot before = shot;
  CHECK(Jolt(before, 0, 4.5, 7.5) > 0.35);
  CHECK(MendTheScenesClock(&shot, kFps));
  CHECK(Jolt(shot, 0, 4.5, 7.5) < 0.2);
  for (size_t i = 0; i < ticks.size(); ++i) {
    const double moved = std::fabs(shot.items[0].drives[0].take[i].seconds - ticks[i].stamped);
    CHECK(moved < 0.02);
    if (ticks[i].stamped < 3.0 || ticks[i].stamped > 9.0) CHECK(moved < 1e-5);
  }
}

void AFilmKeepsItsClock() {
  Film film;
  film.fps = kFps;
  film.shots = {Recorded(Ticks(12, 0, 100), 5.0)};
  CHECK(MendTheScenesClock(&film.shots[0], kFps));
  Film again;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &again, &error));
  CHECK(again.shots.size() == 1 && again.shots[0].scene_clock.size() == film.shots[0].scene_clock.size());
  for (size_t i = 0; i < std::min(again.shots[0].scene_clock.size(), film.shots[0].scene_clock.size()); ++i) {
    CHECK(std::fabs(again.shots[0].scene_clock[i].is() - film.shots[0].scene_clock[i].is()) < 1e-6);
  }
  CHECK(std::fabs(again.shots[0].items[0].drives[0].take[99].seconds - film.shots[0].items[0].drives[0].take[99].seconds) < 1e-5);
  // A film from before it is mended as it is opened.
  Film old = film;
  old.shots = {Recorded(Ticks(12, 0, 100), 5.0)};
  CHECK(FilmFromText(FilmToText(old), &again, &error) && !again.shots[0].scene_clock.empty());
}

void ACutFilmCountsFromItsFirst() {
  Shot shot = Recorded(Ticks(12, 0, 100), 5.0);
  CHECK(MendTheScenesClock(&shot, kFps));
  std::vector<ClockTick> clock = shot.scene_clock;
  ShiftTheScenesClock(&clock, 3.0, 9.0);
  CHECK(!clock.empty() && clock.size() < shot.scene_clock.size());
  for (double t = 0; t < 6; t += 0.01) CHECK(std::fabs(StampedThen(clock, t) - (StampedThen(shot.scene_clock, t + 3) - 3)) < 1e-6);
  ShiftTheScenesClock(&clock, 100, 200);
  CHECK(clock.empty());
  CHECK(StampedThen({}, 4.25) == 4.25 && WhenItWas({}, 4.25) == 4.25);
}

void ATakeBesideTheTicks() {
  const std::vector<double> ticks = {0, 0.03, 0.055, 0.09, 0.12, 0.17, 0.2};
  std::vector<double> late;
  for (const double tick : ticks) late.push_back(tick + 0.0052);
  CHECK(std::fabs(LaterThanTheTicks(ticks, late) - 0.0052) < 1e-9);
  CHECK(LaterThanTheTicks(ticks, ticks) == 0);
  CHECK(LaterThanTheTicks(ticks, {0.01, 0.041, 0.071, 0.1, 0.14, 0.18}) == 0);   // of other ticks
  CHECK(LaterThanTheTicks({}, late) == 0 && LaterThanTheTicks(ticks, {0.005}) == 0);
}

}  // namespace

int main() {
  ASceneGoesEvenly();
  WhatIsPlayedStays();
  OnlyTheSceneOfADrive();
  AFilmKeepsItsClock();
  ACutFilmCountsFromItsFirst();
  ATakeBesideTheTicks();
  return test::Finish("scene_clock_tests");
}
