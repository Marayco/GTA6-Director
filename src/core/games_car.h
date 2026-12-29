#pragma once

// One of the game's own vehicles that the person sat in while they recorded, or somebody who goes with them. The film plays it
// (plugin/vehicles.h Adopt), which stands it where the film has it, or, where a script of the game has it, one of its own: on
// 2026-12-28 a mission's truck was put to the film's first frame and let go there, and the mission began anew seconds later.
//
// Nothing here asks the game.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gta6d {

// Whose it was as the recording ended. `read`: the game said so; `script`: the script's thread that has it, 0 for none; `ours`:
// that is the Director's own claim on it.
struct GamesCarOwner {
  bool read = false;
  int32_t script = 0;
  bool ours = false;
};
// Whether the film may have it. Else it makes its own, and the game's is out of the picture meanwhile (core/city_rule.h StandsTwice).
inline bool FilmMayHave(const GamesCarOwner& owner) { return owner.read && (owner.script == 0 || owner.ours); }

// How it was before the film moved it: as the recording ended, or as the person left it who had it since. The film gives it back so.
struct GamesCarHome {
  float at[3] = {}, turn[3] = {};
  float velocity[3] = {}, spin[3] = {};
  bool engine = false;
  int seat = -1;   // the one the person's character sat on (core/ride.h: 0 the driver's), -1 for none
  float over = -1;   // metres over the ground (GroundIsLoaded); below 0: the game had none under it
};
// What became of it since the film has it, and where that was.
enum class CarSince {
  kFilms,     // it is where the film has it
  kPutOut,    // ... and the film stood the person beside it, there
  kPersons,   // it was let go for the person, there
};
inline float FarFrom(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// The person went on with it: it stays where they have it, and that is its place from then on. Not for having sat down at its wheel:
// where the film had it is no place of theirs. A place that is no number is left alone.
inline bool DrivenOn(CarSince since, const float from[3], const float now[3]) {
  constexpr float kMoved = 2.0f;   // metres
  return since == CarSince::kPersons && !(FarFrom(from, now) <= kMoved);
}

// The film takes it back from the person: where they left it is its home from now on if they drove on with it.
inline GamesCarHome HomeTakenBack(const GamesCarHome& had, CarSince since, const float from[3], const GamesCarHome& now) {
  return DrivenOn(since, from, now.at) ? now : had;
}

// The person's character goes home with it, on the seat it had: the film moved it with the car and stood it beside that, and there it
// still stands. Or it would be left alone, far from its car.
inline bool DriverGoesHome(int seat, CarSince since, bool sits, const float put_out[3], const float now[3]) {
  constexpr float kThere = 4.0f;   // metres
  return seat >= 0 && since == CarSince::kPutOut && !sits && FarFrom(put_out, now) <= kThere;
}

// Whether the game has the ground loaded under one that stood `over` metres over it. `under`: how far below it there is some now,
// below 0 for none at all. The land under a bridge may be there before the bridge is; and one that left a cliff in a jump has the
// ground far below it. Where there was none to begin with, there is none to wait for.
inline bool GroundIsLoaded(float over, float under) {
  constexpr float kDeeper = 3.0f;   // metres
  return over < 0 || (under >= 0 && under <= over + kDeeper);
}
inline constexpr float kAnyGround = 10000;   // `over` where nobody read it: any will do

// The plugin goes, and nobody would wait for that ground any more: with none there it is let go where the film has it, and the
// person stays beside it, for both would fall through the map.
inline bool GoesHome(bool leaving, bool ground) { return ground || !leaving; }

// At home it is hidden and held until the camera is off and nothing stands in its place (core/city_back.h), and until the ground there
// is loaded: far from where the person is there is none. With them in it for as long as a trip to a far place may take
// (plugin/travel.cpp); then it goes back with them to where the film had it, once.
enum class OverNothing { kLetGo, kWaits, kBack };
inline OverNothing WhileOverNothing(bool ground, bool leaving, bool person_in_it, double waited) {
  constexpr double kPersonWaits = 30;   // seconds of the game's ticks
  if (ground) return OverNothing::kLetGo;
  return leaving || (person_in_it && waited >= kPersonWaits) ? OverNothing::kBack : OverNothing::kWaits;
}
// How much of that a tick counts: the game's scripts stand while it loads a far place, and the tick after that is no wait.
inline double TickCounts(double seconds) { return std::clamp(seconds, 0.0, 0.1); }

// Where the film had it in the air, over a jump, it is put down close over the ground.
inline void NotInTheAir(GamesCarHome* place) {
  constexpr float kHigh = 3.0f, kDrop = 1.0f;   // metres: a truck's middle is no more than that over the road
  if (place->over <= kHigh || place->over >= kAnyGround) return;
  place->at[1] -= place->over - kDrop;
  place->over = kDrop;
  place->turn[0] = place->turn[1] = 0;
}

// It goes on at the speed it had. Not with nobody at its wheel, nor once it had to wait, nor from another place.
inline bool GoesOnAtItsSpeed(bool driver, double waited, bool elsewhere) {
  constexpr double kAtOnce = 1;   // seconds
  return driver && !elsewhere && waited < kAtOnce;
}

// A trip to a place (plugin/travel.cpp) takes the vehicle the person sits in along, but not one that is out of the picture: a mission's
// that the film plays its own for, or one that is back where the recording ended. That one stays where it is, and they go alone.
inline bool GoesOnTheTrip(bool sits_in, bool out_of_sight) { return sits_in && !out_of_sight; }

// The claim that keeps the game from taking it away is taken back only while it is the Director's: by now a script may have it.
inline bool ClaimIsOurs(int32_t claimed_in, int32_t has_it) { return claimed_in != 0 && claimed_in == has_it; }

}  // namespace gta6d
