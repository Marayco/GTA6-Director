#pragma once

// Who was hurt or knocked over in a take and lay on the ground, told by the take alone, for one whose body movement was
// not recorded. A take has the feet a standing body's height under its middle, so those of one who lies are under the
// ground. Somebody who sits has them there too: what counts is that the feet stood on the ground and came down further
// than they do on a seat, faster than one sits down.

#include <vector>

#include "core/walk.h"

namespace gta6d {

inline constexpr float kFellAtLeast = 0.6f, kFellAtMost = 1.3f;   // metres the feet came down
inline constexpr float kLiesUnder = 0.35f;     // metres the feet are under the ground of one who is shown lying
inline constexpr float kFellOnto = 0.3f;       // metres the ground may be off where it is expected
inline constexpr double kLiesStep = 0.5;       // seconds of the take after which one who crawls is put anew

// A stretch of a take, in its seconds.
struct TakeFall {
  double from = 0;       // the feet are kLiesUnder down
  double lands = 0;      // they have come down
  double until = 0;      // they are back up; past every take for one who does not get up
  float under = 0;       // metres the ground is over the feet there, if it was a fall and no step down
};
// In order. Only the ground tells whether they are falls (`under`).
std::vector<TakeFall> FallsOf(const Walk& walk);
// The one at a second of the take; null for none.
const TakeFall* FallAt(const std::vector<TakeFall>& falls, double seconds);
// How far the feet had come down at a second of the take: Walk::under of what is left of it from there on.
float UnderAt(const Walk& walk, double seconds);
// The second of the take whose place one who lies is shown at: they are not put anew with every frame.
double LiesWhere(const TakeFall& fall, double seconds);

}  // namespace gta6d
