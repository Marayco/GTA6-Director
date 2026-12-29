#pragma once

// Whoever goes with the person has no seat in the vehicle before they were there, nor once it goes on without them.
//
// One of those is looked for on the seats of the vehicle now and then, so one found in the first moments sat there from the start,
// and one nobody sees any more may still be in a vehicle nobody is near. But one who was found on a seat minutes later
// sat in it from the film's first frame, and one the game took away at a cut rode along to its last while the person drove on.
// Nothing here asks the game.

#include <algorithm>
#include <vector>

#include "core/recorded_scene.h"

namespace gta6d {

// When the person, or another who goes with them, was in the vehicle, seconds from the recording's start: then its seats were looked at.
struct Aboard {
  double from = 0, until = 0;
};

// Since when somebody sat there who was first seen in that vehicle, at `found`: not while it was driven without them. Else since it was
// there itself, at `vehicle`. 0: from the start, as whoever was found before `late` was (core/recording.cpp kFoundLate).
inline double OnTheSeatFrom(double found, double vehicle, const std::vector<Aboard>& others, double late) {
  if (found < late) return 0;
  if (std::any_of(others.begin(), others.end(), [&](const Aboard& one) { return one.from < found - late; })) return found;
  const double from = std::min(found, vehicle);
  return from < late ? 0 : from;
}

// Whether the vehicle went on without somebody who was last seen in it at `last`: one of the others was in it after that.
inline bool GoesOnWithout(double last, const std::vector<Aboard>& others) {
  return std::any_of(others.begin(), others.end(), [&](const Aboard& one) { return one.until > last + kOtherMostGap; });
}

}  // namespace gta6d
