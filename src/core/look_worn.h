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
// Why somebody has no look, for the log.
inline const char* WhyNoLook(LookSeen seen) {
  switch (seen) {
    case LookSeen::Listed: return "it was read";
    case LookSeen::NotListed: return "what they wore is no look of their model";
    case LookSeen::Built: return "it was built again as a whole";
    case LookSeen::Unread: break;
  }
  return "the game said nothing";
}

// Whether the people of the story (the game's models "cs_...") whose look says nothing are asked for it as long as they are there,
// and read piece by piece as the leads are, once each. Off: they are read as everybody is, six times and no more. Whether it is
// needed has to be seen in a recording of a cutscene first: the log has a line for each of them who was left without a look, with
// why ("recording: cs_... has no look"), beside how many looks were read ("record: the look of ... people was read"). In the
// street 90 of 94 were. On when somebody of a cutscene is built as a whole or in no look of theirs; the reads of the clothes
// then have to stay as short as that line says they are now.
inline constexpr bool kStoryPeopleByPieces = false;

// When a look that could not be read is asked for again: half a second later, as the game may be putting them together yet. After
// kMostWornLookReads times no more, but for one of the story who is read by pieces (`by_pieces`): every two seconds then.
inline constexpr int kMostWornLookReads = 6;
inline constexpr double kWornLookAgain = 0.5, kStoryLookAgain = 2.0;   // seconds
inline bool LookReadAgain(int reads, bool by_pieces) { return by_pieces || reads < kMostWornLookReads; }
inline double LookReadAgainIn(int reads, bool by_pieces) {
  return by_pieces && reads >= kMostWornLookReads ? kStoryLookAgain : kWornLookAgain;
}
// Whether their pieces are read too, their look having been `seen` so.
inline bool PiecesReadToo(LookSeen seen, bool by_pieces) {
  return by_pieces && (seen == LookSeen::Built || seen == LookSeen::NotListed);
}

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
