#pragma once

// Whoever goes with the person has no seat in the vehicle before they were there, nor once it goes on without them.
//
// One of those is looked for on the seats of the vehicle now and then, so one found in the first moments sat there from the start,
// and one nobody sees any more may still be in a vehicle nobody is near. But one who was found on a seat minutes later
// sat in it from the film's first frame, and one the game took away at a cut rode along to its last while the person drove on.
// Nothing here asks the game.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "core/recorded_scene.h"

namespace gta6d {

// When the person, or another who goes with them, was in the vehicle, seconds from the recording's start: then its seats were looked at.
struct Aboard {
  double from = 0, until = 0;
};

// Whether a cut put the person elsewhere within `about` seconds of `second`: in one step of `way`, where they were, in any order. Getting
// in they come no farther than from beside a long vehicle to its middle, and no faster than anybody runs.
inline constexpr float kToItsMiddle = 6.0f;   // metres
inline bool CutAt(std::vector<BodySample> way, double second, double about) {
  std::sort(way.begin(), way.end(), [](const BodySample& a, const BodySample& b) { return a.seconds < b.seconds; });
  for (size_t i = 1; i < way.size(); ++i) {
    const BodySample &was = way[i - 1], &is = way[i];
    if (is.seconds < second - about || was.seconds > second + about) continue;
    const float went = std::hypot(is.place[0] - was.place[0], is.place[1] - was.place[1], is.place[2] - was.place[2]);
    if (went > kToItsMiddle + kPersonFastest * static_cast<float>(is.seconds - was.seconds)) return true;
  }
  return false;
}

// Whether somebody first seen on a `seat` (their looks there) waited in the vehicle for the person, who came to it: they are in the film
// from when it is, which stands there from its first frame. It stood when they were found, or the person `gets_in` just then.
// Not when a cut put the person there (`way`): nobody knows of them before it.
inline bool WaitedInIt(const std::vector<BodySample>& seat, bool gets_in, const std::vector<BodySample>& way, double late) {
  if (seat.empty()) return false;
  const BodySample& found = seat.front();
  const bool stood = std::all_of(seat.begin(), seat.end(), [&](const BodySample& one) {
    return one.seconds > found.seconds + late ||
           std::hypot(one.place[0] - found.place[0], one.place[1] - found.place[1], one.place[2] - found.place[2]) < kHasNotMoved;
  });
  return (stood || gets_in) && !CutAt(way, found.seconds, late);
}

// Since when somebody sat there who was first seen in that vehicle, at `found`: not while it was driven without them. Else since it was
// there itself, at `vehicle`; or from the start when they `waited` in it and nobody saw it before them. 0: from the start, as whoever was
// found before `late` was (core/recording.cpp kFoundLate).
inline double OnTheSeatFrom(double found, double vehicle, const std::vector<Aboard>& others, double late, bool waited = false) {
  if (found < late) return 0;
  if (std::any_of(others.begin(), others.end(), [&](const Aboard& one) { return one.from < found - late; })) return found;
  if (waited && vehicle >= found - late) return 0;
  const double from = std::min(found, vehicle);
  return from < late ? 0 : from;
}

// Whether the vehicle went on without somebody who was last seen in it at `last`: one of the others was in it after that.
inline bool GoesOnWithout(double last, const std::vector<Aboard>& others) {
  return std::any_of(others.begin(), others.end(), [&](const Aboard& one) { return one.until > last + kOtherMostGap; });
}

}  // namespace gta6d
