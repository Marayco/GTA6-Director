#pragma once

// The city's own people and traffic (World > Game people). Left to the game, or held back while the
// director's camera is on: the game makes none (its density natives, every tick, as Kerosene's Density
// None calls them), and once a second those that came near anyway are taken out of the world, as
// Kerosene's sweep does (src/world.cpp). So a recorded scene plays alone, with no traffic of the
// game's own running into the film's.
//
// What stays: the person's character and the vehicles it is in or was in last, everything the film
// made (its actors and vehicles), anything the game counts as a mission's (population 7), parked and
// empty vehicles, trains and trailers, and animals. A vehicle goes only with a driver of the street's at
// its wheel, and its people go with it, so nobody is left standing in the road.

#include <cstdint>

namespace gta6d::population {

struct State {
  bool held = false;            // the person wants the city's people and traffic held back
  bool working = false;         // ... and the director's camera is on, so it is done (a step within 0.5 s)
  uint64_t sweeps = 0;          // sweeps since the plugin came
  uint64_t people_gone = 0;     // people taken out by them
  uint64_t vehicles_gone = 0;   // vehicles taken out by them
  int last_people = 0;          // by the last sweep
  int last_vehicles = 0;
  int last_seen = 0;            // people and vehicles the last sweep looked at
};

// The person's wish (any thread).
void Hold(bool held);
// The person's choice (World > Game people, `game people on|off`): held or not, and kept in their settings
// (Settings::hold_people), so the next plugin and the next start of the game hold them back too.
void Choose(bool held);
State Get();
// On the script thread, each tick the director's camera is on (director::Tick): the natives that hold
// the game's own back for this frame, and a sweep each second.
void Step(double now_seconds);
// When the director's camera goes off the game makes its people and traffic again: nothing to call, the
// natives hold only for the frame they are called in.
}  // namespace gta6d::population
