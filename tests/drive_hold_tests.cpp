#include <algorithm>
#include <cmath>
#include <initializer_list>

#include "check.h"
#include "core/drive_hold.h"
#include "core/vehicle_fall.h"

using namespace gta6d;

namespace {

#define CHECK_NEAR(a, b, slack) CHECK(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= (slack))

DriveTick Playing(bool rolls, bool was_taken, float across = 0, float up = 0) {
  DriveTick tick;
  tick.film_moves = true;
  tick.drive_rolls = rolls;
  tick.was_taken = was_taken;
  tick.read = true;
  tick.across = across;
  tick.up = up;
  return tick;
}

// In the game, 2026-12-16: a film played for a second before its vehicle's drive began. The car had been
// let go with the film's start and had come to rest; the game gave a car at rest no velocity, so the
// drive set off without it. While a drive stands the vehicle is held, and set off with the drive.
void TestAVehicleIsHeldWhileItsDriveStands() {
  CHECK(DriveHoldOf(Playing(false, false)).what == DriveHold::Stay);
  CHECK(DriveHoldOf(Playing(false, false, 0.5f)).what == DriveHold::Put);
  const DriveHeld sets_off = DriveHoldOf(Playing(true, false));
  CHECK(sets_off.what == DriveHold::Start);
  CHECK(sets_off.arriving == 0);
  CHECK(DriveHoldOf(Playing(true, true, 0.1f, 0.05f)).what == DriveHold::Along);
}

void TestAVehicleLeftBehindIsPutOnItsDrive() {
  CHECK(DriveHoldOf(Playing(true, true, 2.9f)).what == DriveHold::Along);
  CHECK(DriveHoldOf(Playing(true, true, 3.1f)).what == DriveHold::Start);
  DriveTick unread = Playing(true, true);
  unread.read = false;
  CHECK(DriveHoldOf(unread).what == DriveHold::Start);
}

// The drive has stopped and the film plays on: the vehicle comes the last of the way, for a second and a
// half at most, and is then held as it came to rest.
void TestItIsLetArriveAndThenHeldAsItCameToRest() {
  DriveTick tick = Playing(false, true, 0.12f, 0.07f);
  DriveHeld held = DriveHoldOf(tick);
  CHECK(held.what == DriveHold::Arrive);
  CHECK(held.arriving == 1);
  int ticks = 0;
  while (held.what == DriveHold::Arrive && ticks < 200) {
    tick.arriving = held.arriving;
    held = DriveHoldOf(tick);
    ++ticks;
  }
  CHECK(ticks == kDriveArriveTicks);
  CHECK(held.what == DriveHold::HoldAsIs);
  // Arrived: held at once.
  CHECK(DriveHoldOf(Playing(false, true, 0.02f, 0.07f)).what == DriveHold::HoldAsIs);
  // A film that goes round from the end of a drive to where it stood before it: put there and held, not let arrive.
  CHECK(DriveHoldOf(Playing(false, true, 2.9f)).what == DriveHold::Arrive);
  CHECK(DriveHoldOf(Playing(false, true, 50.0f)).what == DriveHold::Put);
  CHECK(DriveHoldOf(Playing(false, true, 0.1f, 6.0f)).what == DriveHold::Put);
}

// In the game, 2026-12-16: a car at the end of its drive rode 7 cm lower on the road than the drive's
// figure for its height, and stood up by as much when it was put there. It stays as it came to rest.
void TestTheHeightItCameToRestAtIsKept() {
  CHECK(DriveHoldOf(Playing(false, true, 0.018f, 0.067f)).what == DriveHold::HoldAsIs);
  // And stays so, tick after tick, while the film has it at that pose: playing on, and stopped.
  DriveTick after = Playing(false, false, 0.018f, 0.067f);
  after.as_is = true;
  after.same_pose = true;
  CHECK(DriveHoldOf(after).what == DriveHold::StayAsIs);
  after.film_moves = false;
  CHECK(DriveHoldOf(after).what == DriveHold::StayAsIs);
  // The film has it somewhere else (the playhead was moved): put there.
  after.same_pose = false;
  after.across = 12.0f;
  CHECK(DriveHoldOf(after).what == DriveHold::Put);
}

// In the game, 2026-12-29: a truck recorded lying on its nose did not land on its mark, was stood there upright, and hung there
// level in the air for the whole of the first play: only its place was asked for. It is put as the drive has it lie, played or not,
// once; one the game has otherwise all the same is put a few times and then left.
void TestOneThatWasStoodUprightIsPutAsItLies() {
  for (const float leans : {0.05f, 0.7f, 3.1f}) {   // on a kerb, on its nose, on its roof
    for (const bool plays : {true, false}) {
      DriveTick tick = Playing(false, false);
      tick.film_moves = plays;
      tick.leans = leans;
      CHECK(DriveHoldOf(tick).what == DriveHold::Put);
      tick.put_so = 1;
      tick.leans = 0.002f;   // as the game reads it back
      CHECK(DriveHoldOf(tick).what == DriveHold::Stay);
      tick.leans = leans;    // it did not take it
      int puts = 0;
      for (tick.put_so = 0; tick.put_so < 1000 && DriveHoldOf(tick).what == DriveHold::Put; ++tick.put_so) ++puts;
      CHECK(puts == kDriveLiesPuts);
      tick.across = 0.5f;    // the film has it somewhere else
      CHECK(DriveHoldOf(tick).what == DriveHold::Put);
    }
  }
  // Held as it came to rest out of its drive it keeps the lean its springs gave it.
  DriveTick rests = Playing(false, false, 0.01f, 0.05f);
  rests.as_is = rests.same_pose = true;
  rests.leans = 0.2f;
  CHECK(DriveHoldOf(rests).what == DriveHold::StayAsIs);
}

void TestAFilmStoppedInADriveHoldsTheVehicle() {
  DriveTick close_to = Playing(true, true, 0.09f, 0.05f);
  close_to.film_moves = false;
  CHECK(DriveHoldOf(close_to).what == DriveHold::HoldAsIs);
  DriveTick away = Playing(true, true, 1.0f, 0.05f);
  away.film_moves = false;
  CHECK(DriveHoldOf(away).what == DriveHold::Put);
  DriveTick high = Playing(true, true, 0.05f, 0.5f);
  high.film_moves = false;
  CHECK(DriveHoldOf(high).what == DriveHold::Put);
}

void TestADriveRollsWhenItHasSpeedOrTurn() {
  const float still[3] = {0, 0, 0};
  const float creeping[3] = {0.005f, 0, 0.005f};
  const float going[3] = {-6.7f, 0, -4.3f};
  CHECK(!DriveRolls(still, 0));
  CHECK(!DriveRolls(creeping, 0));
  CHECK(DriveRolls(going, 0));
  CHECK(DriveRolls(still, 0.5f));
  CHECK(DriveRolls(still, -0.5f));
}

// In the game, 2026-12-16: a Banshee stood for 65 ticks into its drive while the drive's speed was given to
// it every tick (the game had it at that speed after the call and at none a tick later), was put after its
// drive when it was 3 m behind, three times over, and then went. It stood inside another Banshee that could
// not be seen: one the character had sat in, hidden and kept by a reload and brought back up by the drive's
// own hold. A vehicle the game leaves standing is put along its drive each tick, so it is where the film
// has it whatever holds it.
void TestAVehicleTheGameLeavesStandingIsPutAlongItsDrive() {
  DriveTick tick = Playing(true, true, 0.3f);
  tick.stands = true;
  tick.drive_speed = 6.0f;
  CHECK(DriveHoldOf(tick).what == DriveHold::Start);
  // In the game's physics it has the speed it was given: taken along by speed, its wheels turning.
  tick.stands = false;
  CHECK(DriveHoldOf(tick).what == DriveHold::Along);
  // Where the drive has it already: no need to put it.
  tick.stands = true;
  tick.across = 0.001f;
  CHECK(DriveHoldOf(tick).what == DriveHold::Along);
  // And a drive that stands is the other rules' matter.
  DriveTick standing = Playing(false, true, 0.01f);
  standing.stands = true;
  CHECK(DriveHoldOf(standing).what == DriveHold::HoldAsIs);
}

// In the game, 2026-12-22: under a recorded burnout, which creeps and turns on the spot, a car the game left standing fell
// 27 cm and 6 degrees behind, for the drive was never fast enough to have it put. It is moved along over the ground from the
// first millimetres, by its place or by the way it faces, and keeps the height and the lean it stands with.
void TestACarThatCreepsAndStandsIsMovedAlong() {
  DriveTick tick = Playing(true, true, 0.01f);
  tick.stands = true;
  tick.drive_speed = 0.1f;
  CHECK(DriveHoldOf(tick).what == DriveHold::Nudge);
  tick.across = 0.001f;
  CHECK(DriveHoldOf(tick).what == DriveHold::Along);
  tick.turned = -0.01f;
  CHECK(DriveHoldOf(tick).what == DriveHold::Nudge);
  // One that takes its speed is the game's, however slow the drive.
  tick.stands = false;
  tick.across = 0.03f;
  CHECK(DriveHoldOf(tick).what == DriveHold::Along);
}

// In the game, 2026-12-16: a Como on the river, its drive going 6 m/s, was at 0.1 to 0.4 m/s a tick after it
// was given its speed, with the camera 40 m or more away (the game anchors a boat that far off), fell 3 m
// behind and was put after its drive, again and again. A boat that keeps less than half of what it was given
// is left standing; a car is left standing only when it has nothing.
void TestABoatTheGameAnchorsIsLeftStanding() {
  CHECK(DriveLeftStanding(0.0f, 6.0f, false));
  CHECK(!DriveLeftStanding(0.3f, 6.0f, false));   // a car slowed by a kerb is still the game's
  CHECK(DriveLeftStanding(0.3f, 6.0f, true));
  CHECK(DriveLeftStanding(2.9f, 6.0f, true));
  CHECK(!DriveLeftStanding(5.97f, 6.27f, true));  // what one near the camera had
  CHECK(!DriveLeftStanding(0.3f, 0.4f, true));    // a drive that has only just set off
  CHECK(DriveLeftStanding(0.01f, 0.0f, true));
}

// Paused in a drive and played on: from where it was held, as high and as leaning as the game has it. Put onto the
// drive's own figures for those first, it hopped at every play.
void TestAPausedVehicleGoesOnFromWhereItIsHeld() {
  DriveTick tick = Playing(true, false, 0.01f, 0.07f);
  tick.as_is = true;
  CHECK(DriveHoldOf(tick).what == DriveHold::Along);
  tick.across = 1.0f;   // the playhead was moved while it stood
  CHECK(DriveHoldOf(tick).what == DriveHold::Start);
  tick.across = 0.01f;
  tick.as_is = false;
  CHECK(DriveHoldOf(tick).what == DriveHold::Start);
}

// On its drive as a frame begins, a vehicle is told the drive's own speed and nothing more; off it, more toward it, and
// never so much that the longest step of the game's takes it past.
void TestWhatAVehicleIsTold() {
  const float from[3] = {10, 2, -4}, turn[3] = {0, 0, 1.0f}, velocity[3] = {6, 0, -8};
  const DriveTold on = DriveTell(from, turn, from, turn, velocity, 0.3f);
  for (int i = 0; i < 3; ++i) CHECK_NEAR(on.velocity[i], velocity[i], 1e-6);
  CHECK_NEAR(on.spin[2], 0.3f, 1e-6);
  for (const float off : {0.01f, 0.05f, 0.2f, 1.0f, 2.9f}) {
    const float at[3] = {from[0] - off, from[1], from[2]};
    const DriveTold back = DriveTell(at, turn, from, turn, velocity, 0);
    const float gained = (back.velocity[0] - velocity[0]) / 15.0f;   // in the longest step
    CHECK(gained > 0.25f * off && gained <= off);
  }
  const float past[3] = {0, 0, 1.2f};
  const float gained = DriveTell(from, past, from, turn, velocity, 0).spin[2] / 15.0f;
  CHECK(gained < 0 && gained >= -0.2f);
}

// How far one lies from another, all in all.
float Apart(const float a[3], const float b[3]) {
  float turn[3];
  TurnBetween(a, b, turn);
  return std::sqrt(turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2]);
}

void TestTheAnglesOfAnAttitude() {
  for (float pitch = -1.5f; pitch < 1.55f; pitch += 0.25f) {
    for (float bank = -3.0f; bank < 3.1f; bank += 0.5f) {
      for (float heading = -3.0f; heading < 3.1f; heading += 0.5f) {
        float q[4], h = 0, p = 0, b = 0;
        VehicleAttitude(heading, pitch, bank, q);
        AngleOfAttitude(q, &h, &p, &b);
        const float was[3] = {pitch, bank, heading}, is[3] = {p, b, h};
        CHECK(Apart(was, is) < 2e-3f);
        CHECK_NEAR(p, pitch, 1e-3);
      }
    }
  }
  // Upright, a turn is its heading's; the nose up about its right side, its right side down about its nose.
  const float level[3] = {0, 0, 0}, left[3] = {0, 0, 0.2f}, rises[3] = {0.2f, 0, 0}, leans[3] = {0, 0.2f, 0};
  float turn[3];
  TurnBetween(level, left, turn);
  CHECK(std::fabs(turn[0]) < 1e-5f && std::fabs(turn[1]) < 1e-5f && std::fabs(turn[2] - 0.2f) < 1e-5f);
  TurnBetween(level, rises, turn);
  CHECK(std::fabs(turn[0] - 0.2f) < 1e-5f && std::fabs(turn[1]) < 1e-5f && std::fabs(turn[2]) < 1e-5f);
  TurnBetween(level, leans, turn);
  CHECK(std::fabs(turn[0]) < 1e-5f && std::fabs(turn[1] - 0.2f) < 1e-5f && std::fabs(turn[2]) < 1e-5f);
  // Half the way over its roof is on its roof, not upright.
  const float before[3] = {0, 3.0f, 1}, after[3] = {0, -3.0f, 1};
  float half[3];
  AttitudeBetween(before, after, 0.5, half);
  CHECK(std::fabs(std::fabs(half[1]) - 3.14159f) < 1e-3f && std::fabs(half[2] - 1) < 1e-3f);
  // Over its nose: its heading and its lean change by a half turn, and it has hardly turned.
  const float down[3] = {-1.5f, 0, 0.5f};
  const float over[3] = {-1.5f, 3.14159265f, 0.5f - 3.14159265f};
  AttitudeBetween(down, over, 0.5, half);
  CHECK(Apart(down, over) < 0.15f && Apart(down, half) < 0.075f);
}

// A vehicle that rolls over on its drive, sideways and over its nose, lies as the drive has it in every frame.
void TestOneThatRollsOver() {
  for (const bool over_its_nose : {false, true}) {
    const auto lies = [over_its_nose](float t, float out[3]) {
      const float set_off[3] = {0.05f, 0, 1.0f};
      const float by = 4.0f * t;
      const float turn[3] = {over_its_nose ? -by * std::cos(1.0f) : -by * std::sin(1.0f),
                             over_its_nose ? -by * std::sin(1.0f) : by * std::cos(1.0f), 0.2f * t};
      TurnedBy(set_off, turn, out);
    };
    float turn[3], most = 0, now = 0;
    lies(0, turn);
    const float place[3] = {0, 0, 0}, velocity[3] = {0, 0, 0};
    for (int i = 0; i < 90; ++i) {
      const float seconds = i % 5 == 2 ? 1.0f / 20 : 1.0f / 40;
      float here[3], next[3], turning[3];
      lies(now, here);
      lies(now + 1.0f / 40, next);
      most = std::fmax(most, Apart(turn, here));
      TurnBetween(here, next, turning);
      for (float& part : turning) part *= 40;
      const float spin = Tumbles(here) ? turning[2] : std::remainder(next[2] - here[2], 6.28318531f) * 40;
      const DriveTold told = DriveTell(place, turn, place, here, velocity, spin, turning);
      const float by[3] = {told.spin[0] * seconds, told.spin[1] * seconds, told.spin[2] * seconds};
      float on[3];
      TurnedBy(turn, by, on);
      std::copy(on, on + 3, turn);
      now += seconds;
    }
    CHECK(most < 0.2f);   // the frame that lasts twice as long as the one it was told for takes it 0.1 on
  }
  // It ends on the side the drive has it on: where the game laid it otherwise it is put.
  DriveTick tick;
  tick.film_moves = false;
  tick.was_taken = tick.read = true;
  tick.across = 0.1f;
  tick.leans = 1.5f;
  CHECK(DriveHoldOf(tick).what == DriveHold::Put);
  tick.leans = 0.05f;
  CHECK(DriveHoldOf(tick).what == DriveHold::HoldAsIs);
}

// A frame the film could not be asked in: on at the speed it had, round its bend, whole turns taken off its heading.
void TestADriveGoesOnThroughAFrameWithoutTheFilm() {
  float place[3] = {1, 2, 3}, heading = 3.1f;
  float velocity[3] = {10, 0, -20};
  DriveGoesOn(place, &heading, velocity, 0, 0.1f);
  CHECK_NEAR(place[0], 2, 1e-6);
  CHECK_NEAR(place[1], 2, 1e-6);
  CHECK_NEAR(place[2], 1, 1e-6);
  CHECK_NEAR(heading, 3.1, 1e-6);
  CHECK(velocity[0] == 10 && velocity[2] == -20);
  // Round a circle of 10 m, nose first, half a turn in 40 frames: at its other side, going back.
  float at[3] = {0, 0, 0}, faces = 0, goes[3] = {0, 1, -10};
  for (int i = 0; i < 40; ++i) DriveGoesOn(at, &faces, goes, 1.0f, 3.14159265f / 40);
  CHECK_NEAR(at[0], -20, 0.02);
  CHECK_NEAR(at[1], 3.14159265, 1e-4);
  CHECK_NEAR(at[2], 0, 0.02);
  CHECK_NEAR(goes[0], 0, 1e-3);
  CHECK_NEAR(goes[2], 10, 1e-3);
  CHECK_NEAR(std::fabs(faces), 3.14159265, 1e-4);
  float round[3] = {0, 0, 0}, nose = 0.4f, speed[3] = {-10 * std::sin(0.4f), 0, -10 * std::cos(0.4f)};
  DriveGoesOn(round, &nose, speed, 0.7f, 0.5f);
  CHECK_NEAR(speed[0], -10 * std::sin(nose), 1e-4);   // it goes where its nose points, as before
  CHECK_NEAR(speed[2], -10 * std::cos(nose), 1e-4);
}

// The game's tyres take part of what a vehicle is told: up to so many metres a second and radians a second, in the
// direction it goes (all of a speed under that).
void TyresTake(float velocity[2], float* spin, float speed, float turn) {
  const float goes = std::hypot(velocity[0], velocity[1]);
  for (int i = 0; i < 2 && goes > 0; ++i) velocity[i] *= std::fmax(0.0f, 1 - speed / goes);
  *spin -= std::copysign(std::fmin(std::fabs(*spin), turn), *spin);
}

// Measured on a recorded drift, 2026-12-22: 7 cm off its drive for as long as it went round, and 2.7 degrees.
void TestWhatTheTyresTakeIsMadeGood() {
  for (const bool learns : {false, true}) {
    // Round a circle of 3 m at 1.2 m/s, its nose 40 degrees into it.
    float at[3] = {3, 0, 0}, heading = 0.7f, most = 0, most_turn = 0;
    DriveLoss loss;
    for (int i = 0; i < 300; ++i) {
      const float dt = i % 7 == 3 ? 1.0f / 15 : 1.0f / 30, t = static_cast<float>(i) / 30, next = 1.0f / 30, round = -0.4f;
      static float now = 0;
      if (i == 0) now = 0;
      const float a = round * now, b = round * (now + next);
      const float place[3] = {3 * std::cos(a), 0, -3 * std::sin(a)}, turn[3] = {0, 0, std::remainder(0.7f + a, 6.28318531f)};
      const float velocity[3] = {(3 * std::cos(b) - place[0]) / next, 0, (-3 * std::sin(b) - place[2]) / next};
      if (t > 3) most = std::fmax(most, std::hypot(at[0] - place[0], at[2] - place[2]));
      if (t > 3) most_turn = std::fmax(most_turn, std::fabs(std::remainder(heading - turn[2], 6.28318531f)));
      const float turns[3] = {0, 0, heading};
      DriveTold told = DriveTell(at, turns, place, turn, velocity, round);
      if (learns) {
        loss.AddTo(&told, heading);
        loss.Told(told, at, heading);
      }
      float made[2] = {told.velocity[0], told.velocity[2]}, spin = told.spin[2];
      TyresTake(made, &spin, 0.6f, 0.28f);
      at[0] += made[0] * dt;
      at[2] += made[1] * dt;
      heading = std::remainder(heading + spin * dt, 6.28318531f);
      loss.Learn(at, heading, dt);
      now += dt;
    }
    if (learns) CHECK(most < 0.01f && most_turn < 0.01f);
    else CHECK(most > 0.06f && most_turn > 0.04f);
  }
  // Against a wall it is told no more than so much on top, and nothing once it was put elsewhere.
  DriveLoss loss;
  DriveTold told;
  told.velocity[2] = -8;
  told.spin[2] = 4;
  const float at[3] = {0, 0, 0};
  for (int i = 0; i < 100; ++i) {
    loss.Told(told, at, 0);
    loss.Learn(at, 0, 0.033f);
  }
  DriveTold more;
  loss.AddTo(&more, 0);
  CHECK_NEAR(more.velocity[2], -DriveLoss::kMostSpeed, 1e-4);
  CHECK_NEAR(more.velocity[0], 0, 1e-4);
  CHECK_NEAR(more.spin[2], DriveLoss::kMostSpin, 1e-4);
  // Turned a quarter to its left, the same loss is along its nose there.
  DriveTold turned;
  loss.AddTo(&turned, 1.57079633f);
  CHECK_NEAR(turned.velocity[0], -DriveLoss::kMostSpeed, 1e-4);
  CHECK_NEAR(turned.velocity[2], 0, 1e-4);
  loss.Forget();
  DriveTold none;
  loss.AddTo(&none, 0);
  CHECK(none.velocity[2] == 0 && none.spin[2] == 0);
  // A film at a tenth of its speed, 3 ms a tick: learnt from a few of them together, and as much.
  DriveLoss slow;
  float goes[3] = {-7086, 0, 6250};
  for (int i = 0; i < 200; ++i) {
    slow.Told(told, goes, 0);
    goes[2] += (told.velocity[2] + 0.6f) * 0.0033f;
    slow.Learn(goes, 0, 0.0033f);
  }
  DriveTold slowly;
  slow.AddTo(&slowly, 0);
  CHECK_NEAR(slowly.velocity[2], -0.6, 0.1);
  // Put in the middle of them: that way was none of its own.
  slow.Told(told, goes, 0);
  goes[2] += (told.velocity[2] + 0.6f) * 0.0033f;
  slow.Learn(goes, 0, 0.0033f);
  goes[2] += 0.1f;
  slow.Put();
  slow.Told(told, goes, 0);
  for (int i = 0; i < 4; ++i) {
    goes[2] += (told.velocity[2] + 0.6f) * 0.0033f;
    slow.Learn(goes, 0, 0.0033f);
    slow.Told(told, goes, 0);
  }
  DriveTold as_before;
  slow.AddTo(&as_before, 0);
  CHECK_NEAR(as_before.velocity[2], -0.6, 0.1);
  // The world stood: nothing is learnt from a vehicle that did not go.
  loss.Told(told, at, 0);
  loss.Learn(at, 0, 1e-6f);
  loss.AddTo(&none, 0);
  CHECK(none.velocity[2] == 0);
}

// As the Emerus came down on 2026-12-22, a tick a 30th of a second: it hung for 0.8 s, fell 15 cm, went 6 cm into its
// springs and rocked. It was held in the middle of that.
void TestACarIsDownOnceItStandsStill() {
  constexpr float kTick = 1.0f / 30;
  const auto height = [](float seconds) {
    if (seconds < 0.8f) return 0.4462f;
    const float since = seconds - 0.8f;
    const float fallen = 0.4462f - 4.9f * since * since;
    const float rests = 0.27f, rocks = 0.045f * std::exp(-3.0f * (since - 0.18f)) * std::cos(12.0f * (since - 0.18f));
    return since < 0.18f ? fallen : rests + rocks;
  };
  VehicleFall fall;
  fall.Begin(0.4462f);
  float at = 0;
  while (!fall.Over() && at < 10) {
    fall.Tick(1e-6, 0.4462f);   // a tick in which the world stands says nothing
    at += kTick;
    fall.Tick(kTick, height(at));
  }
  CHECK(fall.fell() && at > 1.8f && at < VehicleFall::kLongest);
  CHECK_NEAR(height(at), 0.27, 0.001);
  // Were another car found under it every second, it would still come down.
  FallsAgain again;
  double since = 0, all = 0;
  fall.Begin(0.4462f);
  for (int i = 1; !fall.Over() && all < 60; ++i) {
    all += kTick;
    since += kTick;
    fall.Tick(kTick, height(static_cast<float>(since)));
    if (i % 30 == 0 && again.Once()) {
      fall.Begin(0.4462f);
      since = 0;
    }
  }
  CHECK(fall.Over() && all < 8);
  // One the game does not let fall, however often it is asked while the world stands.
  fall.Begin(0.4462f);
  for (int i = 0; i < 1000; ++i) fall.Tick(1e-6, 0.4462f);
  CHECK(!fall.Over());
  for (int i = 0; i < 46; ++i) fall.Tick(kTick, 0.4462f);
  CHECK(fall.Over() && !fall.fell());
  // On the waves it never stands still: taken after a while.
  fall.Begin(1.0f);
  for (int i = 0; i < 121; ++i) fall.Tick(kTick, 0.1f * std::sin(static_cast<float>(i) * 0.2f));
  CHECK(fall.Over() && fall.fell());
}

}  // namespace

int main() {
  TestTheAnglesOfAnAttitude();
  TestOneThatRollsOver();
  TestACarIsDownOnceItStandsStill();
  TestWhatTheTyresTakeIsMadeGood();
  TestAPausedVehicleGoesOnFromWhereItIsHeld();
  TestWhatAVehicleIsTold();
  TestADriveGoesOnThroughAFrameWithoutTheFilm();
  TestABoatTheGameAnchorsIsLeftStanding();
  TestAVehicleIsHeldWhileItsDriveStands();
  TestAVehicleLeftBehindIsPutOnItsDrive();
  TestItIsLetArriveAndThenHeldAsItCameToRest();
  TestTheHeightItCameToRestAtIsKept();
  TestOneThatWasStoodUprightIsPutAsItLies();
  TestAFilmStoppedInADriveHoldsTheVehicle();
  TestADriveRollsWhenItHasSpeedOrTurn();
  TestACarThatCreepsAndStandsIsMovedAlong();
  TestAVehicleTheGameLeavesStandingIsPutAlongItsDrive();
  return test::Finish("drive_hold_tests");
}
