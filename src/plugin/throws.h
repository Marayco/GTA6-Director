#pragma once

// Thrown weapons in the running game: whether one is in the air or lies there, which explosion there is at a place, and one set
// there. All on the script thread. Not tried in the running game yet: the natives' arguments are read from their handlers
// (1.0.2.1), and nothing is asked for where the game has not all of them (CanSee).

#include <cstdint>
#include <vector>

#include "plugin/natives.h"

namespace gta6d::throws {

bool CanSee();

// Where the weapon `thrower` let go of `since` seconds ago is. `it`: which one it is, once known; one of `others` it is not.
// False when the game has it no more, or not yet.
bool Look(const natives::Entity& thrower, uint32_t weapon, double since, const std::vector<natives::Entity>& others, natives::Entity* it, float at[3]);

// The round `shooter` fired out of a launcher `since` seconds ago, out of the game's own store of what flies (core/flying_things.h): Look
// never finds one. The nearest to them of that ammunition, or of that model where the game says no ammunition; `taken`: those
// that are others'. Only read, but for the reference of the one found. False when there is none.
struct Round {
  uint32_t number = 0;   // of its object: what its explosion is known by
  uint32_t ammo = 0;
  uint64_t model = 0;
  natives::Entity it;
  float at[3] = {};
};
bool LookForRound(const natives::Entity& shooter, uint32_t weapon, double since, const std::vector<uint32_t>& taken, Round* out);

// Whether one of the game's explosions is within `within` metres of a place. Which one it is: plugin/blasts.h.
bool AnyBlastAt(const float place[3], float within);

// The explosion `kind` at a place, by `owner` (or unowned if `owner` no longer exists). False when the game does not have it.
// `size` and how much the camera shakes: 1 as its kind has it, `shake` below 0 as the game itself does. That the native was called
// says nothing of the explosion: KeepBlasts looks for it.
bool Blast(const natives::Entity& owner, const float place[3], int kind, float size = 1.0f, float shake = 1.0f);
// Each tick: whether the explosions set are among the game's. One that did not come within a few ticks is set once more, by
// nobody: the game leaves one out without a word whose owner it does not find.
void KeepBlasts();
void ForgetBlasts();
// Takes the smoke and gas out of the air around a place, and with it whatever else smokes there. Whether the game does so was not seen
// yet, nor whether an explosion that still runs makes it anew: off until it was (`scenery clouds on|off`, for any thread).
void EndCloud(const float place[3], float within);
void EndClouds(bool on);
bool EndsClouds();

// Removes what somebody threw in a recording and is lying near `center` yet (null: nowhere) when the timeline scrubs, loops, or stops,
// so that it does not go off in the film. What sticks to something stays: it may be the person's own. The film throws none.
void CleanUp(const float* center, float radius = 80.0f);

}  // namespace gta6d::throws
