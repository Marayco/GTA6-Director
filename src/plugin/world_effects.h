#pragma once

// Runtime playback, streaming, entity/bone attachment, and deterministic scrub cleanup for on-demand
// cinematic effects (Shot::effects: fireworks, smoke/fog/steam, fire, sparks, non-destructive & native
// explosions, water fountains/splashes, blowing leaves/flying cash, and bonus FX).
//
// All native hashes and cell layouts are statically verified for GTA VI Xbox Series build 1.0.2.1.
// Called on the game's script thread only.

#include <cstdint>
#include <functional>

#include "core/film.h"
#include "core/world_effects.h"
#include "plugin/natives.h"

namespace gta6d::world_effects {

struct AttachTarget {
  natives::Entity entity;
  bool is_actor = false;
  bool is_vehicle = false;
};

// Resolves a film Item::id into a live game entity (Actor, Vehicle, or Scene Prop).
using ResolveFn = std::function<AttachTarget(int item_id)>;

struct State {
  size_t active_looped = 0;
  size_t active_fires = 0;
  size_t streamed_assets = 0;
  uint64_t bursts_fired = 0;
};

// Steps all Shot::effects for the current frame. Handles async .ypt streaming, looped/one-shot/fire/
// explosion/lightning dispatch, entity & bone attachment, live parameter updates, and hard cleanup
// when scrubbing or switching films.
void Keep(const Shot& shot, uint64_t film_serial, int shot_index, double frame, int fps, bool playing, bool world_runs,
          bool went_round, const ResolveFn& resolve);

// Fires an immediate one-off live preview of `fx` (retries briefly while its .ypt streams in;
// looped/fire previews auto-stop after a couple seconds).
void TriggerPreview(const WorldEffect& fx, const ResolveFn& resolve);

// Stops and clears every active looped PTFX, script fire, entity fire, residual burst cloud, and
// releases all on-demand streamed .ypt asset requests. Call on camera off / film close / plugin exit.
void GiveBack();

State Get();

}  // namespace gta6d::world_effects
