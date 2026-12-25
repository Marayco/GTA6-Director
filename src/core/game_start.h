#pragma once

// Whether the game is still coming up, so that nothing of the director's may draw yet.
//
// Drawing over the game takes a Direct3D 12 device of the director's own, to find where the game presents its frames.
// Made while the game still builds its shaders, one can stop it for good. The game's scripts run once that is done, so
// their first tick is what is waited for. A copy that comes into a game that has run for a while (a new build swapped in
// while a notice holds the scripts) sees no tick either and has to draw all the same: an earlier copy has left word that
// the scripts ran, or the game is old enough to be past its start.

#include <cstdint>

namespace gta6d {

inline constexpr uint64_t kGameStartsWithinMs = 15 * 60000;   // 7 minutes were seen with little memory free

// `ticks`: script ticks this copy saw; `ran_before`: an earlier copy saw one; `age_ms`: how long the game's process runs.
inline bool GameStillStarts(uint64_t ticks, bool ran_before, uint64_t age_ms) {
  return ticks == 0 && !ran_before && age_ms < kGameStartsWithinMs;
}

inline constexpr const char* kGameStillStarts = "the game is still loading: open the editor again when you can move";

}  // namespace gta6d
