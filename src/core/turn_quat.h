#pragma once

// A turn as a quaternion, and a turn after some seconds of a spin. The turn from one attitude to another is TurnBetween
// (core/vehicle_kinds.h).
//
// Turns are rise, lean, heading (radians) as the game has them (its rotation order 2). Spins and the axes are the game's
// world: x and y over the ground, z up.

#include <cmath>

namespace gta6d {

struct TurnQuat {
  double x = 0, y = 0, z = 0, w = 1;
};

inline TurnQuat operator*(const TurnQuat& a, const TurnQuat& b) {
  return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
          a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

inline TurnQuat TurnQuatOf(const float turn[3]) {
  const double r = turn[0] * 0.5, l = turn[1] * 0.5, h = turn[2] * 0.5;
  return TurnQuat{0, 0, std::sin(h), std::cos(h)} * TurnQuat{std::sin(r), 0, 0, std::cos(r)} *
         TurnQuat{0, std::sin(l), 0, std::cos(l)};
}

inline void TurnOfQuat(const TurnQuat& q, float turn[3]) {
  const double up = 2 * (q.y * q.z + q.w * q.x);   // the nose's height
  turn[0] = static_cast<float>(std::asin(up > 1 ? 1 : up < -1 ? -1 : up));
  turn[1] = static_cast<float>(std::atan2(-2 * (q.x * q.z - q.w * q.y), 1 - 2 * (q.x * q.x + q.y * q.y)));
  turn[2] = static_cast<float>(std::atan2(-2 * (q.x * q.y - q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z)));
}

// `turn` after `seconds` of the spin.
inline void TurnOn(float turn[3], const float spin[3], float seconds) {
  const double rate = std::sqrt(static_cast<double>(spin[0]) * spin[0] + static_cast<double>(spin[1]) * spin[1] +
                                static_cast<double>(spin[2]) * spin[2]);
  if (!(rate * std::fabs(seconds) > 1e-9)) return;
  const double half = rate * seconds * 0.5, by = std::sin(half) / rate;
  TurnOfQuat(TurnQuat{spin[0] * by, spin[1] * by, spin[2] * by, std::cos(half)} * TurnQuatOf(turn), turn);
}

}  // namespace gta6d
