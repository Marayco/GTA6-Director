#pragma once

// What stands around the film's actors that a scene can be played against (core/surroundings.h), asked of the game:
// the lines are the game's own (game::Probe over the map, vehicles and props), cast on the script thread. Each place
// is scanned once and kept; a place asked again later than kAroundFreshMs is scanned again (a car may have come).

#include <string>
#include <vector>

#include "core/surroundings.h"
#include "plugin/natives.h"

namespace gta6d::around {

inline constexpr unsigned kAroundFreshMs = 4000;

// What one line meets of the map, the vehicles and the props; never a person, nor what one holds. `thing`: the game's own.
// On the script thread.
RayHit Line(const float from[3], const float to[3], natives::Entity* thing = nullptr);

// The things around `feet` for the film's item `item`: true with them once the game has answered for this place
// (within a few frames of the first ask); false meanwhile. Called from any thread.
bool At(int item, const float feet[3], std::vector<Surround>* out);

// Scans `feet` now and waits for the answer (for commands). False, with the reason, when no tick came.
bool ScanNow(const float feet[3], std::vector<Surround>* out, std::string* error);

// Forgets every place (the plugin goes, or the film changed under them).
void Forget();

}  // namespace gta6d::around
