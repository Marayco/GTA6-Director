#pragma once

// Bystanders who stood where they were when nobody saw them any more. The recorder follows so many people at a time and lets
// one go for another who is much nearer, and the game takes its own away once the person is far off. Each was in the scene from
// the first look at them to the last alone: a room full of people came one by one and emptied one by one, while the person was
// in it. Whoever stood goes on standing there, in the pose they were last seen in (BodyUse::held_from), and whoever was found
// standing stood there before.

#include <vector>

#include "core/recorded_scene.h"

namespace gta6d {

// Within kHasNotMoved for so long before nobody saw them, or after somebody did: they stood. Who walked or ran ends there.
inline constexpr double kStoodFor = 3.0;         // seconds
// They stand for as long as the person, or the picture, was this near to their place without a break: what became of them after
// that nobody knows.
inline constexpr float kPlaceInReach = 80.0f;    // metres
// The game took them away with the person beside them, or made them there: a scene of its own did, and they stand no longer.
inline constexpr float kGoneBeside = 30.0f;      // metres
// Whoever comes this near to their place finds nobody there, from a moment before: a film's frame is up to a 24th of a second.
inline constexpr float kOnTheirPlace = 0.7f;     // metres
inline constexpr double kGoneBefore = 0.05;      // seconds
// Two who were seen one right after the other stood beside each other when they were so far apart; nearer, one took the other's
// place, but for two who were seen that near at one time.
inline constexpr float kSideBySide = 0.35f;      // metres
// Faster than so on `way`, the person is in a vehicle.
inline constexpr float kRidesFrom = 7.0f;        // metres a second
// So many others a recording follows with their movement at one time (plugin/body_capture.h kMostOthers), however many have one.
inline constexpr int kMostMoveAtOnce = 18;
// Shorter than this it is not worth a change.
inline constexpr double kStandsOnAtLeast = 0.25;   // seconds

// Draws out the parts of the people of `kept` who are on foot, and notes in them what was seen (PersonPart::seen_from, seen_until):
// after the last look at them, before the first one, and between two at the same place. Not those who go with the person, who are
// there all along, nor who died or is there no more from a second on (OtherTrack::until), nor an animal; nor while another of the
// recording (`tracks`) or the person (`way`: where they were,
// `picture`: where it was seen from, both by the recording's seconds) comes to their place, or another who was drawn out stands
// there. However many there are, all stand on: a room does not empty because it was full. But the nearest alone hold the pose of that
// look, as many as have a body's place (core/body_play.h kMostUpPlayed) beside who moves and the `others_up` of the film (UpInTheFilm): the
// others stand as the game has people stand, and nothing is noted in them. `seconds`: how long the recording is. None of them stands past
// where the game cleared the scene of them (`wipes`, core/wipes.h).
void PeopleStandOn(std::vector<KeptOther>* kept, const std::vector<OtherTrack>& tracks, const std::vector<BodySample>& way,
                   const std::vector<BodySample>& picture, double seconds, const std::vector<int>& others_up = {},
                   const std::vector<Wipe>& wipes = {});
// How many of the actors of the film's other recordings are up in the scene in each second of so many, their bodies moving as recorded.
// Not `but`.
std::vector<int> UpInTheFilm(const Shot& shot, const std::vector<int>& but, double seconds, int fps);

}  // namespace gta6d
