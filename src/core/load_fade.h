#pragma once

// When the black screen a load leaves is to be lifted by the director.
//
// The game fades to black for a load, and the story mission the load starts has that fade lifted.
// With the mission held (World > Hold the mission) nobody lifts it: the game went on in free play
// behind a black screen (2026-12-15). So while the mission is held and none
// runs, a load's fade that has stood for kLoadFadeStandsMs is lifted (plugin/picture.h). Not sooner:
// the game's own flow gets its time first, and a fade it lifts itself is never touched.

#include <cstdint>

namespace gta6d {

inline constexpr uint64_t kLoadFadeStandsMs = 6000;

struct LoadFadeWatch {
  bool standing = false;
  uint64_t since = 0;   // when it was first seen standing, in milliseconds
};

// Called now and then with what is seen at `now_ms`: `holding` (the person wants the mission held and
// it can be), `player` (there is a character to play), `mission` (a mission has the character) and
// `load_out` (the load's fade is what is shown, and it is out). True when the fade is to be lifted
// now; the watch then begins anew, so a lift that did not take is tried again after the same wait.
inline bool LiftLoadFadeNow(LoadFadeWatch* watch, bool holding, bool player, bool mission, bool load_out, uint64_t now_ms) {
  if (!holding || !player || mission || !load_out) {
    watch->standing = false;
    return false;
  }
  if (!watch->standing) {
    watch->standing = true;
    watch->since = now_ms;
    return false;
  }
  if (now_ms - watch->since < kLoadFadeStandsMs) return false;
  watch->standing = false;
  return true;
}

}  // namespace gta6d
