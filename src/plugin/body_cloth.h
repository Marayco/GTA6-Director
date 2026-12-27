#pragma once

// Clothes that follow recorded movement (plugin/body_player.h). The game works out how cloth hangs in a job of its own,
// before it poses the skeleton, from the same frame of numbers: with the recording's put in only afterwards, a coat would
// hang on the body the animation meant. So the pose is written there first. The job (game+0x048B0590) is hooked on build
// 1.0.2.1 alone, once its first bytes were seen there; every reach is guarded, and a fault ends this for the run while
// the bodies go on.

#include <cstdint>
#include <string>

#include "core/health.h"

namespace gta6d::body_cloth {

// On the script thread, when someone moves as recorded: the hook goes in when it is not in yet. False with the reason, once
// written to the log.
bool HookIn(std::string* why);
void Allow(bool on);   // for checks in the game

struct State {
  bool in = false, allowed = true, faulted = false;
  uint64_t jobs = 0;       // of anyone's cloth
  uint64_t unknown = 0;    // whose numbers are laid out in another way than the body's: left as they are
  uint64_t followed = 0;   // of a body that moves as recorded
};
State Get();

// Takes the hook out. False when it had to stay, and with it the plugin.
bool Remove();

// How it stands, for plugin/health.h: from any thread, and nothing is tried by it.
health::Part Health();

}  // namespace gta6d::body_cloth
