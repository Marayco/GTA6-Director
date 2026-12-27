#include "core/stand_step.h"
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

}  // namespace

int main() {
  AStandIsNoStep();
  ALongPauseHardlyMoves();
  TheLensBeginsNoStand();
  WhatTouchesComesApartOnce();
  AWreckStands();
  return test::Finish("stand_step_tests");
}
