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

}  // namespace gta6d
