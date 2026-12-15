#pragma once

// The game's picture after a load, when the mission that would have brought it up is held.
//
// A load ends with the screen faded to black by the game itself, on the fade's third place (its
// places are 0 for the game's plain fades, 1 for its scripts' and 2 for a load; the highest one in
// use is what is shown). The story mission the load starts takes the loading screen away and has
// the load's fade lifted. With the mission held from the start (plugin/mission.h) nothing does:
// the game runs in free play behind a black screen (seen 2026-12-15).
//
// So the load's fade is lifted here, with the game's own call for it (its addresses are Xbox Series
// 1.0.2.1's: on another build nothing is tried), and only that one: a fade of the game's scripts or
// of the game itself is theirs.
//
// On the game's script thread only (plugin/script_tick.h).

#include <cstdint>

namespace gta6d::picture {

struct Fade {
  bool known = false;       // this build's fade can be read
  bool out = false;         // the screen is faded out (IS_SCREEN_FADED_OUT)
  bool loading = false;     // the loading screen is up (GET_IS_LOADING_SCREEN_ACTIVE)
  int place = -1;           // the place that is shown
  bool load_out = false;    // the load's place is the one shown and it is faded out
};
Fade Look();

// Takes the loading screen away and lifts the load's fade over `milliseconds`. False when there is
// none to lift, or on another build.
bool LiftLoadFade(int milliseconds);

}  // namespace gta6d::picture
