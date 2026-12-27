#pragma once

// The two the game is played as, by the key of their model (core/model_key.h).

#include <cstdint>
#include <string>

#include "core/model_key.h"

namespace gta6d {

inline constexpr char kLuciaModel[] = "player_story000_00";
inline constexpr char kJasonModel[] = "player_story000_01";

// "Lucia" or "Jason"; empty for anybody else.
inline std::string LeadName(uint64_t model) {
  static const uint64_t lucia = ModelKey(kLuciaModel), jason = ModelKey(kJasonModel);
  return model == lucia ? "Lucia" : model == jason ? "Jason" : std::string();
}
inline bool IsLeadModel(uint64_t model) { return !LeadName(model).empty(); }

// The game puts the lead nobody plays away, about two seconds after the switch, when they go with nobody: unseen, frozen,
// and set down under a far corner of the map (2026-12-26). That is no place of theirs: a recording keeps them where they
// last stood. In a vehicle they sit where it goes. `moved`: metres since the tick before; the flags may be a tick apart.
inline bool LeadIsPutAway(bool lead, bool seen, bool frozen, bool in_vehicle, float moved) {
  return lead && !in_vehicle && !seen && (frozen || moved > 50.0f);
}

// Who is put back where the character stood before an actor's take: the one played now when it is the lead that was `moved`,
// which the game may have made anew after a death; else, the person having gone over to the other, the one that was moved,
// while the game still has it. By the keys of their models, 0 for one that could not be read.
enum class GoesBack { Nobody, Player, Moved };
inline GoesBack WhoGoesBack(uint64_t moved, uint64_t player, bool moved_exists) {
  if (player != 0 && player == moved) return GoesBack::Player;
  return moved_exists ? GoesBack::Moved : GoesBack::Nobody;
}

}  // namespace gta6d
