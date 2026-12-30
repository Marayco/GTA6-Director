#pragma once

// Which of the game's script threads the plugin's tick runs in (plugin/script_tick.cpp). The tick is the
// handler of PLAYER_PED_ID, which many scripts call; an election watches the callers for a second and the
// tick then runs in one of them only. The one that called in the most frames, and of those that called within
// kElectSlack frames of the most, the oldest (the lowest id): the game's flow is thread 2 and runs as long as
// the game, while another can be a short script's, or one that stands. On 2026-12-16 thread 101 won by one
// frame over thread 2, and when the free camera went off it stood for 20 s: the plugin's jobs waited, and a
// swap of the plugin left the film's people in the game.

#include <cstdint>
#include <vector>

namespace gta6d {

struct ThreadCalls {
  int64_t id = 0;
  int64_t frames = 0;   // frames of the election it called in
};

inline constexpr int64_t kElectSlack = 3;
inline constexpr int64_t kGameFlowThread = 2;

// The thread elected among `seen`; -1 when none called.
inline int64_t ElectedThread(const std::vector<ThreadCalls>& seen) {
  int64_t most = 0;
  for (const ThreadCalls& calls : seen) most = calls.frames > most ? calls.frames : most;
  if (most <= 0) return -1;
  // The permanent game-flow thread (2) wins whenever it ran on at least half the frames: StandsIn covers
  // the occasional frame it skips, whereas a transient regional script (e.g. thread 26 on 2026-12-29) can
  // unload after a cross-map travel and leave its thread-keyed FREEZE_ENTITY_POSITION lock stuck on the player.
  for (const ThreadCalls& calls : seen) {
    if (calls.id == kGameFlowThread && calls.frames > 0 && calls.frames * 2 >= most) return kGameFlowThread;
  }
  int64_t chosen = -1;
  for (const ThreadCalls& calls : seen) {
    if (calls.frames <= 0 || calls.frames + kElectSlack < most) continue;
    if (chosen < 0 || calls.id < chosen) chosen = calls.id;
  }
  return chosen;
}

}  // namespace gta6d
