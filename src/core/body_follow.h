#pragma once

// Whom a recording follows when more people are near than there are places: the nearest, but nobody loses a place to one
// who is only a little nearer, for every change is a gap in how someone moved.

#include <vector>

namespace gta6d {

inline constexpr float kFollowNearer = 1.5f;    // so many times nearer ...
inline constexpr float kFollowMetres = 2.0f;    // ... and so much more takes another's place

// `distance`: metres of each, below 0 for one who cannot be followed. `has`: the place each has had up to now, or -1.
// Gives the place each has from now on, or -1.
std::vector<int> PlacesOfTheNearest(const std::vector<float>& distance, const std::vector<int>& has, int places);

}  // namespace gta6d
