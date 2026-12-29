#pragma once

// Somebody far from the person is moved by the game in only every fifth or sixth frame: they stand where they are and are a
// metre on in the next frame, six times a second. Walked as recorded they hop. The places are right, only the standing between
// them is not: without it the line from place to place goes at the speed they went at.

#include <vector>

#include "core/walk_plan.h"

namespace gta6d {

inline constexpr double kFarStandsFor = 0.3;    // seconds in exactly one place that are no standing, at most
inline constexpr float kFarSteps = 0.03f;       // metres they go before it and after it, at least

// The samples without those in which somebody only waited for the game to move them: the first of each such standing stays, and
// the last one of all. For one whose body has no movement of its own (OtherTrack::movement): that has the same steps, and the
// two belong together.
std::vector<BodySample> WithoutFarSteps(const std::vector<BodySample>& samples);

}  // namespace gta6d
