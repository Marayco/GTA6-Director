// When the game's physics rest while the film's world stands, and what is counted of it.

#include "core/physics_rest.h"

#include <cstdint>
#include <initializer_list>
#include <limits>

#include "check.h"
#include "core/stand_step.h"

using namespace gta6d;

namespace {

// Whether the frame after one in which it was told `next` rests, `step` seconds long.
bool Rests(FrameTold next, float step, bool allowed = true) {
  PhysicsRest rest;
  rest.Allow(allowed);
  rest.Tell(next, 7);
  return rest.Rests(rest.Of(8), step);
}

// Fails with a rule by the length alone, which takes a slowed film's step for a stand, and with one by the word alone, which a word
// nobody took back would keep the physics from the running game with.
void ByTheWordAndTheLength() {
  for (const float step : {1e-7f, kCreepStep, kStandStep, 2e-4f}) CHECK(Rests(FrameTold::Stands, step));
  for (const float step : {1.0f / 3000, 0.001f, 1.0f / 60, 1.0f / 30, 1.0f / 15}) CHECK(!Rests(FrameTold::Stands, step));
  for (const float step : {1e-5f, kStandStep, 1.0f / 2400, 1.0f / 30}) {
    CHECK(!Rests(FrameTold::Step, step) && !Rests(FrameTold::Once, step) && !Rests(FrameTold::Runs, step));
  }
  for (const float step : {0.0f, -1e-4f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
    CHECK(!Rests(FrameTold::Stands, step));
  }
}

void OnlyWhereItIsAllowed() {
  CHECK(!PhysicsRest().allowed());
  CHECK(!Rests(FrameTold::Stands, kStandStep, false));
  PhysicsRest rest;
  CHECK(!rest.Rests(rest.Of(1), kStandStep));   // nobody told anything yet
  rest.Allow(true);
  CHECK(!rest.Rests(rest.Of(1), kStandStep));
  rest.Tell(FrameTold::Stands, 1);
  CHECK(rest.Rests(rest.Of(2), kStandStep));
  rest.Allow(false);
  for (uint32_t frame = 1; frame < 9; ++frame) CHECK(!rest.Rests(rest.Of(frame), kStandStep));
}

// The game asks once a frame, before that frame's scripts have run or after. Fails if the word of the scripts, which is of the frame
// after, is taken for the frame's own: a step as short as a standing frame would have no physics.
void AWordIsOfTheNextFrame() {
  PhysicsRest rest;
  rest.Allow(true);
  rest.Tell(FrameTold::Stands, 10);
  rest.Tell(FrameTold::Step, 11);
  CHECK(rest.Of(11).told == FrameTold::Stands && !rest.Of(11).again);
  CHECK(rest.Of(12).told == FrameTold::Step && !rest.Of(12).again);
  rest.Made(12);
  CHECK(rest.Next() == FrameTold::Stands);
  CHECK(rest.Of(12).told == FrameTold::Step && !rest.Rests(rest.Of(12), kStandStep));
  CHECK(rest.Of(13).told == FrameTold::Stands && rest.Rests(rest.Of(13), kStandStep));
  // Of two words in one frame the last counts, and the frame's own stays what it was.
  rest.Tell(FrameTold::Stands, 13);
  rest.Tell(FrameTold::Once, 13);
  CHECK(rest.Of(13).told == FrameTold::Stands && rest.Of(14).told == FrameTold::Once);
  // No script in 14 and 15: the word holds, and it is the same again.
  CHECK(rest.Of(15).told == FrameTold::Once && rest.Of(15).again && rest.Of(16).again);
  rest.Made(16);
  CHECK(rest.Of(16).told == FrameTold::Once && rest.Of(16).again && !rest.Of(17).again);
  // The game's count goes round.
  rest.Tell(FrameTold::Stands, 0xFFFFFFFFu);
  CHECK(!rest.Of(0).again && rest.Of(0).told == FrameTold::Stands && rest.Of(1).again);
}

// Fails if a world that was given back to the game after a step was told is taken for one that stands.
void AWorldGivenBackDoesNotRest() {
  PhysicsRest rest;
  rest.Allow(true);
  rest.Tell(FrameTold::Step, 4);
  rest.Tell(FrameTold::Runs, 4);
  rest.Made(5);
  CHECK(rest.Next() == FrameTold::Runs && !rest.Rests(rest.Of(6), kStandStep));
}

// No script runs, and nobody can take the word back or let a frame through. Fails if the physics rest for as long as that lasts, or while
// more work waits for them than the game keeps; and if a frame in which only the director had no tick counts as one of those.
void AWordNobodyRenewsRunsOut() {
  PhysicsRest rest;
  rest.Allow(true);
  rest.Tell(FrameTold::Stands, 100);
  const auto rests = [&](uint32_t frame, uint32_t waits = 0) { return rest.Rests(rest.Of(frame), kStandStep, waits); };
  CHECK(rests(101, 64));   // a script ran: it is LetOnce that lets one through
  CHECK(rests(102, PhysicsRest::kFull - 1) && !rests(102, PhysicsRest::kFull) && rests(103));
  CHECK(rests(100 + PhysicsRest::kHolds) && !rests(101 + PhysicsRest::kHolds) && !rests(5000));
  for (uint32_t frame = 101; frame < 400; ++frame) {
    CHECK(rests(frame) && !rest.Of(frame).again);
    rest.Made(frame);
    CHECK(rests(frame, 64) && !rest.Of(frame).again);
  }
  CHECK(rests(399 + PhysicsRest::kHolds) && !rests(400 + PhysicsRest::kHolds));
  // The first script after that: its own frame was told by the old word, the next one is not.
  rest.Made(700);
  CHECK(!rests(700) && rests(701));
  // Those that had the physics then are no fault of the word's.
  PhysicsCounts counts;
  counts.Count(rest.Of(900), rests(900));
  CHECK(counts.repeated == 1 && counts.against == 0);
}

void WhichFramesStand() {
  constexpr float kReveal = 1.0f / 30, kLens = 0.001f;
  // In a pause, whether it is a still's or not, and between the pictures of a video.
  CHECK(RestsWhileItStands(true, false, false, true) && RestsWhileItStands(false, true, true, true) &&
        RestsWhileItStands(true, true, true, true));
  // Not while a video gets ready, though its world stands: things around the camera still get their bodies. Nor in a play.
  CHECK(!RestsWhileItStands(true, true, false, true) && !RestsWhileItStands(false, false, false, true));
  // Nor in a pause while they do (a film opened at another place, the playhead at a far cut). A video waited before its first step.
  CHECK(!RestsWhileItStands(true, false, false, false) && RestsWhileItStands(false, true, true, false));
  CHECK(StandsNext(true, false, 0, kCreepStep, kCreepStep) && StandsNext(true, false, 0, kStandStep, kStandStep));
  CHECK(!StandsNext(false, false, 0, kCreepStep, kCreepStep));
  CHECK(!StandsNext(true, true, 0, kCreepStep, kCreepStep));       // a video's step comes
  CHECK(!StandsNext(true, false, kReveal, kReveal, kCreepStep));   // something was made while it stands
  CHECK(!StandsNext(true, false, 0, kLens, kCreepStep));           // the lens is told anew
  // `film stand 0.0005`: told to stand, and too long for a rest.
  CHECK(StandsNext(true, false, 0, 0.0005f, 0.0005f) && !Rests(FrameTold::Stands, 0.0005f));
}

void WhatIsPutHasItsFrame() {
  LetOnce let;
  for (int i = 0; i < 100; ++i) CHECK(!let.Next(true, 0));
  let.Ask();
  CHECK(let.Next(false, 0));    // the first after a while comes at once, room or not
  CHECK(!let.Next(false, 0));   // and once
  // Put again in each tick, as with the mouse: each time while there is room, seldom after that, and the last is not forgotten.
  int many = 0, few = 0;
  for (int i = 0; i < 100; ++i) {
    let.Ask();
    many += let.Next(true, 0) ? 1 : 0;
  }
  for (int i = 0; i < 100; ++i) {
    let.Ask();
    few += let.Next(false, 0) ? 1 : 0;
  }
  CHECK(many == 100 && few == 100 / LetOnce::kSeldom);
  let.Ask();
  int waited = 0;
  while (!let.Next(false, 0) && waited < 100) ++waited;
  CHECK(waited < LetOnce::kSeldom);
  let.Ask();
  let.Forget();   // the world ran
  for (int i = 0; i < 100; ++i) CHECK(!let.Next(true, 0));
}

// Fails if work that waits for the physics is left to run over the room the game has for it, or if one frame is not enough.
void WorkPutOffIsDone() {
  LetOnce let;
  for (int i = 0; i < 50; ++i) CHECK(!let.Next(false, PhysicsRest::kFull - 1));
  CHECK(let.Next(false, PhysicsRest::kFull));
  CHECK(!let.Next(false, PhysicsRest::kFull));   // that frame has not been yet
  CHECK(!let.Next(false, 0));
  CHECK(let.Next(false, 64) && !let.Next(false, 64) && let.Next(false, 64));
  CHECK(PhysicsRest::kFull < 64);
  // A still's views are read: what was put waits for the last of them, and work the game would drop does not.
  LetOnce reads;
  reads.Ask();
  for (int i = 0; i < 50; ++i) CHECK(!reads.Next(true, PhysicsRest::kFull - 1, true));
  CHECK(reads.Next(true, PhysicsRest::kFull, true) && !reads.Next(true, 0, true));
  reads.Ask();
  CHECK(!reads.Next(true, 0, true) && reads.Next(true, 0));
}

// A video's end, by the game's own count. Fails if the frames the world ran on purpose make a good one look wrong.
void AsTold() {
  CHECK(PhysicsAsTold(754, 754, 0) && PhysicsAsTold(756, 754, 2) && PhysicsAsTold(754, 754, 2));
  CHECK(!PhysicsAsTold(7484, 754, 0) && !PhysicsAsTold(753, 754, 5) && !PhysicsAsTold(757, 754, 2));
  CHECK(SolverRuns(100, 854) == 754 && SolverRuns(0x7FFFFFF0u, 0x10u) == 0x20 && SolverRuns(5, 5) == 0);

  // 100 steps, a frame of the world's for each of 75 as a new hour comes in a freeze, 3 things made whole, and two steps made again.
  PhysicsRest rest;
  rest.Allow(true);
  PhysicsCounts counts;
  uint32_t frame = 0x7FFFFFF0u, ran = 0;
  const auto goes = [&](FrameTold next, float step) {
    rest.Tell(next, frame++);
    const PhysicsRest::Said said = rest.Of(frame);
    const bool rests = rest.Rests(said, step);
    counts.Count(said, rests);
    ran += rests ? 0 : 1;
  };
  const auto again = [&](float step) {
    const PhysicsRest::Said said = rest.Of(++frame);
    counts.Count(said, rest.Rests(said, step));
    ++ran;
  };
  for (int i = 0; i < 100; ++i) {
    goes(FrameTold::Step, 1.0f / 30);
    if (i == 20 || i == 50) again(1.0f / 30);
    for (int k = 0; k < 6; ++k) goes(FrameTold::Stands, kCreepStep);
    if (i < 3) goes(FrameTold::Once, kStandStep);
  }
  for (int i = 0; i < 75; ++i) goes(FrameTold::Runs, 1.0f / 30);
  CHECK(counts.steps == 100 && counts.once == 3 && counts.on_purpose == 75 && counts.repeated == 2 && counts.rested == 600);
  CHECK(counts.told() == 178 && counts.against == 0 && ran == 180);
  CHECK(PhysicsAsTold(ran, counts.told(), counts.repeated));
  CHECK(!PhysicsAsTold(ran, counts.steps, counts.repeated));   // by the steps alone
  // Not allowed to rest: they run in the frames that stand too, and that is seen.
  rest.Allow(false);
  for (int k = 0; k < 6; ++k) goes(FrameTold::Stands, kCreepStep);
  CHECK(counts.against == 6 && !PhysicsAsTold(ran, counts.told(), counts.repeated));
}

}  // namespace

int main() {
  ByTheWordAndTheLength();
  OnlyWhereItIsAllowed();
  AWordIsOfTheNextFrame();
  AWorldGivenBackDoesNotRest();
  AWordNobodyRenewsRunsOut();
  WhichFramesStand();
  WhatIsPutHasItsFrame();
  WorkPutOffIsDone();
  AsTold();
  return test::Finish("physics_rest_tests");
}
