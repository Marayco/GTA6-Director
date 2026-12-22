#pragma once

// What is done with a vehicle on a drive in one tick of the game (src/plugin/vehicles.cpp TakeAlong):
// the decisions alone, apart from the game, so that they can be tested. The game's physics carry a
// vehicle along its drive (its wheels turn, its springs work); between the times it goes it is held.

#include <cmath>

namespace gta6d {

// How hard a vehicle that is off its drive is pulled back to it: a metre off along the ground adds this
// many metres a second (more once it is some centimetres off: a frame the scripts did not run in, a bump), a metre too
// high or low this many (little: its springs settle its height, and where the drive has it may be some centimetres off
// what they give), a radian off this many radians a second.
constexpr float kDrivePull = 4.0f;
constexpr float kDrivePullFar = 10.0f;
constexpr float kDriveFar = 0.1f;   // metres
constexpr float kDrivePullUp = 1.0f;
constexpr float kDriveTurnPull = 6.0f;

struct DriveTold {
  float velocity[3] = {0, 0, 0};
  float spin[3] = {0, 0, 0};   // about the world's axes
};
// What a vehicle on its drive is told in a frame: the drive's own speed through it (core/drive_plan.h StepAlong), and
// more toward where the drive has it as the frame begins. `at` and `turn` (rise, lean, heading): where the game has it
// then, for its physics move it after the scripts; compared with where the drive has it as the frame ends, a vehicle
// exactly on its drive would be pulled ahead of it by a frame's way.
inline DriveTold DriveTell(const float at[3], const float turn[3], const float from[3], const float from_turn[3],
                           const float velocity[3], float spin) {
  constexpr float kTurn = 6.28318531f;
  DriveTold told;
  const float off = std::hypot(from[0] - at[0], from[2] - at[2]);
  const float pull = off >= kDriveFar ? kDrivePullFar : kDrivePull + (kDrivePullFar - kDrivePull) * off / kDriveFar;
  told.velocity[0] = velocity[0] + pull * (from[0] - at[0]);
  told.velocity[1] = velocity[1] + kDrivePullUp * (from[1] - at[1]);
  told.velocity[2] = velocity[2] + pull * (from[2] - at[2]);
  // The game takes a spin about the world's axes: the nose's rise and the lean are about the vehicle's
  // own, which its heading turns (a spin about the vehicle's axes given as the world's turned one that
  // faced the other way onto its roof, 2026-12-15).
  const float rise = kDriveTurnPull * std::remainder(from_turn[0] - turn[0], kTurn);
  const float lean = kDriveTurnPull * std::remainder(from_turn[1] - turn[1], kTurn);
  const float c = std::cos(turn[2]), n = std::sin(turn[2]);
  told.spin[0] = rise * c - lean * n;
  told.spin[1] = rise * n + lean * c;
  told.spin[2] = spin + kDriveTurnPull * std::remainder(from_turn[2] - turn[2], kTurn);
  return told;
}

// On along a drive at the speed it was last told, `seconds` of the world's: where a vehicle should be by now when the
// film could not be asked (the editor had its lock, or no script ran in a frame).
inline void DriveGoesOn(float place[3], float* heading, const float velocity[3], float spin, float seconds) {
  for (int i = 0; i < 3; ++i) place[i] += velocity[i] * seconds;
  *heading = std::remainder(*heading + spin * seconds, 6.28318531f);
}

// Nobody tells a drive any more (the camera was left, a recording began): it goes on by itself no longer than this, the
// world's seconds, and is held where it is then.
constexpr float kDriveUntoldAtMost = 0.5f;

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
// height) is held with the height and the lean it came to rest with.
constexpr float kDriveAsIsAcross = 0.25f;
constexpr float kDriveAsIsUp = 0.3f;
// In a video's picture the world stands (core/exact_step.h) and a vehicle that goes is where the game's physics left it:
// further than this from its drive (over the ground; the way it faces, radians) it is put on it, as high and as leaning
// as they have it. Nearer it is left: a put is not free for its springs.
constexpr float kDriveShownWithin = 0.005f;
constexpr float kDriveShownTurn = 0.002f;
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

// Whether a vehicle that goes is put on its drive for a picture.
inline bool DriveShownOff(float across, float turned) {
  return across > kDriveShownWithin || std::fabs(turned) > kDriveShownTurn;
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
  HoldAsIs,   // held as it came to rest, over the very place the drive has it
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
  // Held as it came to rest under a paused film that goes on: from there, as high and as leaning as the game has it.
  const bool goes_on = tick.was_taken || (tick.as_is && tick.across < kDriveArrived && tick.up < kDriveAsIsUp);
  out.what = !tick.read || off > kDrivePutBackBeyond || !goes_on || left_standing ? DriveHold::Start : DriveHold::Along;
  return out;
}

}  // namespace gta6d
