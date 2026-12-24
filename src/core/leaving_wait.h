#pragma once

// How long a step of the plugin's way out waits for the game's scripts to run. Each step (the camera, the film, the
// people, the vehicles, the props) asks for its own time, and while the scripts stand every one of them waited it out:
// close to a minute, all for the same thing. They share what is waited in vain: once it is used up, each only looks in
// for a moment. What cannot be taken out then is written down for the next plugin (core/left_behind.h).

#include <algorithm>
#include <cstdint>

namespace gta6d {

inline constexpr uint32_t kLeavingInAllMs = 15000;   // a notice of the game's is answered in some 4 s (plugin/notices.h)
inline constexpr uint32_t kLeavingLeastMs = 500;     // scripts that run again are found by the next step all the same

// `asked`: the step's own time; `stood`: what the steps before it waited without the scripts coming.
constexpr uint32_t LeavingWait(uint32_t asked, uint32_t stood) {
  const uint32_t left = stood < kLeavingInAllMs ? kLeavingInAllMs - stood : 0;
  return std::min(asked, std::max(left, kLeavingLeastMs));
}

}  // namespace gta6d
