#pragma once

// What is done with a vehicle on a drive in one tick of the game (src/plugin/vehicles.cpp TakeAlong):
// the decisions alone, apart from the game, so that they can be tested. The game's physics carry a
// vehicle along its drive (its wheels turn, its springs work); between the times it goes it is held.

#include <cmath>

namespace gta6d {

// A drive goes at this moment when it has this much speed (metres a second, the three parts added) or
// turn (radians a second).
constexpr float kDriveRollsSpeed = 0.02f;
constexpr float kDriveRollsSpin = 0.01f;
// A vehicle further than this from where its drive has it is put there, with the drive's speed.
constexpr float kDrivePutBackBeyond = 3.0f;
// A drive that has just stopped under a film that plays on: the vehicle is given this many ticks to come
// as near as this (over the ground) to where the drive ends, before it is held.
constexpr float kDriveArrived = 0.03f;
constexpr int kDriveArriveTicks = 45;
// A vehicle that stops out of a drive this near to where the drive has it (over the ground, and in
// height) is held as it came to rest, not put there.
constexpr float kDriveAsIsAcross = 0.25f;
constexpr float kDriveAsIsUp = 0.3f;
// One that was not taken along stays where it stands when it is this near (metres, all three ways).
constexpr float kDriveStands = 0.005f;
// A vehicle the game leaves standing: it takes a speed and has lost it a tick later, as one did that stood
// inside another the eye could not see (src/plugin/vehicles.cpp, Sink). Left to the other rules it fell 3 m
// behind, was put after its drive, and fell behind again. One that has no more speed than this a tick after
// it was given one, under a drive that goes this fast and has left it this far behind, is put along its
// drive tick by tick: it is where the film has it, though its wheels do not turn while that lasts.
constexpr float kDriveStandsSpeed = 0.02f;
constexpr float kDriveLeftSpeed = 0.5f;
constexpr float kDriveLeftBehind = 0.05f;
// The game anchors a boat that has no one aboard and is more than some 40 m from the camera: it takes no
// speed (a Como given 5 m/s every tick was at 0.2 a tick later, and slowing, with the camera 40 m away; at
// 13 m it was at 5.0 every tick, 2026-12-16), though it is left the little it had. A boat that has less
// than this share of the speed it was given a tick ago is left standing.
constexpr float kDriveAnchoredShare = 0.5f;

// Whether the game left a vehicle standing: its speed a tick after it was given `given` (metres a second).
inline bool DriveLeftStanding(float speed, float given, bool afloat) {
  return speed < kDriveStandsSpeed || (afloat && speed < kDriveAnchoredShare * given);
}

inline bool DriveRolls(const float velocity[3], float spin) {
  return std::fabs(velocity[0]) + std::fabs(velocity[1]) + std::fabs(velocity[2]) > kDriveRollsSpeed || std::fabs(spin) > kDriveRollsSpin;
}

struct DriveTick {
  bool film_moves = false;    // the film plays, or a video of it is made
  bool drive_rolls = false;   // the drive itself goes at this moment (DriveRolls)
  bool was_taken = false;     // the vehicle was taken along a tick ago
  bool read = false;          // where the vehicle is is known
  float across = 0;           // how far it is from where the drive has it, over the ground
  float up = 0;               // and in height, without a sign
  int arriving = 0;           // ticks it has been let arrive so far
  bool as_is = false;         // it is held as it came to rest out of a drive...
  bool same_pose = false;     // ...for the very place and turn the drive has now
  bool stands = false;        // the game's own speed for it is none, a tick after it was given one
  float drive_speed = 0;      // how fast the drive goes over the ground at this moment
};

enum class DriveHold {
  Start,      // put where the drive has it, with the drive's speed: it sets off, it was left behind, or
              // the game takes no speed from it
  Along,      // given the drive's speed and more toward where it should be by now
  Arrive,     // the same while the drive stands: it comes to where the drive ended
  HoldAsIs,   // held where it came to rest (not moved)
  StayAsIs,   // already held so, for this pose: nothing
  Put,        // put exactly where the drive has it, and held
  Stay,       // already there and held: nothing
};

struct DriveHeld {
  DriveHold what = DriveHold::Stay;
  int arriving = 0;   // for the next tick
};

inline DriveHeld DriveHoldOf(const DriveTick& tick) {
  DriveHeld out;
  const float off = std::sqrt(tick.across * tick.across + tick.up * tick.up);
  bool stands = !tick.film_moves;
  if (tick.film_moves && !tick.drive_rolls) {
    // The film plays and the drive stands (before it sets off, between two drives, after its end).
    // Left to the game here a vehicle comes to rest, and one at rest takes no velocity: a car that had
    // stood a second under a playing film stayed where it was when its drive set off, and was put
    // after it three metres on, again and again (2026-12-16).
    if (tick.was_taken && tick.read && tick.across > kDriveArrived && tick.arriving < kDriveArriveTicks) {
      out.what = DriveHold::Arrive;
      out.arriving = tick.arriving + 1;
      return out;
    }
    stands = true;
  }
  if (stands) {
    // Out of a drive it is held as it came to rest: how high it rides and how it leans on the road are
    // the game's physics', and the drive's own figures for them are only near (a car put on them at the
    // end of its drive stood up 7 cm, 2026-12-16). So it stays until the film has it somewhere else.
    const bool close_by = tick.read && tick.up < kDriveAsIsUp && tick.across < kDriveAsIsAcross;
    if (tick.was_taken && close_by) out.what = DriveHold::HoldAsIs;
    else if (tick.as_is && tick.same_pose) out.what = DriveHold::StayAsIs;
    else out.what = tick.was_taken || !tick.read || off > kDriveStands ? DriveHold::Put : DriveHold::Stay;
    return out;
  }
  const bool left_standing = tick.stands && tick.drive_speed > kDriveLeftSpeed && off > kDriveLeftBehind;
  out.what = !tick.read || off > kDrivePutBackBeyond || !tick.was_taken || left_standing ? DriveHold::Start : DriveHold::Along;
  return out;
}

}  // namespace gta6d
