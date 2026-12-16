#include "check.h"
#include "core/drive_hold.h"

using namespace gta6d;

namespace {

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
  // A drive that has only just set off is as slow as that itself: nothing is wrong yet.
  tick.stands = true;
  tick.drive_speed = 0.2f;
  CHECK(DriveHoldOf(tick).what == DriveHold::Along);
  // Where the drive has it already: no need to put it.
  tick.drive_speed = 6.0f;
  tick.across = 0.01f;
  CHECK(DriveHoldOf(tick).what == DriveHold::Along);
  // And a drive that stands is the other rules' matter.
  DriveTick standing = Playing(false, true, 0.01f);
  standing.stands = true;
  CHECK(DriveHoldOf(standing).what == DriveHold::HoldAsIs);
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

}  // namespace

int main() {
  TestABoatTheGameAnchorsIsLeftStanding();
  TestAVehicleIsHeldWhileItsDriveStands();
  TestAVehicleLeftBehindIsPutOnItsDrive();
  TestItIsLetArriveAndThenHeldAsItCameToRest();
  TestTheHeightItCameToRestAtIsKept();
  TestAFilmStoppedInADriveHoldsTheVehicle();
  TestADriveRollsWhenItHasSpeedOrTurn();
  TestAVehicleTheGameLeavesStandingIsPutAlongItsDrive();
  return test::Finish("drive_hold_tests");
}
