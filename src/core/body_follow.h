#pragma once

// Whom a recording follows when more people are near than there are places: the nearest, but nobody loses a place to one
// who is only a little nearer, for every change is a gap in how someone moved.

#include <cstddef>
#include <vector>

namespace gta6d {

inline constexpr float kFollowNearer = 1.5f;    // so many times nearer ...
inline constexpr float kFollowMetres = 2.0f;    // ... and so much more takes another's place

// `distance`: metres of each, below 0 for one who cannot be followed. `has`: the place each has had up to now, or -1.
// Gives the place each has from now on, or -1.
std::vector<int> PlacesOfTheNearest(const std::vector<float>& distance, const std::vector<int>& has, int places);

// How far somebody is for that. One of the street is not followed while they sit in a vehicle (the game poses them there);
// one who goes with the person (core/recorded_scene.h OtherTrack::with) is always the nearest, on a seat too.
inline float DistanceToFollow(bool seated, bool with, float distance) { return with ? 0.0f : seated ? -1.0f : distance; }

// A film keeps the movement of a limited number of people, and on a long way through a busy street more than that get a
// place for a while.
struct TrackWorth {
  bool cast = false;     // the person's character, one who goes with them or who matters to the scene: never given up for one of the street
  bool free = true;      // has no place now and nothing on its way to it: may be given up at once
  size_t samples = 0;
};
// Which of them to give up for a new one: of those that are free, not of the cast, the one with the fewest samples. -1: none.
int TrackToGiveUp(const std::vector<TrackWorth>& tracks);
// Which of them a film keeps, in their order: the cast first, then those with the most samples.
std::vector<size_t> TracksToKeep(const std::vector<TrackWorth>& tracks, size_t most);

}  // namespace gta6d
