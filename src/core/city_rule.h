#pragma once

// What becomes of the city's own people and traffic around a film (World > Game people, plugin/population.cpp).
//
// The game counts each of its people and vehicles as one of nine kinds (GET_ENTITY_POPULATION_TYPE). Read in build 1.0.2.1:
// the native gives one more than the four bits the entity has from the second kind on; IS_ENTITY_A_MISSION_ENTITY is true of
// 7 and 8, and SET_ENTITY_AS_MISSION_ENTITY takes over 3 to 6 at once. So 3 to 6 are the street's own, and 7 and 8 belong to
// a script of the game: a mission's people and cars, a shop's keeper.
//
// Nothing here asks the game.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gta6d {

enum class CityHeld {
  kNo,       // the game's own are there
  kHidden,   // the film shows a recorded street, or is one without them: out of the picture while the camera is on
  kOut,      // the person wants none: taken out of the game where that is safe, else hidden
};

// What there is to say about them, each unsaid with a value below 0.
struct CityWish {
  int film = -1;          // the open film's own: 1 there, 0 not (FilmWorld::people)
  int here = -1;          // by command for the open film alone, the same way
  bool street = false;    // the open shot shows people or traffic of a recording (Item::passing)
  bool setting = false;   // the person's last choice was to have none (Settings::hold_people)
};

inline CityHeld HowHeld(const CityWish& wish) {
  if (wish.here >= 0) return wish.here ? CityHeld::kNo : CityHeld::kOut;
  if (wish.film > 0) return CityHeld::kNo;
  if (wish.setting) return CityHeld::kOut;
  return wish.film == 0 || wish.street ? CityHeld::kHidden : CityHeld::kNo;
}

inline const char* HeldSaid(CityHeld held) {
  return held == CityHeld::kNo ? "left to the game" : held == CityHeld::kHidden ? "hidden while the camera is on" : "held back";
}

// Who decided it, for the log and `health`; empty where nobody said anything.
inline const char* HeldBy(const CityWish& wish) {
  if (wish.here >= 0) return "by command, for the open film";
  if (wish.film > 0) return "the open film's own World page";
  if (wish.setting) return "the person's choice in World > Game people";
  if (wish.film == 0) return "the open film's own World page";
  return wish.street ? "the open film holds a recorded street" : "";
}

inline bool StreetsOwn(uint32_t population) { return population >= 3 && population <= 6; }
// ... or a shop's keeper: only while a mission has the person's character is it told that it is one's.
inline bool AMissions(uint32_t population) { return population == 7; }

enum class CityAct {
  kStays,
  kNotDrawn,   // nothing but that: where a script of the game has it, what it is told stays the script's
  kHide,       // not drawn, met by nothing, held, not to be hurt
  kTakeOut,    // deleted
};

// Whether one of them is of a mission's cast that stays in the picture for somebody who wants none of the street, and so does the
// vehicle it is in.
inline bool KeepsTheMissions(CityHeld held, uint32_t population, bool mission, bool street) {
  return held == CityHeld::kOut && mission && !street && AMissions(population);
}
// Whether one hidden for the street belongs in the picture again: the street is left to the game, or they are of a mission's cast,
// and the recorded street that had it too is gone from the film.
inline bool BackInThePicture(CityHeld held, uint32_t population, bool mission, bool street) {
  return held == CityHeld::kNo || KeepsTheMissions(held, population, mission, street);
}

// What becomes of one of them that is to be out of the picture. `scripts`: a script of the game has it, or the game did not
// say. `free`: it is certain that no script has the person's character. `mission`: it is certain that one has, a mission: its
// cast is none of the street that somebody wants empty. Without one, those of that kind are the people of shops and of places;
// a film's recorded street has the cast of its own (`street`, CityWish::street): with that the mission's would stand beside
// themselves, and is not drawn, whichever way the street is held. Nobody of a mission is ever deleted.
inline CityAct WhatBecomes(CityHeld held, uint32_t population, bool scripts, bool free, bool mission, bool street = false) {
  if (held == CityHeld::kNo || population == 0) return CityAct::kStays;
  if (KeepsTheMissions(held, population, mission, street)) return CityAct::kStays;
  if (scripts || !StreetsOwn(population)) return CityAct::kNotDrawn;
  return held == CityHeld::kOut && free ? CityAct::kTakeOut : CityAct::kHide;
}

// While somebody is after the person's character, or was as the camera came on (plugin/hunt.h), the police and their cars are of
// that hunt: who is deleted then is not there when it goes on. So all are hidden.
inline CityAct WithAHuntKept(CityAct act, bool kept) { return kept && act == CityAct::kTakeOut ? CityAct::kHide : act; }

// ... of a parked vehicle that is to go (core/parked_cars.h), for itself or because one of the film's stands in it.
// `cleared`: the person wants no parked cars (World > Parked cars). `came_back`: one like it was taken from this very place
// before (ParkedStays::kCameBack). It may be one the game makes again after each delete, so it is never deleted.
inline CityAct WhatBecomesOfAParked(CityHeld held, bool cleared, uint32_t population, bool scripts, bool free, bool came_back = false) {
  const bool streets = StreetsOwn(population) && !scripts;
  // Else an aircraft or a boat of the place: hidden, but not one that a script has while it may be at work.
  if (!streets && scripts && !free) return CityAct::kStays;
  return streets && free && !came_back && (cleared || held == CityHeld::kOut) ? CityAct::kTakeOut : CityAct::kHide;
}

// One of the game's vehicles near a film, by who has to do with it.
struct CityCar {
  bool films = false;      // it is one of the film's own by now
  bool sits_in = false;    // the person's character is in it
  bool persons = false;    // ... or was in it last, or once (vehicles::SatIn)
  bool driven = false;     // somebody is at its wheel
  bool recorded = false;   // a take left it there, and the open film plays its own for it
  // ... for a script of the game had it, so the film did not take it over (core/games_car.h). Of one that is hidden for that by now
  // it is said while the camera is on, whatever film is open.
  bool scripts = false;
};
// It is out of the picture while the film plays its own in its place. The person's own too, that they got out of and blew up or
// rammed in the take: it would lie there wrecked beside the film's whole one. Not while they sit in it. A script's goes whoever
// sits in it: a mission's car is left with the person at its wheel, and stays theirs.
inline bool StandsTwice(const CityCar& car) { return car.recorded && !car.films && (car.scripts || (!car.sits_in && !car.driven)); }
// It is never touched, but for that.
inline bool StaysThePersons(const CityCar& car) { return car.films || ((car.sits_in || car.persons) && !StandsTwice(car)); }
// Hidden, it is there again at once and wherever it stands, for the film or the person has it now. One of the person's that the
// film plays its own for waits like any other until nothing hides it and its place is free: the film's may stand in it. So does a
// script's they sit in, but only while the camera is on (`recorded` with `scripts`): then it is theirs again at once.
inline bool BackAtOnce(const CityCar& car) {
  return car.films || (car.sits_in && !(car.recorded && car.scripts)) || (car.persons && !car.recorded);
}
// ... and that one waits for the camera to go though the film was closed or its item removed: nobody can steer it yet, and at the
// speed it had it would drive on by itself.
inline bool WaitsForItsDriver(const CityCar& car) { return car.recorded && car.scripts && car.sits_in && !car.films; }

// Where the film's own of such a vehicle stands: by that it is known again once the film was closed and opened anew. The film's file
// has it where it was when the film was last saved, or, when that was done as the film was closed, where it was last.
class PlacesInTheFilm {
 public:
  // As the take put it there.
  void Begin(const float at[3]) {
    std::copy_n(at, 3, saved_);
    std::copy_n(at, 3, last_);
  }
  // Each tick in which that film is open. `changed`: it has changes that are not saved.
  void Follow(const float at[3], bool changed) {
    std::copy_n(at, 3, last_);
    if (!changed) std::copy_n(at, 3, saved_);
  }
  bool Has(const float at[3]) const { return Near(at, saved_) || Near(at, last_); }

 private:
  static bool Near(const float a[3], const float b[3]) {
    constexpr float kThere = 0.1f;   // metres
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) < kThere;
  }
  float saved_[3] = {}, last_[3] = {};
};

// Whether one of the game's own makes room for one of the film's in a vehicle that is the film's now: hidden, and back on the
// seat later. The street's own do, and the other lead while no script has the person's character (`free`); whom a script has
// sits where the script wants them.
inline bool MakesRoom(uint32_t population, bool scripts, bool lead, bool free) {
  return lead ? !scripts || free : !scripts && StreetsOwn(population);
}

// ... and of somebody found in a vehicle that was hidden (`vehicle`: what became of it): the street's own are hidden with it.
inline CityAct WhatBecomesOfARider(CityAct vehicle, uint32_t population, bool scripts) {
  if (vehicle == CityAct::kStays || population == 0) return CityAct::kStays;
  return vehicle == CityAct::kNotDrawn || scripts || !StreetsOwn(population) ? CityAct::kNotDrawn : CityAct::kHide;
}

}  // namespace gta6d
