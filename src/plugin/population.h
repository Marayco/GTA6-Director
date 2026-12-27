#pragma once

// The city's own people and traffic (World > Game people). Left to the game, or held back while the
// director's camera is on: the game makes none (its density natives, every tick, as Kerosene's Density
// None calls them), and once a second those that came near anyway are taken out of the world, as
// Kerosene's sweep does (src/world.cpp). So a recorded scene plays alone, with no traffic of the
// game's own running into the film's.
//
// The parked cars and bikes around are a wish of their own (World > Parked cars): cleared away by the same sweep,
// for a set with nothing in it but what the film put there. The film keeps it (FilmWorld::parked). Only the street's own
// go, some at a time, and none twice: a car that comes back where it was taken from stays (core/parked_cars.h).
// What stands in one of the film's vehicles goes in any case, an airfield's own aircraft too (vehicles::Meets).
//
// What stays: the person's character and the vehicles it has sat in (vehicles::SatIn), everything the film
// made (its actors and vehicles), anything the game counts as a mission's (population 7), empty
// vehicles unless they are cleared, boats, aircraft, trains and trailers, and animals. A vehicle of the traffic goes only with a driver of the street's at
// its wheel, and its people go with it, so nobody is left standing in the road.

#include <cstdint>
#include <string>

namespace gta6d::population {

struct State {
  bool held = false;            // the person wants the city's people and traffic held back
  bool parked_cleared = false;  // the parked cars around are cleared away
  bool working = false;         // ... and the director's camera is on, so it is done (a step within 0.5 s)
  std::string by;               // who decided whether they are held back; empty while nobody did
  uint64_t sweeps = 0;          // sweeps since the plugin came
  uint64_t people_gone = 0;     // people taken out by them
  uint64_t vehicles_gone = 0;   // vehicles taken out by them
  int last_people = 0;          // by the last sweep
  int last_vehicles = 0;
  int last_seen = 0;            // people and vehicles the last sweep looked at
};

// The wish (any thread). `by` says who decided it, for the log and `health`.
void Hold(bool held, const std::string& by);
void ClearParked(bool cleared);
// The person's choice (World > Game people, `game people on|off`): held or not, and kept in their settings
// (Settings::hold_people), so the next plugin and the next start of the game hold them back too.
void Choose(bool held);
State Get();
// On the script thread, each tick the director's camera is on (director::Tick): the natives that hold
// the game's own back for this frame, and a sweep each second.
void Step(double now_seconds);
// The next Step sweeps, however long ago the last was. Any thread.
void SweepSoon();
// Under a recording's timer, `elapsed` seconds in: the street was empty as it began, for it was held back until then, and
// fills again; else empty. Any thread.
std::string Note(double elapsed);
// When the director's camera goes off the game makes its people and traffic again: nothing to call, the
// natives hold only for the frame they are called in.
}  // namespace gta6d::population
