#pragma once

// Restores destroyed world scenery (broken map fragments, burnt props, fires, scorch/blood decals) when a film rewinds,
// loops, or begins an export. Script thread only.

#include <array>
#include <vector>

namespace gta6d::scenery {

struct RestoreStats {
  int broken_fixed = 0;
  int moved_reset = 0;
  int areas_cleared = 0;
};

// Snapshots intact world objects around `center` so props knocked over or displaced during playback can be stood back up.
void Watch(const float center[3]);

// Restores broken/damaged/moved world objects and clears fires and decals around each center (deduplicated).
RestoreStats Restore(const std::vector<std::array<float, 3>>& centers, float radius = 120.0f);

// Clears tracked world-object snapshots (on editor close or film change).
void Clear();

}  // namespace gta6d::scenery
