#pragma once

// The city's own people and traffic (World > Game people). Left to the game, or kept out of the picture while the
// director's camera is on (core/city_rule.h): the game makes none (its densities, which it
// sets back each frame, are told 0 in every tick; the limit Kerosene's Density None sets with them is not, for that one
// lasts: core/traffic_cap.h), and once a second those that are near are hidden, so that a recorded scene plays alone, with no
// traffic of the game's own running into the film's. A hidden one is not drawn, met by nothing, held where it is and not to be hurt,
// its task its own unless it has a gun in its hand: a hidden one would go on shooting. It is as it was, at its speed, once the
// camera goes, for a recording too. Where something solid stands in
// its place by then, it waits until that is free, but not for good (core/city_back.h).
//
// Taken out of the game, as Kerosene's sweep does (src/world.cpp), are only the street's own (core/city_rule.h StreetsOwn),
// only for one who switched World > Game people or Parked cars off, and only when it is certain that no script of the game
// has the person's character or anything around. While a mission runs nothing is deleted. What a script of the game has is
// at most not drawn: held, it could be waited for. But a vehicle of its that the film plays its own for is held, or the film's
// would run into it. While a mission has the person's character its cast stays in the
// picture for one who switched Game people off, but beside a recorded street, which has that cast itself.
//
// The parked cars and bikes around are a wish of their own (World > Parked cars): cleared away by the same sweep,
// for a set with nothing in it but what the film put there. The film keeps it (FilmWorld::parked). Only the street's own
// go, some at a time, and none is deleted twice: one that comes back is only hidden (core/parked_cars.h).
// What stands in one of the film's vehicles goes in any case, an airfield's own aircraft too (vehicles::Meets), and is back
// once that vehicle has its mark elsewhere or is gone. So does a person or an animal on foot that stands in one of the film's
// who is in the scene, and is back once none is near (core/city_double.h).
//
// What stays: the person's character and the vehicles it has sat in (vehicles::SatIn), but for one a take of the open film
// left, while the film plays its own for it (core/city_rule.h StandsTwice), everything the film
// made (its actors and vehicles), empty vehicles unless they are cleared, boats, aircraft, trains and trailers, and animals.
// A vehicle of the traffic goes only with a driver at its wheel, and its people go with it, so nobody is left standing in
// the road.

#include <cstdint>
#include <string>
#include <vector>

#include "core/city_rule.h"
#include "core/games_car.h"
#include "core/left_behind.h"
#include "plugin/natives.h"

namespace gta6d::population {

// Adds the step that brings back who was hidden, with the camera on or off. Before script_tick::Install.
void Init();

struct State {
  bool held = false;            // the city's people and traffic are to be out of the picture
  CityHeld how = CityHeld::kNo;
  bool parked_cleared = false;  // the parked cars around are cleared away
  bool working = false;         // ... and the director's camera is on, so it is done (a step within 0.5 s)
  std::string by;               // who decided whether they are held back; empty while nobody did
  uint64_t sweeps = 0;          // whole sweeps since the plugin came
  uint64_t answered = 0;        // the last SweepSoon a whole sweep was made for
  uint64_t people_gone = 0;     // people taken out by them
  uint64_t vehicles_gone = 0;   // vehicles taken out by them
  uint64_t put_out = 0;         // people and vehicles hidden since the plugin came
  size_t hidden = 0;            // hidden now
  int last_people = 0;          // taken out by the last sweep
  int last_vehicles = 0;
  int last_seen = 0;            // people and vehicles the last sweep looked at
};

// What the open film says of them (FilmWorld::people), and whether its shot shows a recorded street. Any thread.
void OfTheFilm(int people, bool street);
// The game's own vehicles that the open film plays its own for, by its recordings of this session. With nobody at the wheel
// they are hidden while the camera is on, wherever the recording left them: rammed, pushed off or burnt out, the real one
// would stand there from the film's start on, and be run into. Any thread.
struct Recorded {
  natives::Entity entity;
  uint64_t model = 0;
  bool scripts = false;   // a script of the game has it: hidden at once and whoever sits in it, held and met by nothing
};
void TheRecorded(const std::vector<Recorded>& cars);
// By command, for the open film alone: 1 there, 0 not, -1 nothing said (another film was opened). Any thread.
void ForThisFilm(int people);
void ClearParked(bool cleared);
// The person's choice (World > Game people, `game people on|off`): held or not, and kept in their settings
// (Settings::hold_people), so the next plugin and the next start of the game hold them back too.
void Choose(bool held);
State Get();
// On the script thread, each tick the director's camera is on (director::Tick): the natives that hold
// the game's own back for this frame, and a sweep each second, over as many ticks as it takes (core/city_sweep.h).
// `film_standing`: true while the film is paused/scrubbing so ambient spawning is suppressed even when Game people is on.
void Step(double now_seconds, bool film_standing = false);
// The next Step begins a sweep, however long ago the last was. The number State::answered has once it is through. Any thread.
uint64_t SweepSoon();
// On the script thread, as the camera goes: everybody hidden is as they were, some of them a few ticks later, and one whose
// place is taken once it is free.
void GiveBack();
// Nothing that was hidden comes back here for a while: the person's character is about to be put there. Any thread.
void KeepClear(const float place[3]);
// A vehicle of the game's that is the film's now (vehicles::Adopt), whose seats its people have; on the script thread, seats
// as core/ride.h counts them. The street's own in it are hidden while the film's people sit there: SeatsOfTheFilm is told so
// again and again. The game puts nobody on a seat that is taken, so one who sits where one of the film's is to sit
// makes room: where LeavesTheSeat, put beside the door and hidden by HideOffTheSeat, and back on the seat afterwards. Whom a
// script has stays.
void SeatsOfTheFilm(const natives::Entity& car);
bool LeavesTheSeat(const natives::Entity& ped);
void HideOffTheSeat(const natives::Entity& ped, const natives::Entity& car, int seat);
// Whether somebody hidden is to be put back there. Any thread.
bool SeatIsTheirs(const natives::Entity& car, int seat);
// One of the game's own vehicles that the film had is where it was before (plugin/games_cars.h): out of sight there until the camera is
// off, the ground there is loaded and nothing stands in its place, and then as it was, at its speed with somebody at its wheel. On the
// script thread.
void ComesHome(const natives::Entity& car, const GamesCarHome& home);
// Whether it is out of sight now, or waits for its place to be free: nobody of a scene that is recorded. On the script thread.
bool HiddenNow(const natives::Entity& entity);
// Whether the model is a train's, one of its carriages' or a trailer's: the game runs those on their own. On the script thread.
bool TrainOrTrailer(uint64_t model);
// Whether it is a boat's or an aircraft's, the police's and the army's among them (core/vehicle_kinds.h SwimsOrFlies): what these go up
// and down says nothing of how they are tilted. On the script thread.
bool BoatOrAircraftModel(uint64_t model);
// As the plugin goes, once the film's people and vehicles are out of the game: everybody hidden still is back now. Waits.
void LeaveNow();
// Who is hidden still, for the next plugin (once no tick comes any more), and that plugin's part, on the script thread: they
// come back as if it had hidden them.
std::vector<LeftHidden> StillHidden();
void TakeOver(const std::vector<LeftHidden>& left);
// Under a recording's timer, `elapsed` seconds in: the street was empty as it began, for it was taken out until then, and
// fills again; else empty. Any thread.
std::string Note(double elapsed);
// When the director's camera goes off the game makes its people and traffic again: nothing to call, the
// natives hold only for the frame they are called in. (One for the traffic that does not is told no more: core/traffic_cap.h.)
}  // namespace gta6d::population
