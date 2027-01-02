#pragma once

// Bridge between the game's object store (plugin/pools.h) and the pure-logic moving map object
// state machines (core/world_things.h): records map-owned props that move or stand near leads,
// replays their poses during film playback, coordinates with plugin/scenery.h, and gives everything
// back to the game on recording start, film close, Director exit, or plugin unload.
//
// All game-touching functions run on the game's script thread. BeginRecording(), EndRecording(),
// Holds(), and Leave() are safe to call from any thread.

#include <cstdint>
#include <vector>

#include "core/film.h"
#include "core/left_behind.h"
#include "core/scenery_watch.h"
#include "core/world_things.h"

namespace gta6d::world_things {

// Script thread: walks Store 4 (without creating script references) and feeds ThingTable (and
// WorldThingLog when recording). `at` may be null.
void LookAll(double seconds, const float at[3]);

// Recording lifecycle. BeginRecording() / EndRecording() are safe from any thread; TickRecording()
// runs on the script thread.
void BeginRecording();
void TickRecording(double seconds, const std::vector<ThingPasser>& passers);
std::vector<RecordedThing> SnapshotRecording();
std::vector<RecordedThing> EndRecording(double seconds);

// Playback (script thread). Keeps moving map objects at their recorded poses for `shot` at scene
// frame `moment` (at `fps` frames per second).
void Keep(const Shot& shot, double moment, int fps, const float camera[3]);
void Keep(const Shot& shot, const FilmThings::State& state, double moment, int fps, const float camera[3],
          bool runs, bool world_runs);

// Whether a film hides what a scene of its recording had hidden or taken away (`scenery hidden on|off`). For any thread.
void HideGone(bool on);
bool HidesGone();

// Script thread: immediately begins returning every held map object to its pre-film state.
void GiveBack();
// Script thread frame step: completes two-step unfreeze settling and watches for streamed-out
// objects that return frozen while the director's camera is off.
void StepBack(float dt);

// Whether the film currently holds the map object with persistent map id `id` (or store `number`).
bool Holds(uint64_t id);
bool HoldsNumber(uint32_t number);
// Whether the scenery keeper should pass over this store `number` (held and unbroken).
bool HasNumber(uint32_t number);
// Script thread: rewrites film-held objects in `things` to their pre-film poses before SceneryKeeper::Look.
void ShowAsBefore(std::vector<SceneryThing>* things);

// Persistence across plugin reloads (core/left_behind.h). Leave() is safe from any thread.
std::vector<LeftThing> Leave();
void TakeOver(const std::vector<LeftThing>& left);

}  // namespace gta6d::world_things
