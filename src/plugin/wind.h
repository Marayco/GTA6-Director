#pragma once

// Live bridge to GTA VI 1.0.2.1's rage::phWind singleton (game+0x9E44F08) and phWind::UpdateGrid
// (game+0x00B0D940). Reads actual wind direction, speed, strength, gust velocity, smoothed air
// velocity, moving 3D gust-field position, and gust wave phase during recording; replays exact
// interpolated recorded wind & gusts during playback, scrubbing, slow motion, and export; and
// restores the original world wind cleanly when leaving playback.

#include <cstdint>

#include "core/recorded_wind.h"

namespace gta6d::wind {

bool Install();
bool Remove();

// Reads the game's live rage::phWind state (safe from script thread or diagnostics).
bool ReadNow(WindNow* out);

// Applies an interpolated recorded wind state (capturing the pre-playback original world wind the
// first time override activates). Takes effect immediately and is re-applied before phWind::UpdateGrid.
bool Apply(const WindNow& wanted);

// Ends the wind override and restores the saved pre-playback original world wind state.
void Restore();

struct State {
  bool hooked = false;
  bool active = false;
  bool has_original = false;
  uint64_t writes = 0;
  WindNow live;
  WindNow applied;
  WindNow original;
};
State Get();

}  // namespace gta6d::wind
