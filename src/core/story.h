#pragma once

// Who of those around a recording is no passer-by: the characters of the game's story, and those a mission has placed.
//
// A film has places for a part of the street alone (core/recorded_scene.h KeptRoom), and they go to who was near the person for long.
// Somebody of the story who came into a scene for its last twenty seconds had none beside forty who had stood there for minutes. The
// game's models say who they are: each character of the story has one of its own ("cs_abel"), and the list of them all comes with the
// plugin (data/peds.txt, read by plugin/story.h).
//
// Nothing here asks the game.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "core/city_rule.h"
#include "core/leads.h"
#include "core/police_car.h"

namespace gta6d {

inline constexpr int kOfTheStreet = 0;
// Placed by a mission and nobody of a name, a guest or a guard: before the street wherever there are places.
inline constexpr int kOfAMission = 1;
// A character of the story, or a lead: followed and in the film however many others there are, up to the most a film has.
inline constexpr int kOfTheStory = 2;

inline int StoryOfModel(std::string_view model) {
  const auto begins = [&](std::string_view with) { return model.substr(0, with.size()) == with; };
  if (begins("cs_") || model == kLuciaModel || model == kJasonModel) return kOfTheStory;
  return begins("m_") || begins("css_") || begins("csc_") || begins("cmp_") ? kOfAMission : kOfTheStreet;
}

// Whose somebody is, as the game says it.
struct ScriptsOwn {
  uint32_t population = 0;   // core/city_rule.h
  uint32_t script = 0;       // the script that has them, by its name's hash; 0: none
  bool mission = false;      // a mission has the person's character
};
// Whether somebody a script has while a mission runs is of that mission, whatever their model is. Not measured in the game: a shop's
// keeper has a script too. Off, the models alone say it. To measure: record a mission in which guests, guards and passers-by stand
// around, and look at the list of the others in the log, which has the population and the script of each of them. If all with
// population 7 and a script are the mission's, and none of the street is among them, this becomes true.
inline constexpr bool kScriptsOwnCount = false;
inline int StoryOf(int by_model, const ScriptsOwn& own, bool count = kScriptsOwnCount) {
  return count && by_model == kOfTheStreet && own.mission && own.script != 0 && AMissions(own.population) ? kOfAMission : by_model;
}

// Whether a recording with so many `samples` follows somebody new (core/police_car.h RoomInTheRecording): a character of the story in
// any case, as a lead is, one a mission placed for as long as the police.
inline bool RoomForSomebody(size_t samples, size_t most, bool police, int story) {
  return story >= kOfTheStory || RoomInTheRecording(samples, most, police || story > kOfTheStreet);
}

// How many of a film's `places` a mission's people may have, with so many others of the `street` who want one. They come first; but a
// fifth is left to the street, or a walk through the city after a mission with a crowd would have nobody in it.
inline int PlacesOfAMission(int places, int street) {
  const int all = std::max(0, places);
  return all - std::min(all / 5, std::max(0, street));
}

}  // namespace gta6d
