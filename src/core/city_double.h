#pragma once

// One of the game's own who stands where one of the film's people does (plugin/population.cpp). A bank has its staff at the
// same posts in the film and in the game: with World > Game people on, one stood in the other. The same for a dog or a bird of
// the film's, for the game's animals stay in the picture however its people are held.
//
// Nothing here asks the game.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "core/city_rule.h"

namespace gta6d {

// One of the film's people or animals who is in the scene, on its feet.
struct FilmsPlace {
  float feet[3] = {};
  bool animal = false;
  uint64_t who = 0;       // the same from one look to the next
  bool stands = false;    // TellWhoStands
};
// Whether one of the film's takes its place in the scene. `left_out`: not drawn, but only for a layer of a video or a still. It
// counts then as it did in the picture, or the game's own would come back into it the second time through and stand in the layer.
inline bool TakesAPlace(bool visible, bool left_out, bool ghost) { return !ghost && (visible || left_out); }

// Nearer than kInOne they stand in each other. Hidden for that, one is there again once it is clear of them all by more, or it
// would come and go with each sweep for somebody who shifts their weight.
inline constexpr float kInOne = 0.7f, kClearOfAll = 1.5f;    // metres over the ground
inline constexpr float kSameFloor = 1.5f;                    // ... and in height
// Who walks through one of the film's is through in a moment, and would blink. The same when one of the film's walks through them.
inline constexpr float kStandsStill = 0.3f;                  // metres a second
inline constexpr float kSamePlace = 0.02f;                   // metres; so far off it may be read where nobody moved
inline constexpr double kLooksApart = 3.0;                   // seconds; after longer nobody knows how they came where they are

// Which of the film's stand, by where each was in the look before, `seconds` ago. Whom that did not find may be walking.
inline void TellWhoStands(const std::vector<FilmsPlace>& before, double seconds, std::vector<FilmsPlace>* now) {
  for (FilmsPlace& one : *now) {
    one.stands = seconds >= 0 && seconds <= kLooksApart && std::any_of(before.begin(), before.end(), [&](const FilmsPlace& was) {
      return was.who == one.who && std::hypot(one.feet[0] - was.feet[0], one.feet[2] - was.feet[2]) < kSamePlace + kStandsStill * seconds;
    });
  }
}

// Whether one of the film's of the same kind is within so many metres of somebody's feet.
inline bool IsNear(const float feet[3], bool animal, const FilmsPlace& one, float within) {
  return one.animal == animal && std::hypot(feet[0] - one.feet[0], feet[2] - one.feet[2]) < within &&
         std::fabs(feet[1] - one.feet[1]) < kSameFloor;
}
inline bool NearTheFilms(const float feet[3], bool animal, const std::vector<FilmsPlace>& films, float within) {
  return std::any_of(films.begin(), films.end(), [&](const FilmsPlace& one) { return IsNear(feet, animal, one, within); });
}
inline bool StandsInTheFilms(const float feet[3], float speed, bool animal, const std::vector<FilmsPlace>& films) {
  return speed < kStandsStill &&
         std::any_of(films.begin(), films.end(), [&](const FilmsPlace& one) { return one.stands && IsNear(feet, animal, one, kInOne); });
}
inline bool ClearOfTheFilms(const float feet[3], bool animal, const std::vector<FilmsPlace>& films) {
  return !NearTheFilms(feet, animal, films, kClearOfAll);
}

// What becomes of one who does. Whom a script of the game has is only not drawn, and while a mission has the person's
// character (`mission`) its cast is left alone.
inline CityAct WhatBecomesOfADouble(uint32_t population, bool scripts, bool mission) {
  if (population == 0 || (mission && AMissions(population))) return CityAct::kStays;
  return scripts || !StreetsOwn(population) ? CityAct::kNotDrawn : CityAct::kHide;
}

}  // namespace gta6d
