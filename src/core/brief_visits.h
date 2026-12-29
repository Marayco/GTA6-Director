#pragma once

// Who was beside the person for a part of a recording alone, when a film has not places for everybody on foot.
//
// They go to those who were around the person for longest (core/recorded_scene.cpp MostAround). Of forty who stood there for ten minutes
// each was worth more than who came in for the last scene, which had the forty in it too: the film had the crowd, and nobody the scene was
// about. So some of the places are for those who were there for a short time, and among them it counts how near they were, not for how
// long.
//
// Nothing here asks the game.

#include <algorithm>
#include <vector>

namespace gta6d {

// How many of so many `places` those have, with `wanting` people for all of them: none while there is a place for everybody.
inline int PlacesOfTheBrief(int places, int wanting) { return wanting > places ? std::max(0, places) / 5 : 0; }

// In how many seconds somebody was there, of how much of them each second had.
inline int SecondsThere(const std::vector<float>& seconds) {
  return static_cast<int>(std::count_if(seconds.begin(), seconds.end(), [](float one) { return one > 0; }));
}

// Whether so many seconds were a short time beside the `usual` one of those who have a place already: less than half of it. Where all came
// by for a minute, as they do in a street, nobody's was. Who only went past for a moment is no visit.
inline constexpr int kMoreThanAMoment = 3;   // seconds
inline bool ThereBriefly(int seconds, double usual) { return seconds >= kMoreThanAMoment && 2 * seconds < usual; }

// What one of those is worth, whose seconds are worth so much together: what one second of it is, but more for ten of them than for three.
inline float WorthOfABriefOne(float worth, int seconds) { return worth / (static_cast<float>(seconds) + 5.0f); }

}  // namespace gta6d
