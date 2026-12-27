#pragma once

// Recordings in which the picture is not where the person's character is: the game shows a scene of its own somewhere
// else, played by peds of their own, one of the lead's model among them, while the character waits where they were.

#include <vector>

#include "core/film.h"
#include "core/recorded_scene.h"
#include "core/walk_plan.h"

namespace gta6d {

// From so many metres between the two on the picture is elsewhere: no camera behind the character is so far off.
inline constexpr float kPictureElsewhere = 30.0f;

// The way the person went (their ticks, the seconds from the recording's start), at the picture's place while that was
// elsewhere. `views`: what the game showed, their frames in the same seconds, in their order.
std::vector<BodySample> WhereItWasSeen(std::vector<BodySample> path, const std::vector<PlayedView>& views);

// How long two were followed at the same moments, seconds. The game makes a lead anew after a death, which is the same one;
// two of one lead's model at the same time are two people.
double SeenTogether(const std::vector<OtherSample>& one, const std::vector<OtherSample>& other);
inline constexpr double kTwoPeopleFrom = 1.0;

}  // namespace gta6d
