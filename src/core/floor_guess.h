#pragma once

// Where a line into the world meets a floor of a known height.
//
// The game says where a line meets the ground, but only on its script thread and a frame later than
// the editor asks. A line whose answer has not come yet is answered with this: where it crosses the
// height of the last ground the game found. On a floor that is the floor itself, which a guess from
// the camera's own height is not (regression, 2026-12-15: an actor put down in such a frame stood
// 29 cm under the floor).
//
// And where it meets a water's surface, which the game's lines do not stop at.

namespace gta6d {

// The point of the line from `from` to `to` (x, y up, z) at the height `floor`. False when the line
// runs level, or does not reach that height between its ends.
inline bool CrossesFloor(const float from[3], const float to[3], float floor, float hit[3]) {
  const float fall = to[1] - from[1];
  if (fall > -1e-4f && fall < 1e-4f) return false;
  const float along = (floor - from[1]) / fall;
  if (!(along >= 0.0f && along <= 1.0f)) return false;
  hit[0] = from[0] + (to[0] - from[0]) * along;
  hit[1] = floor;
  hit[2] = from[2] + (to[2] - from[2]) * along;
  return true;
}

// The game's lines go through water. One that met the ground at `end` (where it ends, when it met nothing)
// with a water's surface at `surface` over that ground went into the water there: it stops at the surface,
// when it came from above it.
inline bool MeetsWater(const float from[3], const float end[3], float surface, float hit[3]) {
  if (!(from[1] > surface && end[1] < surface)) return false;
  return CrossesFloor(from, end, surface, hit);
}

// From where a line of sight met something (`hit`, its direction of length one), a little back along it and straight down: on
// a floor that is the floor itself, on a wall the floor at its foot.
inline constexpr float kFootBack = 0.15f, kFootFromAbove = 0.25f, kFootDepth = 60.0f;
inline void LineToFoot(const float hit[3], const float direction[3], float from[3], float to[3]) {
  for (int i = 0; i < 3; ++i) from[i] = to[i] = hit[i] - direction[i] * kFootBack;
  from[1] += kFootFromAbove;
  to[1] -= kFootDepth;
}

}  // namespace gta6d
