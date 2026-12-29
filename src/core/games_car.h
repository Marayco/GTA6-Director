#pragma once

// One of the game's own vehicles that the person sat in while they recorded, or somebody who goes with them. The film plays it
// (plugin/vehicles.h Adopt), which stands it where the film has it, or, where a script of the game has it, one of its own: on
// 2026-12-28 a mission's truck was put to the film's first frame and let go there, and the mission began anew seconds later.
//
// Nothing here asks the game.

#include <cmath>
#include <cstdint>

namespace gta6d {

// Whose it was as the recording ended. `read`: the game said so; `script`: the script's thread that has it, 0 for none; `ours`:
// that is the Director's own claim on it.
struct GamesCarOwner {
  bool read = false;
  int32_t script = 0;
  bool ours = false;
};
// Whether the film may have it. Else it makes its own, and the game's is out of the picture meanwhile (core/city_rule.h StandsTwice).
inline bool FilmMayHave(const GamesCarOwner& owner) { return owner.read && (owner.script == 0 || owner.ours); }

}  // namespace gta6d
