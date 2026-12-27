#pragma once

// A vehicle's turn taken as a whole. Its rise, lean and heading are three turns one after the other: the lean about its
// nose, the rise about its side, the heading about the world's upright. With the nose far up (a motorcycle on its back
// wheel) the lean and the heading are nearly the same axis, so a small wobble is a large heading and a large lean the other
// way: neither says alone how far the vehicle is from its drive, how fast it turns or which way it slides. The turn from
// one attitude to another about a single axis does, at any attitude.
//
// Turns are rise, lean, heading (radians) as the game has them (its rotation order 2). Spins and the axes are the game's
// world: x and y over the ground, z up. Velocities and places are the director's: y up, z minus the game's y.

#include <cmath>

#include "core/drive_hold.h"
#include "core/turn_quat.h"

namespace gta6d {

// How fast a velocity takes a vehicle to its own right.
inline float SidewaysSpeed(const float velocity[3], const float turn[3]) {
  const TurnQuat q = TurnQuatOf(turn);
  return static_cast<float>((1 - 2 * (q.y * q.y + q.z * q.z)) * velocity[0] - 2 * (q.x * q.y + q.w * q.z) * velocity[2] +
                            2 * (q.x * q.z - q.w * q.y) * velocity[1]);
}

// The nose is up (or down) further than this: the heading alone does not say any more how the vehicle turned, and its back
// wheel is not pushed to break loose, for it stands on it.
constexpr float kRearedUp = 0.35f;

// DriveTell for a vehicle whose attitude is followed as a whole. `turning`: the drive's own spin through the frame
// (DriveStep::turning). `flies`: nothing under it settles its height, so it is held to that as to its place.
inline DriveTold DriveTellWhole(const float at[3], const float turn[3], const float from[3], const float from_turn[3],
                                const float velocity[3], const float turning[3], bool flies) {
  DriveTold told = DriveTell(at, turn, from, turn, velocity, 0);
  if (flies) {
    const float up = from[1] - at[1], off = std::fabs(up);
    const float pull = off >= kDriveFar ? kDrivePullFar : kDrivePull + (kDrivePullFar - kDrivePull) * off / kDriveFar;
    told.velocity[1] = velocity[1] + pull * up;
  }
  float off[3] = {};
  TurnBetween(turn, from_turn, off);
  for (int i = 0; i < 3; ++i) told.spin[i] = turning[i] + kDriveTurnPull * off[i];
  return told;
}

}  // namespace gta6d
