// The game walking a ped (core/game_walk.h): the move ratio a speed takes, how a walked ped is kept to
// the film's plan, and whether one the game stopped is left where it stands.

#include "core/game_walk.h"

#include <cmath>
#include <vector>

#include "check.h"
#include "core/walk_plan.h"

#define CHECK_NEAR(a, b, e) CHECK(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= (e))
#define CHECK_EQ(a, b) CHECK((a) == (b))

using namespace gta6d;

namespace {

// The measured ratios, and evenly between them; never outside what was measured.
void ASpeedTakesARatio() {
  CHECK_NEAR(RunBlend(1.65f, 2.2f, 1.1f), MoveRatioForSpeed(2.05f), 1e-5);
  CHECK_NEAR(RunBlend(1.2f, 1.2f, 1.0f), MoveRatioForSpeed(1.2f), 1e-5);
  CHECK_NEAR(RunBlend(4.4f, 4.4f, 1.0f), MoveRatioForSpeed(4.4f), 1e-5);
  CHECK_NEAR(MoveRatioForSpeed(1.68f), 1.0, 1e-4);
  CHECK_NEAR(MoveRatioForSpeed(1.13f), 0.5, 1e-4);
  CHECK_NEAR(MoveRatioForSpeed(0.81f), 0.25, 1e-4);
  CHECK_NEAR(MoveRatioForSpeed(5.3f), 2.0, 1e-4);
  CHECK_NEAR(MoveRatioForSpeed((1.68f + 2.05f) / 2), 1.125, 1e-3);
  CHECK_NEAR(MoveRatioForSpeed(0.2f), 0.25f, 1e-6);
  CHECK_NEAR(MoveRatioForSpeed(40.0f), 2.0f, 1e-6);
  CHECK_NEAR(MoveRatioForSpeed(-1.0f), 0.25f, 1e-6);
  // A faster walk never takes a lower ratio.
  float before = 0;
  for (float speed = 0.5f; speed < 7.0f; speed += 0.05f) {
    const float ratio = MoveRatioForSpeed(speed);
    CHECK(ratio >= before);
    before = ratio;
  }
  // And back.
  for (const MoveRatio& one : kMoveRatios) CHECK_NEAR(SpeedOfMoveRatio(one.ratio), one.speed, 1e-4);
  CHECK_NEAR(SpeedOfMoveRatio(0.1f), 0.81, 1e-4);
  CHECK_NEAR(SpeedOfMoveRatio(3.0f), 5.3, 1e-4);
}

// The walk of the plan is the game's own walk, ratio 1. Its run is a little under the game's fastest
// (2026-12-15: planned at the fastest, a runner who fell behind round a corner could not catch up and
// came in a second late), so there is more to ask for.
void ThePlansGaitsAreTheGamesOwn() {
  const GaitTable gaits = MeasuredGaits();
  CHECK_NEAR(MoveRatioForSpeed(gaits.walk.speed), 1.0, 0.03);
  CHECK(MoveRatioForSpeed(gaits.run.speed) > 1.7f);
  CHECK(MoveRatioForSpeed(gaits.run.speed) < 2.0f - 0.03f);
  CHECK(SpeedOfMoveRatio(2.0f) >= gaits.run.speed * 1.05f);
  // The slowest pace of a walk is still a walk the game has (2026-12-15: 0.81 m/s is the slowest a
  // ped goes; a pace under that would have it there before the timeline says).
  CHECK(PacedTiming(gaits.walk, kSlowestPace).speed >= SpeedOfMoveRatio(0.25f));
  CHECK(MoveRatioForSpeed(PacedTiming(gaits.walk, kSlowestPace).speed) < 0.5f);
}

// A ped behind its plan is asked for a little more speed, one ahead for a little less; one within a
// hand's width of it for the plan's own.
void AWalkedPedIsKeptToItsPlan() {
  CHECK_NEAR(SteeredSpeed(1.7f, 0.0f), 1.7, 1e-6);
  CHECK_NEAR(SteeredSpeed(1.7f, 0.08f), 1.7, 1e-6);
  CHECK_NEAR(SteeredSpeed(1.7f, -0.08f), 1.7, 1e-6);
  CHECK(SteeredSpeed(1.7f, 0.5f) > 1.7f);
  CHECK(SteeredSpeed(1.7f, -0.5f) < 1.7f);
  CHECK(SteeredSpeed(1.7f, 0.6f) > SteeredSpeed(1.7f, 0.3f));
  // Never a walk that turns into a run, or a crawl: within three quarters and four thirds.
  CHECK_NEAR(SteeredSpeed(1.7f, 30.0f), 1.7 * 4.0 / 3.0, 1e-4);
  CHECK_NEAR(SteeredSpeed(1.7f, -30.0f), 1.7 * 0.75, 1e-4);
  CHECK(MoveRatioForSpeed(SteeredSpeed(1.7f, 30.0f)) < 1.5f);
  // Nothing to steer by.
  CHECK_NEAR(SteeredSpeed(1.7f, NAN), 1.7, 1e-6);
  CHECK_NEAR(SteeredSpeed(0.0f, 1.0f), 0.0, 1e-6);
}

// 2026-12-15, in the game: side by side at the same ratio Jason walked 1.9 m/s and Lucia 1.7. What a
// ped makes of its ratio is learnt from how fast it is seen to go, over a second or so, and only from
// a ped that walks as told.
void APedsOwnPaceIsLearnt() {
  float pace = 1.0f;
  for (int i = 0; i < 90; ++i) pace = LearntPace(pace, 1.9f, 1.68f, 1.0f / 30);
  CHECK_NEAR(pace, 1.9 / 1.68, 0.02);
  // The ratio for the walk's own speed is then lower for him than for her.
  CHECK(MoveRatioForSpeed(1.7f / pace) < MoveRatioForSpeed(1.7f) - 0.1f);
  CHECK_NEAR(SpeedOfMoveRatio(MoveRatioForSpeed(1.7f / pace)) * pace, 1.7, 0.02);
  // One step of it is small: a moment's speed does not move it far.
  CHECK(std::fabs(LearntPace(1.0f, 1.9f, 1.68f, 1.0f / 30) - 1.0f) < 0.01f);
  // Starting, stopping, held up: nothing is learnt.
  CHECK_NEAR(LearntPace(1.1f, 0.3f, 1.68f, 0.1f), 1.1, 1e-6);
  CHECK_NEAR(LearntPace(1.1f, 4.0f, 1.68f, 0.1f), 1.1, 1e-6);
  CHECK_NEAR(LearntPace(1.1f, 1.7f, 0.0f, 0.1f), 1.1, 1e-6);
  CHECK_NEAR(LearntPace(1.1f, 1.7f, 1.68f, 0.0f), 1.1, 1e-6);
  // Never far from the table.
  pace = 1.0f;
  for (int i = 0; i < 300; ++i) pace = LearntPace(pace, 2.6f, 1.68f, 0.1f);
  CHECK_NEAR(pace, kFastestPaceLearnt, 1e-6);
}

// Stopped by the game a step or two from where the plan has it, a ped stays there; far off, or on
// another floor, it is put on the plan's place.
void AStoppedPedStaysNearItsPlan() {
  const float plan[3] = {10, 4, 20};
  const float near[3] = {10.9f, 4.05f, 20.6f};
  const float far[3] = {13, 4, 20};
  const float above[3] = {10, 7, 20};
  CHECK(StaysWhereItStopped(plan, plan));
  CHECK(StaysWhereItStopped(near, plan));
  CHECK(!StaysWhereItStopped(far, plan));
  CHECK(!StaysWhereItStopped(above, plan));
}

// A walked ped is sent some metres ahead of where it is along the path, and to the path's end once
// that is within reach: it comes to no stand on the way.
void APedIsSentAheadAlongThePath() {
  const WalkedPath path = MakeWalkedPath({0, 0, 0}, {{20, 0, 0}});
  CHECK_NEAR(path.metres(), 20.0, 1e-4);
  const float start[3] = {0, 0, 0};
  Pursuit pursuit = Pursue(path, start, 0.0f, 1.7f);
  CHECK_NEAR(pursuit.along, 0.0, 1e-4);
  CHECK_NEAR(pursuit.carrot, CarrotLead(1.7f), 1e-4);
  CHECK(!pursuit.to_end);
  CHECK(CarrotLead(1.7f) >= 3.0f);   // further than the game's own slowing for a place (under 2 m walking)
  // A little off the line: it is where it is beside the line.
  const float beside[3] = {7.0f, 0, 0.4f};
  pursuit = Pursue(path, beside, 6.5f, 1.7f);
  CHECK_NEAR(pursuit.along, 7.0, 1e-4);
  CHECK_NEAR(PlaceOn(path, pursuit.carrot)[0], 7.0 + CarrotLead(1.7f), 1e-3);
  // Near the end the place is the end, and stays it.
  const float late[3] = {18.5f, 0, 0};
  pursuit = Pursue(path, late, 18.0f, 1.7f);
  CHECK(pursuit.to_end);
  CHECK_NEAR(pursuit.carrot, 20.0, 1e-4);
  // It never goes back along the path (a step aside, a turn on the spot).
  const float back[3] = {5.0f, 0, 0};
  CHECK_NEAR(Pursue(path, back, 9.0f, 1.7f).along, 9.0, 1e-4);
  // A run is sent further ahead than a walk.
  CHECK(CarrotLead(6.0f) > CarrotLead(1.7f));
  // The same place twice in a path is one point.
  CHECK_EQ(MakeWalkedPath({0, 0, 0}, {{5, 0, 0}, {5, 0, 0}, {5, 0, 5}}).points.size(), size_t{3});
}

// 2026-12-15, in the game: two actors on a walk with a rounded corner (Curve 0.6) crept through the
// corner at 0.5 m/s, a metre and more behind the plan: sent from point to point, a step apart there,
// they were for ever arriving. The place ahead goes round a rounded corner freely.
void ARoundedCornerIsNotArrivedAt() {
  const WalkPoint from{0, 0, 0};
  const std::vector<WalkPoint> rounded = RoundedPath(from, {{8, 0, 0}, {8, 0, 8}}, 0.8f);
  CHECK(rounded.size() > 6);   // many short pieces
  const WalkedPath path = MakeWalkedPath(from, rounded);
  for (size_t i = 0; i < path.sharp.size(); ++i) CHECK(!path.sharp[i]);
  // Walked along it in small steps, the place ahead is always a good way ahead of the ped until the end.
  float along = 0;
  for (float metres = 0; metres < path.metres() - CarrotLead(1.7f) - 0.1f; metres += 0.05f) {
    const WalkPoint at = PlaceOn(path, metres);
    const float ped[3] = {at[0], at[1], at[2]};
    const Pursuit pursuit = Pursue(path, ped, along, 1.7f);
    CHECK_NEAR(pursuit.along, metres, 0.02);
    CHECK(pursuit.carrot - pursuit.along > CarrotLead(1.7f) - 0.01f);
    along = pursuit.along;
  }
}

// A sharp corner is gone through: the place ahead waits on the corner until the ped is near it, and
// only then goes on round it. A path that turns back on itself is not cut short.
void ASharpCornerIsGoneThrough() {
  const WalkedPath path = MakeWalkedPath({0, 0, 0}, {{10, 0, 0}, {10, 0, 10}});
  CHECK(path.sharp[1]);
  const float far[3] = {7.0f, 0, 0};
  Pursuit pursuit = Pursue(path, far, 6.5f, 1.7f);
  CHECK_NEAR(pursuit.carrot, 10.0, 1e-4);   // on the corner, not round it
  CHECK(!pursuit.to_end);
  const float near[3] = {10.0f - SharpReach(1.7f) + 0.1f, 0, 0};
  pursuit = Pursue(path, near, 8.0f, 1.7f);
  CHECK(pursuit.carrot > 10.5f);             // round it now
  // A runner is let round further off (the go-to brakes before the corner), and one that stalled is let round at once.
  CHECK(SharpReach(7.0f) >= 7.0f);
  CHECK(SharpReach(7.0f) <= 8.0f);
  const float running[3] = {5.0f, 0, 0};
  CHECK(Pursue(path, running, 5.0f, 7.0f).carrot > 10.5f);
  CHECK_NEAR(Pursue(path, far, 6.5f, 1.7f, 1e9f).carrot, 7.0 + CarrotLead(1.7f), 1e-4);   // the gate open: led past the corner
  // There and back along the same line: before the turn it is on the way out, sent to the turn.
  const WalkedPath back = MakeWalkedPath({0, 0, 0}, {{10, 0, 0}, {0, 0, 0}});
  CHECK(back.sharp[1]);
  const float out[3] = {8.0f, 0, 0};
  pursuit = Pursue(back, out, 7.5f, 1.7f);
  CHECK_NEAR(pursuit.along, 8.0, 1e-4);
  CHECK_NEAR(pursuit.carrot, 10.0, 1e-4);
  // Past it, on the way back.
  const float home[3] = {7.0f, 0, 0};
  pursuit = Pursue(back, home, 12.0f, 1.7f);
  CHECK_NEAR(pursuit.along, 13.0, 1e-4);
  CHECK(pursuit.carrot > 13.0f);
}

// A path of nothing but where it stands: there is nowhere to send it but there.
void APathOfNoLength() {
  const WalkedPath path = MakeWalkedPath({3, 0, 4}, {});
  const float ped[3] = {3, 0, 4};
  const Pursuit pursuit = Pursue(path, ped, 0.0f, 1.7f);
  CHECK(pursuit.to_end);
  CHECK_NEAR(PlaceOn(path, pursuit.carrot)[0], 3.0, 1e-6);
  CHECK_NEAR(PlaceOn(WalkedPath(), 2.0f)[0], 0.0, 1e-6);
}

// A take's pauses: a ped is sent no further than the place where its plan next stands, and never behind
// itself; with no stand ahead, or one beyond the place Pursue has, it is sent as ever. Fails if the stand
// is not looked at (2026-12-15, in the game: an actor walked on through a take's pause to the take's end,
// since clearing a running ped's tasks did not stop it).
void APedIsSentNoFurtherThanItsPlanStands() {
  bool at_stand = true;
  CHECK_NEAR(CarrotBeforeAStand(5.0f, 1.0f, -1.0f, &at_stand), 5.0, 1e-6);
  CHECK(!at_stand);
  CHECK_NEAR(CarrotBeforeAStand(5.0f, 1.0f, 3.8f, &at_stand), 3.8, 1e-6);
  CHECK(at_stand);
  CHECK_NEAR(CarrotBeforeAStand(5.0f, 1.0f, 9.0f, &at_stand), 5.0, 1e-6);
  CHECK(!at_stand);
  // Past the place already: it stays where it is.
  CHECK_NEAR(CarrotBeforeAStand(8.0f, 4.0f, 3.8f, &at_stand), 4.0, 1e-6);
  CHECK(at_stand);
  // At the very start of a take the person stands first.
  CHECK_NEAR(CarrotBeforeAStand(3.0f, 0.0f, 0.0f, &at_stand), 0.0, 1e-6);
  CHECK(at_stand);
}

// Behind its plan, or with a plan slower than a walk, a ped goes at the pace the plan last walked at; on
// its plan, it is asked for the plan's own speed. That pace follows a plan that speeds up at once and one
// that slows down only slowly, so a take coming to a stand does not slow the ped that is still behind.
void BehindItsPlanItKeepsThePace() {
  CHECK_NEAR(SpeedForThePlan(0.0f, 1.6f, 0.0f), 1.6, 1e-6);
  CHECK_NEAR(SpeedForThePlan(0.3f, 1.6f, -1.0f), 1.6, 1e-6);
  CHECK_NEAR(SpeedForThePlan(1.2f, 1.6f, 0.1f), 1.2, 1e-6);
  CHECK_NEAR(SpeedForThePlan(1.2f, 1.6f, 0.8f), 1.6, 1e-6);
  CHECK_NEAR(SpeedForThePlan(4.0f, 1.6f, 0.8f), 4.0, 1e-6);
  CHECK_NEAR(WalkedPace(1.4f, 3.3f, 0.03f), 3.3, 1e-6);
  CHECK_NEAR(WalkedPace(1.6f, 0.9f, 0.5f), 1.5, 1e-6);
  // A plan that stands leaves it (2026-12-15, in the game: after a pause of four seconds the actor set off
  // at the slowest walk).
  CHECK_NEAR(WalkedPace(1.6f, 0.0f, 4.0f), 1.6, 1e-6);
  CHECK_NEAR(WalkedPace(0.5f, 0.0f, 1.0f), kSlowestWalk, 1e-6);
}

// A take's way as it was recorded in the game on 2026-12-15: legs of two or three centimetres a little off
// the line made corners of more than 30 degrees, which the walker took for sharp ones and sent the ped
// to, a metre ahead, where the game's task creeps. Thinned, the line has no corner; the corner the
// person turned at stays, and so does the end.
void ATakesSwayIsNoCorner() {
  const WalkPoint from{0, 0, 0};
  const std::vector<WalkPoint> swaying = {{0.276f, 0, -0.060f}, {0.306f, 0, -0.050f}, {0.978f, 0, -0.207f}, {1.359f, 0, -0.298f},
                                          {2.119f, 0, -0.484f}};
  const WalkedPath raw = MakeWalkedPath(from, swaying);
  bool sharp = false;
  for (const bool corner : raw.sharp) sharp = sharp || corner;
  CHECK(sharp);   // what the game was sent
  const std::vector<WalkPoint> thinned = ThinnedPath(from, swaying);
  CHECK_EQ(thinned.size(), size_t{1});
  CHECK_NEAR(thinned.back()[0], 2.119, 1e-5);
  const WalkedPath path = MakeWalkedPath(from, thinned);
  for (const bool corner : path.sharp) CHECK(!corner);
  // A corner turned: 3 m on, then 2 m to the left, each leg with a sample in it.
  const std::vector<WalkPoint> turned = {{1.5f, 0, 0.01f}, {3, 0, 0}, {3.01f, 0, 1}, {3, 0, 2}};
  const std::vector<WalkPoint> kept = ThinnedPath(from, turned);
  CHECK_EQ(kept.size(), size_t{2});
  if (kept.size() == 2) {
    CHECK_NEAR(kept[0][0], 3.0, 1e-5);
    CHECK_NEAR(kept[1][2], 2.0, 1e-5);
    CHECK(MakeWalkedPath(from, kept).sharp[1]);
  }
  // There and back: the far place stays.
  const std::vector<WalkPoint> back = ThinnedPath(from, {{2, 0, 0}, {0, 0, 0}});
  CHECK_EQ(back.size(), size_t{2});
  // Nothing to thin.
  CHECK_EQ(ThinnedPath(from, {}).size(), size_t{0});
  CHECK_EQ(ThinnedPath(from, {{1, 0, 0}}).size(), size_t{1});
}

// A sprint the fastest ratio cannot give has the ped's legs played faster, never past what the game takes. Fails if
// a recorded sprint is run at the game's run (the actor fell 9 m behind in seven seconds, 2026-12-16).
void ASprintPlaysTheLegsFaster() {
  CHECK_NEAR(LegRateForSpeed(1.7f, 1.0f), 1.0, 1e-6);    // a walk: the ratio gives it
  CHECK_NEAR(LegRateForSpeed(5.3f, 1.0f), 1.0, 1e-6);    // the run itself
  CHECK_NEAR(LegRateForSpeed(5.83f, 1.0f), 1.1, 1e-3);   // a sprint
  CHECK_NEAR(LegRateForSpeed(9.0f, 1.0f), 1.15, 1e-6);   // no more than the game takes
  CHECK_NEAR(LegRateForSpeed(5.83f, 1.1f), 1.0, 1e-6);   // a ped that runs faster than the table needs none
  CHECK_NEAR(LegRateForSpeed(std::nanf(""), 1.0f), 1.0, 1e-6);
}

// A runner well behind its plan is pushed toward the plan's speed and more, ramped in, never past kPushMost, and not
// at all when it is near its plan, walks, or is not under way. Fails if a recorded sprint stays 12 m behind.
void ARunnerBehindIsPushed() {
  RunPush push;
  CHECK_NEAR(RunPushForce(&push, 5.9f, 0.5f, 6.1f, 5.5f, 0.033f), 0.0, 1e-6);   // near its plan
  CHECK_NEAR(RunPushForce(&push, 1.7f, 5.0f, 1.7f, 1.6f, 0.033f), 0.0, 1e-6);   // a walk
  CHECK_NEAR(RunPushForce(&push, 5.9f, 5.0f, 6.1f, 0.4f, 0.033f), 0.0, 1e-6);   // in the way
  CHECK_NEAR(RunPushForce(&push, 5.9f, 12.0f, 6.1f, 2.0f, 0.033f), 0.0, 1e-6);  // setting off, or turning
  // At its run and slower than wanted: 5.9 + 1.5 = 7.4 m/s wanted, 1.3 more than its legs give: 0.65 units at 2 m/s
  // each, and the integral on top, never past its own limit.
  float force = 0;
  for (int i = 0; i < 60; ++i) force = RunPushForce(&push, 5.9f, 12.0f, 6.1f, 6.1f, 0.033f);
  CHECK_NEAR(force, 0.65 + kPushIntegralMost, 1e-3);
  CHECK(force <= kPushMost);
  // As the game goes (its legs' 6.1 and kPushPerUnit for each unit), it settles at the speed wanted.
  float speed = 6.1f;
  for (int i = 0; i < 300; ++i) {
    force = RunPushForce(&push, 5.9f, 12.0f, 6.1f, speed, 0.033f);
    speed = 6.1f + kPushPerUnit * force;
  }
  CHECK_NEAR(force, 0.65, 0.05);
  CHECK_NEAR(speed, 7.4, 0.05);
  // Back near its plan: no push, and the next one ramps in from nothing.
  CHECK_NEAR(RunPushForce(&push, 5.9f, 0.8f, 6.1f, 7.9f, 0.033f), 0.0, 1e-6);
  CHECK(RunPushForce(&push, 5.9f, 12.0f, 6.1f, 6.1f, 0.033f) < 0.5f);   // ramped in anew
  CHECK_NEAR(RunPushForce(&push, 5.9f, std::nanf(""), 6.1f, 6.1f, 0.033f), 0.0, 1e-6);
}

// A standing ped is turned the short way, no faster than the person turns, and left alone when it nearly faces its
// way. Fails if a ped sent off from a stand behind it is left to the go-to's own two-second turn (2026-12-16).
void AStandingPedTurnsOnTheSpot() {
  CHECK_NEAR(TurnOnTheSpot(0.0f, 0.03f, 0.033f), 0.0, 1e-6);                    // within the slack
  CHECK_NEAR(TurnOnTheSpot(0.0f, 1.0f, 0.033f), kTurnRate * 0.033f, 1e-5);       // no faster than it turns
  CHECK_NEAR(TurnOnTheSpot(0.0f, -1.0f, 0.033f), -kTurnRate * 0.033f, 1e-5);
  CHECK_NEAR(TurnOnTheSpot(0.0f, 0.1f, 0.1f), 0.1, 1e-5);                         // there, not past it
  // The short way round: from 3 to -3 is 0.28 through pi, not 6 back.
  const float through = TurnOnTheSpot(3.0f, -3.0f, 0.033f);
  CHECK(through > 3.0f || through < -3.0f);
  // Half a turn in about 0.7 s, frame by frame.
  float facing = 0.0f;
  int frames = 0;
  while (std::fabs(std::remainder(3.14159265f - facing, 6.28318531f)) > kTurnSlack && frames < 200) {
    facing = TurnOnTheSpot(facing, 3.14159265f, 1.0f / 30.0f);
    ++frames;
  }
  CHECK(frames >= 20 && frames <= 22);
  CHECK_NEAR(TurnOnTheSpot(1.0f, std::nanf(""), 0.033f), 1.0, 1e-6);
  // In a video's picture someone who walks faces what the plan says, to the last bit, whatever the game made of it.
  CHECK(TurnWithThePlan(1.02f, 1.0f, 1.0f / 60.0f) == 1.0f && TurnWithThePlan(0.93f, 1.0f, 1.0f / 60.0f) == 1.0f);
  CHECK_NEAR(TurnWithThePlan(0.0f, 1.5f, 1.0f / 60.0f), kTurnsWithThePlan / 60.0f, 1e-6);   // a corner is no jerk
  CHECK_NEAR(TurnWithThePlan(3.1f, -3.1f, 1.0f / 60.0f), -3.1, 1e-6);                       // the short way round
  CHECK_NEAR(TurnWithThePlan(1.0f, 2.0f, 0.0f), 1.0, 1e-9);                                 // no film runs, nobody turns
  CHECK_NEAR(TurnWithThePlan(1.0f, std::nanf(""), 0.033f), 1.0, 1e-9);
  CHECK_NEAR(TurnOnTheSpot(1.0f, 2.0f, 5.0f), 1.0 + kTurnRate * 0.1, 1e-5);   // a long frame is no jump
}

// Where its plan stands a ped faces the way the plan does: at a pause, and on the take's end too. Fails if a turn the
// person made after the last step is left out (the actor of a take that turned 160 degrees and moved 0.17 m faced its
// first way throughout, 2026-12-18), or a ped still walking in to the end is turned.
void APedFacesThePlanAtTheEnd() {
  CHECK_NEAR(WayToFace(true, false, 5.0f, 2.0f, true, 1.0f, 1.0f), 2.0, 1e-6);    // a pause
  CHECK_NEAR(WayToFace(false, true, 0.1f, 3.5f, true, 0.1f, 1.0f), 3.5, 1e-6);    // on the end
  CHECK_NEAR(WayToFace(false, true, 0.1f, 3.5f, false, 0.0f, 0.0f), 3.5, 1e-6);   // never sent: it hardly moved
  CHECK_NEAR(WayToFace(false, true, 0.9f, 3.5f, true, 0.9f, 1.0f), 1.0, 1e-6);    // still walking in: its way
  CHECK_NEAR(WayToFace(false, false, 4.0f, 3.5f, true, 2.0f, 1.0f), 1.0, 1e-6);   // under way
  CHECK(std::isnan(WayToFace(false, false, 4.0f, 3.5f, true, 0.2f, 1.0f)));        // nearly there: left be
  CHECK(std::isnan(WayToFace(false, true, 0.1f, std::nanf(""), true, 0.1f, 1.0f)));   // past the take: nobody said
}

}  // namespace

// A walker that stands off where its plan stands is shifted toward it each frame, a part of the way and never faster
// than kKeepSpeed; one under way is left to its legs unless it is far off, when it is put there; near, left alone.
// Fails if a ped under way is put every frame (it stood and slid, 2026-12-17).
void AWalkerIsKeptOnItsPlan() {
  float x = 0, z = 0;
  KeepOnPlan(0.01f, 0.0f, 0.033f, false, true, &x, &z);
  CHECK(x == 0.0f && z == 0.0f);                                   // near enough
  KeepOnPlan(0.5f, 0.0f, 0.033f, false, true, &x, &z);
  CHECK_NEAR(x, 0.5 * kKeepGain * 0.033, 1e-5);                    // a part of the way
  CHECK(z == 0.0f);
  KeepOnPlan(0.0f, -4.0f, 0.033f, false, true, &x, &z);
  CHECK_NEAR(z, -kKeepSpeed * 0.033, 1e-5);                        // no faster than kKeepSpeed
  KeepOnPlan(0.5f, 0.0f, 0.033f, true, true, &x, &z);
  CHECK(x == 0.0f && z == 0.0f);                                   // under way: its legs carry it
  KeepOnPlan(0.0f, -4.0f, 0.033f, true, true, &x, &z);
  CHECK(x == 0.0f && z == 0.0f);
  KeepOnPlan(0.0f, -10.0f, 0.033f, true, true, &x, &z);
  CHECK(x == 0.0f && z == 0.0f);                                   // put mid-run it stood and fell further behind
  KeepOnPlan(30.0f, 40.0f, 0.033f, true, true, &x, &z);
  CHECK_NEAR(x, 30.0, 1e-4);                                       // far off: put there
  CHECK_NEAR(z, 40.0, 1e-4);
  KeepOnPlan(std::nanf(""), 1.0f, 0.033f, false, true, &x, &z);
  CHECK(x == 0.0f && z == 0.0f);
  KeepOnPlan(0.0f, -4.0f, 0.033f, true, false, &x, &z);
  CHECK_NEAR(z, -4.0, 1e-5);                                       // out of the picture: put there
  KeepOnPlan(0.01f, 0.0f, 0.033f, true, false, &x, &z);
  CHECK(x == 0.0f && z == 0.0f);
}

// A late-started run used to be 2.7 m behind the camera at frame 383.
void SeekAndCineAgreeOnADrawnRun() {
  Walk run;
  run.gait = Gait::Run;
  run.pace = .5f;
  run.curve = 1;
  run.points = {{6, 0, -5}, {6.5f, 0, -16}, {10, 0, -34}};
  const auto gaits = MeasuredGaits();
  for (double f : {263., 317., 350., 374., 383.5, 398., 422., 454., 481., 494., 510., 540.}) {
    const Stand mark = StandAt({run}, {0, 0, 0}, 0, f, 60, gaits);
    CHECK(mark.walk == 0);
    for (float drift : {-2.7f, .3f, 2.7f}) {
      const float ped[] = {mark.position[0], 1.2f, mark.position[2] + drift};
      const float off = std::fabs(mark.position[2] - ped[2]);
      CHECK_NEAR(WalkShift(off, true, 0, 0), off, 1e-6);   // all of it, in one frame
    }
  }
}

// Run down a beach at 3 m/s, 1 m of height in 10: moved along each frame they stay on it, and a kerb is taken in stride.
void AWalkersFeetGoWithTheGround() {
  for (const float fps : {24.0f, 60.0f, 144.0f}) {
    float feet = 0, ground = 0, worst = 0;
    for (int i = 0; i < static_cast<int>(5 * fps); ++i) {
      ground -= 0.3f / fps;
      feet += FeetShift(ground - feet, false, 1 / fps);
      worst = std::max(worst, std::fabs(ground - feet));
    }
    CHECK(worst < 0.002f);
    const float kerb = FeetShift(0.15f, false, 1 / fps);
    CHECK(kerb > 0 && kerb <= kFeetRise / fps + 1e-6f);
  }
  CHECK(FeetShift(-0.3f, true, 0) == -0.3f);     // finding their stride: at once
  CHECK(FeetShift(-0.3f, false, 0) == 0);        // the film stands: left alone
  CHECK(FeetShift(NAN, true, 1) == 0);
}

// Somebody who takes a step or two of 0.6 m with the weapon up, held in an aim that goes nowhere: they go along, never a tenth of a
// metre off, as the film plays and in the steps of a video. Fails while an aim is begun anew only once they are 0.6 m off: they
// stood, and were then put there at once.
void AStepInAnAimIsTaken() {
  for (const float fps : {24.0f, 30.0f, 60.0f, 144.0f}) {
    for (const bool at_once : {false, true}) {
      float at[3] = {10, 2, 5}, x = 0, z = 0, worst = 0, longest = 0;
      for (int i = 0; i <= static_cast<int>(2 * fps); ++i) {
        const float way = 0.6f * std::min(1.0f, static_cast<float>(i) / fps);   // in a second
        const float to[3] = {10 + way * 0.8f, 2.5f, 5 - way * 0.6f};
        if (StepInAnAim(at, to, at_once, 1 / fps, &x, &z)) {
          at[0] += x;
          at[2] += z;
          longest = std::max(longest, std::hypot(x, z));
        }
        worst = std::max(worst, std::hypot(to[0] - at[0], to[2] - at[2]));
      }
      CHECK(worst < 0.1f && longest <= kTakeCatchUp / fps + 1e-4f);
      CHECK(at[1] == 2 && std::hypot(10.48f - at[0], 4.64f - at[2]) <= kTakeWithin + 1e-4f);
    }
  }
  // Begun half a metre off: closed in stride, no faster than a walker catches up, and not while the film stands.
  float at[3] = {0, 0, 0}, x = 0, z = 0;
  const float to[3] = {0.55f, 0, 0};
  CHECK(!StepInAnAim(at, to, false, 0, &x, &z));
  int ticks = 0;
  for (; StepInAnAim(at, to, false, 1 / 60.0f, &x, &z); ++ticks) {
    CHECK(x > 0 && x <= kTakeCatchUp / 60 + 1e-5f && z == 0);
    at[0] += x;
    if (ticks > 100) break;
  }
  CHECK(ticks >= 10 && ticks <= 12);
  // A picture of a video, or the playhead put elsewhere: at once. Where they are, and at no place at all: left alone.
  at[0] = 0;
  CHECK(StepInAnAim(at, to, true, 0, &x, &z) && std::fabs(x - 0.55f) < 1e-6f);
  CHECK(!StepInAnAim(to, to, true, 0, &x, &z) && !StepInAnAim(to, to, false, 1, &x, &z));
  const float nowhere[3] = {NAN, 0, 0};
  CHECK(!StepInAnAim(at, nowhere, true, 1, &x, &z));
}

int main() {
  AStepInAnAimIsTaken();
  AWalkersFeetGoWithTheGround();
  SeekAndCineAgreeOnADrawnRun();
  AWalkerIsKeptOnItsPlan();
  AStandingPedTurnsOnTheSpot();
  APedFacesThePlanAtTheEnd();
  ARunnerBehindIsPushed();
  ASprintPlaysTheLegsFaster();
  BehindItsPlanItKeepsThePace();
  ATakesSwayIsNoCorner();
  APedIsSentNoFurtherThanItsPlanStands();
  APedIsSentAheadAlongThePath();
  ARoundedCornerIsNotArrivedAt();
  ASharpCornerIsGoneThrough();
  APathOfNoLength();
  ASpeedTakesARatio();
  ThePlansGaitsAreTheGamesOwn();
  AWalkedPedIsKeptToItsPlan();
  APedsOwnPaceIsLearnt();
  AStoppedPedStaysNearItsPlan();
  return test::Finish("game_walk_tests");
}
