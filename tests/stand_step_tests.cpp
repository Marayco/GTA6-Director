#include "core/stand_step.h"
#include "core/drive_hold.h"
#include "core/exact_step.h"
#include "core/fall_motion.h"
#include "core/vehicle_fall.h"
#include "core/wreck_motion.h"

#include <cmath>

#include "check.h"

using namespace gta6d;

namespace {

// Fails if a frame of a standing world is taken for a step, or a step of a video of many samples for a standing one.
void AStandIsNoStep() {
  for (const double stands : {0.0, 1e-6, 1e-4, 2e-4, static_cast<double>(1e-4f), static_cast<double>(1e-6f)}) CHECK(!WorldWentOn(stands));
  for (const double step : {1.0 / 24, 1.0 / 60, 1.0 / 60 / 32, 0.5 / 60 / 32, 1.0 / 3000, 0.001, 2e-5}) CHECK(WorldWentOn(step));
  CHECK(!WorldWentOn(NAN) && !WorldWentOn(-1));
}

// Fails if what touches gets no time to come apart after the world has run, or if a film that is paused for long goes on.
void ALongPauseHardlyMoves() {
  StandStep stand;
  CHECK(stand.Next(1.0 / 30, true) == kStandStep);
  double moved = 0;
  float step = kStandStep;
  int first = 0;
  for (int i = 0; i < 30 * 600; ++i) {   // ten minutes of it
    moved += step;
    step = stand.Next(step, false);
    if (step == kStandStep) ++first;
  }
  CHECK(first > 30 * 10 && step == kCreepStep);
  CHECK(moved < StandStep::kMost + 0.02);
  CHECK(std::fabs(stand.crept() - moved) < 1e-9);
  // A scrub lets it run a moment, in frames told one tick earlier.
  CHECK(stand.Next(1.0 / 30, false) == kStandStep);
  CHECK(std::fabs(stand.crept() - moved) < 1e-9);
}

// Fails if the lens told anew (some frames of a millisecond) begins a new stand: a paused film would go on with each change.
void TheLensBeginsNoStand() {
  StandStep stand;
  stand.Next(1.0 / 30, true);
  while (stand.Next(kStandStep, false) == kStandStep) {}
  for (int i = 0; i < 10; ++i) CHECK(stand.Next(0.001, false) == kCreepStep);
  CHECK(stand.Next(kCreepStep, false, true) == kCreepStep);
  // Told only to creep, it does from the start.
  CHECK(stand.Next(1.0 / 30, true, true) == kCreepStep);
}

// Fails if a still waits for what has long come apart, or takes its first view of what has not.
void WhatTouchesComesApartOnce() {
  StandStep stand;
  CHECK(stand.ApartIn() == StandStep::kApartFrames);
  for (int i = 1; i <= 40; ++i) stand.Next(static_cast<double>(kStandStep), false);
  CHECK(stand.ApartIn() == StandStep::kApartFrames - 40);
  for (int i = 0; i < 20; ++i) stand.Next(static_cast<double>(kStandStep), false);
  CHECK(stand.ApartIn() == 0);
  while (stand.Next(kStandStep, false) == kStandStep) {}
  CHECK(stand.ApartIn() == 0);
  stand.Next(1.0 / 30, true);   // the world ran again
  CHECK(stand.ApartIn() == StandStep::kApartFrames);
}

// Fails if a wreck keeps what a standing frame made of it.
void AWreckStands() {
  WreckMotion wreck;
  wreck.Begin();
  Motion slow, fast;
  slow.velocity[0] = 3;
  fast.velocity[1] = 140;
  CHECK(!wreck.Tick(1.0 / 60, slow));
  CHECK(wreck.Tick(static_cast<double>(kStandStep), fast) && wreck.kept().velocity[0] == 3 && wreck.kept().velocity[1] == 0);
  CHECK(wreck.Tick(static_cast<double>(kCreepStep), fast) && wreck.kept().velocity[1] == 0);
}

// A film at a tenth of its speed, 240 pictures a second: its steps are as long as one to four of the frames the world stands
// in. Fails if one of the four that ask takes such a step for a stand, or a stand for a step.
void AStepIsKnownHoweverShort() {
  Motion slow, fast, fell;
  slow.velocity[0] = 3;
  fast.velocity[1] = 140;
  fell.velocity[1] = -0.5f;
  for (int frames = 1; frames <= 4; ++frames) {
    const double seconds = frames * static_cast<double>(kStandStep);
    const WorldRan stands(seconds), step(seconds, true);
    CHECK(!WorldWentOn(stands) && WorldWentOn(step));

    WreckMotion wreck;
    wreck.Begin(slow);
    CHECK(wreck.Tick(stands, fast) && wreck.kept().velocity[0] == 3 && wreck.kept().velocity[1] == 0);
    CHECK(!wreck.Tick(step, fell) && wreck.kept().velocity[1] == -0.5f);

    FallMotion fall;
    fall.Begin(0, slow.velocity);
    CHECK(fall.Tick(stands, fast.velocity) && fall.velocity()[0] == 3 && fall.velocity()[1] == 0);
    CHECK(!fall.Tick(step, fell.velocity) && fall.velocity()[1] == -0.5f);

    VehicleFall lands;
    lands.Begin(1);
    for (int i = 0; i < 100; ++i) lands.Tick(stands, 0.9f);
    CHECK(!lands.fell() && lands.seconds() == 0);
    lands.Tick(step, 0.9f);
    CHECK(lands.fell() && lands.seconds() > 0);

    // One that stands against a wall: its tyres are learnt from in steps alone.
    const float at[3] = {};
    DriveTold told, more;
    told.velocity[2] = -8;
    DriveLoss loss;
    for (int i = 0; i < 200; ++i) {
      loss.Told(told, at, 0);
      loss.Learn(at, 0, stands);
    }
    loss.AddTo(&more, 0);
    CHECK(more.velocity[2] == 0);
    for (int i = 0; i < 200; ++i) {
      loss.Told(told, at, 0);
      loss.Learn(at, 0, step);
    }
    loss.AddTo(&more, 0);
    CHECK(more.velocity[2] < -1);
  }
  CHECK(!WorldWentOn(WorldRan(0, true)) && !WorldWentOn(WorldRan(NAN, true)));   // the game counted no time in it
}

// A step as short as a standing frame, and its own frame had no tick of the director's: the tick comes a standing frame later.
// Fails if a wreck is given back how it moved before the step.
void AStepWithoutATickCounts() {
  FloorTold floor;
  WreckMotion wreck;
  Motion had, blown;
  blown.velocity[1] = 9;
  wreck.Begin(had);
  CHECK(!wreck.Tick(static_cast<double>(kStandStep), had));
  floor.Tell(5);
  CHECK(floor.TakeBack(6));    // another script's call
  CHECK(!floor.TakeBack(7));   // and here the director has its tick
  CHECK(!wreck.Tick(WorldRan(2 * static_cast<double>(kStandStep), floor.Made()), blown) && wreck.kept().velocity[1] == 9);
  CHECK(wreck.Tick(WorldRan(static_cast<double>(kStandStep), floor.Made()), had) && wreck.kept().velocity[1] == 9);
}

// The physics rest while the world stands: in a tick after a standing frame a wreck, and somebody who falls, are as the step before it
// or the one frame let through left them, seen late. Fails if they are given back how they went before.
void WhatRestsIsLeftAsItIs() {
  Motion had, blown;
  had.velocity[0] = 3;
  blown.velocity[1] = 9;
  for (const float stands : {kCreepStep, kStandStep}) {
    const WorldRan stood(static_cast<double>(stands), false, true), step(1.0 / 30, true, true);
    WreckMotion wreck;
    wreck.Begin(had);
    CHECK(!wreck.Tick(stood, had) && wreck.put() == 0);
    // Said, for the log, with what it had before that, and kept: the plugin gives nothing back.
    CHECK(wreck.Tick(stood, blown) && wreck.kept().velocity[1] == 9 && wreck.kept().velocity[0] == 0);
    CHECK(wreck.before().velocity[0] == 3 && wreck.before().velocity[1] == 0);
    CHECK(wreck.put() == 1 && wreck.worst() == 9);
    CHECK(!wreck.Tick(stood, blown));
    Motion thrown;
    thrown.velocity[1] = 60;   // more than a step after a stand may leave it otherwise
    CHECK(!wreck.Tick(step, thrown) && wreck.kept().velocity[1] == 60);

    FallMotion fall;
    fall.Begin(0, had.velocity);
    CHECK(fall.Tick(stood, blown.velocity) && fall.velocity()[1] == 9);
    CHECK(!fall.Tick(stood, blown.velocity));
    // And where they do not rest it is as it was.
    const WorldRan runs(static_cast<double>(stands));
    CHECK(wreck.Tick(runs, had) && wreck.kept().velocity[1] == 60 && fall.Tick(runs, had.velocity) && fall.velocity()[1] == 9);
    CHECK(wreck.before().velocity[1] == 60 && wreck.before().velocity[0] == 0);   // what it goes on with
  }
}

// Fails if a few creeping frames with a longer one among them, which nobody looked at in between, are taken for a step.
void AFrameLetThroughIsNoStep() {
  const double creeps = static_cast<double>(kCreepStep), stands = static_cast<double>(kStandStep);
  for (int with = 0; with <= 3; ++with) CHECK(!WorldWentOn(stands + with * creeps));
  CHECK(!WorldWentOn(2 * stands + 2 * creeps) && !WorldWentOn(3 * stands + creeps));
  CHECK(WorldWentOn(WorldRan(stands + creeps, true)));   // told, it is one
  CHECK(WorldWentOn(stands + 2e-5) && WorldWentOn(stands - 1e-5));
}

// A vehicle on its drive goes on in the frames between a slow film's steps too, by what it was told. Fails if that is taken for
// more than it was told, and it is told less for it.
void NothingIsLearntFromAStand() {
  DriveLoss loss;
  DriveTold told, more;
  told.velocity[2] = -8;
  float at[3] = {};
  const auto goes = [&](const WorldRan& ran) {
    loss.Told(told, at, 0);
    at[2] += told.velocity[2] * static_cast<float>(ran.seconds);
    loss.Learn(at, 0, ran);
  };
  for (int i = 0; i < 60; ++i) {
    goes(WorldRan(0.0032, true));
    for (int k = 0; k < 8; ++k) goes(static_cast<double>(kStandStep));
  }
  loss.AddTo(&more, 0);
  CHECK(std::fabs(more.velocity[2]) < 0.05f);
}

// A bank's broken front comes in round the truck that stands in it: held from that tick on, for a second of the film.
void ATruckIsHeldWhileTheMapChangesRoundIt() {
  CHECK(!DrivePushedUp(0.08f, 0) && !DrivePushedUp(0.29f, 0) && DrivePushedUp(0.8f, 0));
  CHECK(!DrivePushedUp(0.8f, -9) && DrivePushedUp(1.3f, -9));   // a car that comes down from a jump, a frame late
  DriveClear clear;
  CHECK(!clear.Holds(36.0, 7, 1, false));   // what was shown before it was there is nothing to it
  CHECK(clear.Holds(37.0, 8, 1, false) && clear.Holds(37.0, 8, 1, false));   // the film stands while they load
  CHECK(clear.Holds(37.9, 8, 1, false) && !clear.Holds(38.1, 8, 1, false));
  CHECK(!clear.Holds(39.0, 9, 14, false) && clear.Holds(39.1, 9, 14, true));   // a fast one rolls on, until it is pushed
  CHECK(clear.Holds(41.0, 9, 14, false) && !clear.Holds(41.2, 9, 14, false));
  CHECK(clear.Holds(42.0, 10, 1, false) && !clear.Holds(12.0, 10, 1, false));   // the film was put somewhere else
}

// The frame a picture is taken from takes a vehicle on too: it is as near its drive there as it is while the world creeps.
void ACarIsPutBeforeTheFrameThatIsSeen() {
  CHECK(!DriveShownOff(0.004f, 0, true));
  CHECK(!DriveShownOff(0.002f, 0, true, 20 * kStandStep) && DriveShownOff(0.004f, 0, true, 20 * kStandStep));
  CHECK(!DriveShownOff(0.004f, 0, true, 50 * kCreepStep) && !DriveShownOff(0.004f, 0, false, 50 * kStandStep));
}

// A film that was played to its tenth second and stands there, as the director's ticks have it: a run is asked for after the tick's own frame was told, and one that
// goes on is not made longer.
struct Standing {
  HairAnew hair;
  int left = 0, frames = 0, anew = 0;   // frames still to run; the ones that ran, and in how many hair was put anew
  bool last = false;
  Standing() { hair.Tick(10, false); }
  void Tick(double moment, int asks = 0) {
    hair.Tick(moment, true);
    if (left == 0 && hair.Owes()) left = 1;
    const bool runs = left > 0;
    last = hair.Frame(runs);
    if (runs) --left, ++frames;
    if (last) ++anew;
    if (left == 0) left = asks;
  }
  void Rest(double moment, int ticks = 30) {
    for (int i = 0; i < ticks; ++i) Tick(moment);
  }
};

// Fails if hair is left as a jump has flung it, or is put on a body that is still on its way.
void HairHangsAfterAJump() {
  Standing film;
  film.Rest(10);
  CHECK(film.frames == 0);
  film.Tick(18, 5);   // 0.15 s for the new pose
  film.Tick(18);
  CHECK(film.frames == 1 && film.anew == 0);
  for (int i = 0; i < 4; ++i) {
    film.Tick(18);
    CHECK(film.last);
  }
  film.Rest(18);
  CHECK(film.frames == 5 && film.anew == 4);   // no frame more than without it
  film.Tick(18, 5);                            // a run for something else
  film.Rest(18);
  CHECK(film.anew == 4);
}

// Fails if a drag gets longer runs than it has, or its end none that hair hangs after.
void ADragIsAsQuick() {
  Standing film;
  film.Rest(10);
  double moment = 10;
  for (int i = 0; i < 60; ++i) film.Tick(moment += 0.5, 5);
  CHECK(film.anew == 0 && film.frames == 59);
  for (int left = 0; left < 5; ++left) {   // the last move falls into the end of a run
    Standing end;
    end.Rest(10);
    end.left = left;
    end.Tick(18);
    if (end.left == 0) end.left = left == 0 ? 5 : 0;
    end.Rest(18);
    CHECK(end.anew >= HairAnew::kLeast && end.frames <= 5);
  }
}

// Fails if hair loses its sway in a step by a frame, in a play, or for as long as the world runs on after a jump; or if a slow
// drag is taken for steps.
void HairKeepsItsSway() {
  constexpr double kFrame = 1.0 / 30;
  Standing film;
  film.Rest(10);
  double moment = 10;
  for (int i = 0; i < 20; ++i) {
    film.Tick(moment += kFrame, 5);
    film.Rest(moment);
  }
  CHECK(film.anew == 0 && film.frames == 100);
  for (int i = 0; i < 20; ++i) film.Tick(moment += kFrame, 5);
  film.Rest(moment);
  CHECK(film.anew >= HairAnew::kLeast);
  film.anew = 0;
  for (int i = 0; i < 90; ++i) {
    film.hair.Tick(moment += kFrame, false);
    CHECK(!film.hair.Frame(false));
  }
  film.Tick(moment, 5);
  film.Rest(moment);
  CHECK(film.anew == 0);
  film.Tick(moment + 5, 75);   // 2.5 s
  film.Rest(moment + 5, 90);
  CHECK(film.anew == HairAnew::kMost && !film.last);
}

// Fails if hair stays as somebody's own leap has flung it: in a step by a frame into a take that begins elsewhere, or with a body
// that comes once the film's jump is over and done with.
void HairHangsAfterALeapOfItsOwn() {
  constexpr double kFrame = 1.0 / 30;
  Standing film;
  film.Rest(10);
  film.Tick(10 + kFrame, 5);
  film.hair.Thrown();   // the bodies are put after the world was told its frame
  film.Tick(10 + kFrame);
  CHECK(film.frames == 1 && film.anew == 0);
  film.Rest(10 + kFrame);
  CHECK(film.frames == 5 && film.anew == 4);
  film.Tick(10 + 2 * kFrame, 5);   // and the step after it, in which nobody leaps
  film.Rest(10 + 2 * kFrame);
  CHECK(film.frames == 10 && film.anew == 4);

  Standing late;
  late.Rest(10);
  late.Tick(18, 30);   // something was made: the world runs for a second
  late.Rest(18, 40);
  CHECK(late.frames == 30 && late.anew == HairAnew::kMost && late.left == 0);
  late.Tick(18, 5);
  late.hair.Thrown();
  late.Rest(18);
  CHECK(late.frames == 35 && late.anew == 2 * HairAnew::kMost);

  Standing alone;   // thrown, and the world runs for nobody: hair is not worked out, and nothing is asked for
  alone.Rest(10);
  alone.hair.Thrown();
  alone.Rest(10);
  CHECK(alone.frames == 0 && !alone.hair.Due());

  Standing drag;   // the last move throws the body in the last frame of a run
  drag.Rest(10);
  drag.left = 2;
  drag.Tick(18);
  drag.hair.Thrown();
  drag.Rest(18);
  CHECK(drag.anew == HairAnew::kLeast && drag.frames <= 4);

  Standing plays;   // in a film that plays hair swings as it is
  plays.hair.Thrown();
  plays.hair.Tick(10 + kFrame, false);
  plays.Tick(10 + kFrame, 5);
  plays.Rest(10 + kFrame);
  CHECK(plays.frames == 5 && plays.anew == 0);
}

// In a film that runs the hair of who leapt is put anew in the frames after that, and nobody else's.
void OnlyWhoLeapt() {
  HairOfOne hair;
  constexpr double kFrame = 1.0 / 60;
  CHECK(!hair.Has(0) && !hair.Has(0x1000));
  hair.Thrown(0);
  CHECK(!hair.Has(0));
  hair.Thrown(0x1000);
  int frames = 0;
  while (hair.Has(0x1000) && frames < 100) {   // the frame after the tick they were put in, and so on
    ++frames;
    CHECK(!hair.Has(0x2000));
    hair.Tick(1e-4);   // the world stands between two pictures of a video: that is no frame of theirs
    hair.Tick(kFrame);
  }
  CHECK(frames == HairOfOne::kFrames && frames >= HairAnew::kLeast);
  // Two leaps one after the other: counted from the second one.
  hair.Thrown(0x1000);
  hair.Tick(kFrame);
  hair.Thrown(0x1000);
  hair.Tick(kFrame);
  hair.Tick(kFrame);
  CHECK(hair.Has(0x1000));
  hair.Tick(kFrame);
  CHECK(!hair.Has(0x1000));
  // More than there is room for: those that have a place keep it, and it is free again after.
  for (uintptr_t i = 1; i <= HairOfOne::kAtOnce + 5; ++i) hair.Thrown(i * 16);
  CHECK(hair.Has(16) && hair.Has(HairOfOne::kAtOnce * 16) && !hair.Has((HairOfOne::kAtOnce + 1) * 16));
  hair.Clear();
  hair.Thrown(0x3000);
  CHECK(hair.Has(0x3000) && !hair.Has(16));
}

}  // namespace

int main() {
  OnlyWhoLeapt();
  AStandIsNoStep();
  ALongPauseHardlyMoves();
  TheLensBeginsNoStand();
  WhatTouchesComesApartOnce();
  AWreckStands();
  AStepIsKnownHoweverShort();
  AStepWithoutATickCounts();
  WhatRestsIsLeftAsItIs();
  AFrameLetThroughIsNoStep();
  NothingIsLearntFromAStand();
  ATruckIsHeldWhileTheMapChangesRoundIt();
  ACarIsPutBeforeTheFrameThatIsSeen();
  HairHangsAfterAJump();
  ADragIsAsQuick();
  HairKeepsItsSway();
  HairHangsAfterALeapOfItsOwn();
  return test::Finish("stand_step_tests");
}
