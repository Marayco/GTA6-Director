// A vehicle followed by its whole attitude (core/whole_turn.h), its rotors' speed (core/rotor_track.h) and how many wheels
// a sample takes (core/wheel_sample.h).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/drive_plan.h"
#include "core/rotor_track.h"
#include "core/wheel_sample.h"
#include "core/whole_turn.h"

using namespace gta6d;

namespace {

float Length(const float v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
float Between(const float a[3], const float b[3]) {
  float turned[3];
  TurnBetween(a, b, turned);
  return Length(turned);
}

void TestATurnIsTheGamesRiseLeanAndHeading() {
  for (const float rise : {-1.4f, -0.3f, 0.0f, 0.7f, 1.4f}) {
    for (const float lean : {-2.5f, -0.4f, 0.0f, 0.9f}) {
      for (const float heading : {-3.0f, -1.0f, 0.0f, 2.2f}) {
        const float turn[3] = {rise, lean, heading};
        float back[3];
        TurnOfQuat(TurnQuatOf(turn), back);
        for (int i = 0; i < 3; ++i) CHECK(std::fabs(back[i] - turn[i]) < 2e-3f);
      }
    }
  }
  // One axis alone turns about that axis of the game's world.
  const float flat[3] = {0, 0, 0}, up[3] = {0.2f, 0, 0}, leaning[3] = {0, 0.2f, 0}, round[3] = {0, 0, 0.2f};
  float turned[3];
  TurnBetween(flat, up, turned);
  CHECK(std::fabs(turned[0] - 0.2f) < 1e-5f && std::fabs(turned[1]) < 1e-6f && std::fabs(turned[2]) < 1e-6f);
  TurnBetween(flat, leaning, turned);
  CHECK(std::fabs(turned[1] - 0.2f) < 1e-5f);
  TurnBetween(flat, round, turned);
  CHECK(std::fabs(turned[2] - 0.2f) < 1e-5f);
  // Facing another way the rise is about the vehicle's own side, as DriveTell has it.
  const float faces[3] = {0, 0, 1.0f}, rises[3] = {0.1f, 0, 1.0f};
  TurnBetween(faces, rises, turned);
  const float at[3] = {0, 0, 0}, still[3] = {0, 0, 0};
  const DriveTold told = DriveTell(at, faces, at, rises, still, 0);
  for (int i = 0; i < 3; ++i) CHECK(std::fabs(told.spin[i] - kDriveTurnPull * turned[i]) < 1e-5f);
}

void TestASpinMakesTheTurnItWasReadFrom() {
  const float from[3] = {1.2f, 0.1f, -0.5f}, to[3] = {1.3f, -0.4f, 0.1f};
  float turned[3], turn[3] = {from[0], from[1], from[2]};
  TurnBetween(from, to, turned);
  float spin[3];
  for (int i = 0; i < 3; ++i) spin[i] = turned[i] * 30.0f;
  TurnOn(turn, spin, 1.0f / 30.0f);
  CHECK(Between(turn, to) < 1e-3f);
}

// A bike on its back wheel that wobbles: seconds, x y z, rise lean heading.
struct Pose {
  float place[3];
  float turn[3];
};
Pose Wheelie(float t) {
  const float up = std::min(1.25f, std::max(0.0f, (t - 0.5f) * 1.5f));
  return {{0, 0, -20.0f * t}, {up, 0.25f * std::sin(5 * t), 0.4f * std::sin(3 * t)}};
}

// One that rolls from side to side with its nose this far up or down.
struct Rolling {
  float nose;
  Pose operator()(float t) const { return {{0, 0, -30.0f * t}, {nose, 0.7f * std::sin(2 * t), 0}}; }
};

struct Followed {
  float off_mean = 0, off_most = 0;   // radians, with the nose over `above`
  int puts = 0, pushed = 0, ticks = 0;
};
// A body no ground touches, told each tick what TakeAlong tells it. `slips`: radians a second of its turn about the upright
// that it does not make.
template <typename PoseAt>
Followed Follow(PoseAt at, float seconds, int fps, bool whole, float above = 0.6f, float slips = 0) {
  Followed out;
  const float dt = 1.0f / fps;
  Pose now = at(0);
  DriveLoss loss;
  for (int i = 0; (i + 1) * dt < seconds; ++i) {
    const Pose from = at(i * dt), to = at((i + 1) * dt);
    float velocity[3], turning[3];
    for (int k = 0; k < 3; ++k) velocity[k] = (to.place[k] - from.place[k]) / dt;
    TurnBetween(from.turn, to.turn, turning);
    for (float& v : turning) v /= dt;
    if (i) loss.Learn(now.place, now.turn[2], dt, whole ? now.turn : nullptr);
    float off[3];
    TurnBetween(now.turn, from.turn, off);
    const bool steep = whole && std::fabs(from.turn[0]) > kRearedUp;
    const float turned = whole ? off[2] : std::remainder(from.turn[2] - now.turn[2], 6.2831853f);
    if (from.turn[0] > above) {
      ++out.ticks;
      out.off_mean += Length(off);
      out.off_most = std::max(out.off_most, Length(off));
      const float side = whole ? SidewaysSpeed(velocity, from.turn)
                               : velocity[0] * std::cos(from.turn[2]) - velocity[2] * std::sin(from.turn[2]);
      if (std::fabs(side) > 2.0f && (!whole || from.turn[0] < kRearedUp)) ++out.pushed;
    }
    if (DriveShownOff(0, turned, false)) {
      if (from.turn[0] > above) ++out.puts;
      now.turn[2] = from.turn[2];
      if (steep) std::copy_n(from.turn, 3, now.turn);
      loss.Put();
    }
    DriveTold told = whole ? DriveTellWhole(now.place, now.turn, from.place, from.turn, velocity, turning, false)
                           : DriveTell(now.place, now.turn, from.place, from.turn, velocity,
                                       std::remainder(to.turn[2] - from.turn[2], 6.2831853f) / dt);
    loss.AddTo(&told, now.turn[2]);
    loss.Told(told, now.place, now.turn[2], whole ? now.turn : nullptr);
    told.spin[2] -= std::copysign(std::min(std::fabs(told.spin[2]), slips), told.spin[2]);
    for (int k = 0; k < 3; ++k) now.place[k] += told.velocity[k] * dt;
    TurnOn(now.turn, told.spin, dt);
  }
  if (out.ticks) out.off_mean /= out.ticks;
  return out;
}

void TestAWheelieIsFollowedByItsWholeAttitude() {
  for (const int fps : {30, 60, 120}) {
    const Followed parts = Follow(Wheelie, 5, fps, false), whole = Follow(Wheelie, 5, fps, true);
    CHECK(whole.ticks > 50);
    // By its three angles it lags degrees behind, for nothing tells it how fast it rises and leans.
    CHECK(parts.off_mean > 0.06f);
    CHECK(whole.off_mean < 0.01f && whole.off_most < 0.03f);
    CHECK(whole.puts == 0 && whole.pushed == 0);
    // By its heading it slides sideways when it only wobbles.
    CHECK(parts.pushed > whole.ticks / 4);
  }
}

// With the nose a little up or down a roll is a change of the heading too, and no turn about the upright that was lost.
void TestARollWithTheNoseUpOrDownIsFollowed() {
  for (const float nose : {-0.35f, -0.33f, -0.2f, -0.1f, 0.1f, 0.2f, 0.33f, 0.35f}) {
    for (const int fps : {30, 60, 120, 400}) {
      const Followed whole = Follow(Rolling{nose}, 10, fps, true, -2);
      CHECK(whole.ticks > 9 * fps && whole.puts == 0);
      CHECK(whole.off_mean < 1e-3f && whole.off_most < 2e-3f);
    }
  }
}

// What it does not make of that turn is still learnt, with the nose far up as well.
void TestWhatAWholeTurnLosesIsMadeGood() {
  const auto round = [](float nose) { return [nose](float t) { return Pose{{0, 0, 0}, {nose, 0.3f, std::remainder(0.5f * t, 6.2831853f)}}; }; };
  for (const float nose : {0.0f, 0.3f, 1.0f}) {
    const Followed slips = Follow(round(nose), 10, 60, true, -2, 0.28f);
    CHECK(slips.off_mean < 1e-3f && slips.puts == 0);
  }
}

// One that is thrown off its attitude comes back to it with its nose up as on the ground.
void TestOneThatIsOffComesBack() {
  const float there[3] = {1.2f, 0.2f, 1.0f}, place[3] = {0, 0, 0}, still[3] = {0, 0, 0};
  float turn[3] = {1.0f, 0.7f, 0.4f};
  const float was = Between(turn, there);
  for (int i = 0; i < 60; ++i) {
    const DriveTold told = DriveTellWhole(place, turn, place, there, still, still, false);
    TurnOn(turn, told.spin, 1.0f / 60);
  }
  CHECK(was > 0.2f && Between(turn, there) < 0.01f * was + 1e-3f);
}

void TestAFlightIsHeldToItsHeight() {
  const float at[3] = {0, 9, 0}, from[3] = {0, 10, 0}, flat[3] = {0, 0, 0}, still[3] = {0, 0, 0};
  CHECK(DriveTellWhole(at, flat, from, flat, still, still, true).velocity[1] == kDrivePullFar);
  CHECK(DriveTellWhole(at, flat, from, flat, still, still, false).velocity[1] == kDrivePullUp);
}

void TestTheSideIsTheVehiclesOwn() {
  const float ahead[3] = {0, 0, -20}, right[3] = {3, 0, 0};
  const float flat[3] = {0, 0, 0}, reared[3] = {1.2f, 0, 0}, turned[3] = {0, 0, 0.5f};
  CHECK(std::fabs(SidewaysSpeed(ahead, flat)) < 1e-4f && std::fabs(SidewaysSpeed(right, flat) - 3) < 1e-4f);
  CHECK(std::fabs(SidewaysSpeed(ahead, reared)) < 1e-4f);
  CHECK(std::fabs(SidewaysSpeed(ahead, turned) - 20 * std::sin(0.5f)) < 1e-3f);   // on the ground as by the heading
}

void TestAStepTellsTheWholeTurn() {
  DriveTrack track;
  for (int i = 0; i < 60; ++i) {
    const Pose pose = Wheelie(1.0f + i / 60.0f);
    VehiclePose one;
    std::copy_n(pose.place, 3, one.position);
    one.pitch = pose.turn[0];
    one.bank = pose.turn[1];
    one.heading = pose.turn[2];
    track.poses.push_back(one);
  }
  const DriveStep step = StepAlong(track, 20, 1, 1.0 / 60, 60);
  float turn[3] = {step.from.pitch, step.from.bank, step.from.heading};
  const float to[3] = {step.to.pitch, step.to.bank, step.to.heading};
  TurnOn(turn, step.turning, 1.0f / 60);
  CHECK(Between(turn, to) < 1e-3f);
}

void TestTwoWheelsAreSampledAsFourAre() {
  CHECK(!WheelsFit(0) && !WheelsFit(-1) && !WheelsFit(5) && !WheelsFit(6));
  CHECK(WheelsFit(1) && WheelsFit(2) && WheelsFit(3) && WheelsFit(4));
}

void TestARotorIsKeptByTheRunsOfItsSpeed() {
  std::vector<RotorKey> keys;
  for (int i = 0; i <= 100; ++i) AddRotorKey(&keys, i * 0.1f, i < 30 ? 0.2f : i < 40 ? 0.2f + (i - 30) * 0.08f : 1.0f);
  AddRotorKey(&keys, 10.5f, -1);     // not read
  AddRotorKey(&keys, 5.0f, 0.5f);    // late
  CHECK(keys.size() < 16);
  CHECK(std::fabs(RotorAt(keys, 1.5f) - 0.2f) < 0.011f && std::fabs(RotorAt(keys, 3.5f) - 0.6f) < 0.05f && RotorAt(keys, 7) == 1.0f);
  CHECK(RotorAt(keys, 11) == -1 && RotorAt({}, 1) == -1);
}

void TestAFlightTurnsItsRotors() {
  DriveTrack track;
  track.fps = 60;
  track.poses.resize(601);
  track.moves_from = 60;
  track.flies = true;
  CHECK(track.RotorSpeed(30) == -1);   // parked
  CHECK(track.RotorSpeed(60) == 1 && track.RotorSpeed(300) == 1 && track.RotorSpeed(5000) == 1);
  track.rotors = {{2, 0.3f}, {4, 1.0f}};
  CHECK(track.RotorSpeed(90) == 0.3f && std::fabs(track.RotorSpeed(180) - 0.65f) < 1e-5f && track.RotorSpeed(5000) == 1);
  track.touchdown = 400;
  CHECK(track.RotorSpeed(400) == -1 && track.RotorSpeed(399) == 1);
  track.flies = false;
  CHECK(track.RotorSpeed(300) == -1);
}

// `file`: lines of seconds, x y z, rise lean heading, of a recording kept elsewhere. Said, not judged.
void Tell(const char* file) {
  std::vector<std::pair<float, Pose>> keys;
  std::ifstream in(file);
  float t;
  Pose p;
  while (in >> t >> p.place[0] >> p.place[1] >> p.place[2] >> p.turn[0] >> p.turn[1] >> p.turn[2]) keys.push_back({t, p});
  if (keys.size() < 2) return;
  const auto at = [&](float time) {
    size_t i = 1;
    while (i + 1 < keys.size() && keys[i].first < time) ++i;
    const auto& a = keys[i - 1];
    const auto& b = keys[i];
    const float f = std::clamp((time - a.first) / (b.first - a.first), 0.0f, 1.0f);
    Pose out;
    for (int k = 0; k < 3; ++k) {
      out.place[k] = a.second.place[k] + (b.second.place[k] - a.second.place[k]) * f;
      out.turn[k] = a.second.turn[k] + std::remainder(b.second.turn[k] - a.second.turn[k], 6.2831853f) * f;
    }
    return out;
  };
  for (const int fps : {30, 60, 120}) {
    for (const bool whole : {false, true}) {
      const Followed f = Follow(at, keys.back().first, fps, whole);
      std::printf("%3d fps %s: off %.4f rad (most %.4f), put %d and pushed %d of %d ticks\n", fps, whole ? "whole" : "parts",
                  f.off_mean, f.off_most, f.puts, f.pushed, f.ticks);
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc > 1) Tell(argv[1]);
  TestATurnIsTheGamesRiseLeanAndHeading();
  TestASpinMakesTheTurnItWasReadFrom();
  TestAWheelieIsFollowedByItsWholeAttitude();
  TestARollWithTheNoseUpOrDownIsFollowed();
  TestWhatAWholeTurnLosesIsMadeGood();
  TestOneThatIsOffComesBack();
  TestAFlightIsHeldToItsHeight();
  TestTheSideIsTheVehiclesOwn();
  TestAStepTellsTheWholeTurn();
  TestTwoWheelsAreSampledAsFourAre();
  TestARotorIsKeptByTheRunsOfItsSpeed();
  TestAFlightTurnsItsRotors();
  return test::Finish("whole_turn_tests");
}
