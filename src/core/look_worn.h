#pragma once

// Which of its model's looks a ped wears (GTA VI). The game puts what a ped wears together from records, and the first of
// them is the look the ped was made in: its key says which (the look's id, and the hash its model's looks are filed under).
// The game asks the same of a ped itself. A ped whose look was built again as a whole (a character out of a scene, or one
// dressed by this plugin) has one record made of all it wears, which names no look.

#include <algorithm>
#include <cstdint>
#include <vector>

namespace gta6d {

// The first record's key, as read from the game (plugin/wardrobe.h FirstAsset).
struct AssetKey {
  uint32_t id = 0;
  uint32_t filed = 0;
  uint8_t type = 0;
};
inline constexpr uint8_t kLookAsset = 4;    // a look of a model
inline constexpr uint8_t kBuiltAsset = 3;   // built again as a whole

enum class LookSeen : uint8_t { Unread, Listed, NotListed, Built };

// The look (from 0) of a ped whose first record has `key`, for a model whose looks have `ids`, filed under `filed`; -1 with
// `seen` saying why for one that is none of them.
inline int LookWorn(const AssetKey& key, const std::vector<uint32_t>& ids, uint32_t filed, LookSeen* seen) {
  *seen = key.type == kBuiltAsset ? LookSeen::Built : LookSeen::NotListed;
  if (key.type != kLookAsset || key.id == 0 || filed == 0 || key.filed != filed) return -1;
  const auto found = std::find(ids.begin(), ids.end(), key.id);
  if (found == ids.end()) return -1;
  *seen = LookSeen::Listed;
  return static_cast<int>(found - ids.begin());
}

}  // namespace gta6d
