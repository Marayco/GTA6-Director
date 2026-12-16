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

}  // namespace

int main() {
  TestAVehicleIsHeldWhileItsDriveStands();
  TestAVehicleLeftBehindIsPutOnItsDrive();
  TestItIsLetArriveAndThenHeldAsItCameToRest();
  TestTheHeightItCameToRestAtIsKept();
  TestAFilmStoppedInADriveHoldsTheVehicle();
  TestADriveRollsWhenItHasSpeedOrTurn();
  return test::Finish("drive_hold_tests");
}
