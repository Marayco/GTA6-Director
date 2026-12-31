#pragma once

// Parser and checkpoint splicer for GTA VI build 1.0.2.1's script launch envelope
// (0x08D17348::0x2AF7) and its 72-byte checkpoint record (0x08D17348::0x6894).
// Pure core logic with zero OS dependencies so every edge case is unit-tested offline.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace gta6d {

inline constexpr uint64_t kEnvTagRoot = 0x08D1734800002AF7ull;
inline constexpr uint64_t kEnvTagFieldA = 0xE435BF6C00000842ull;
inline constexpr uint64_t kEnvTagFieldB = 0xE435BF6C00000109ull;
inline constexpr uint64_t kEnvTagMapEntry = 0xE435BF6C000004B8ull;
inline constexpr uint64_t kEnvTagBlob = 0x00000000C0000039ull;

inline constexpr uint64_t kEnvKeyParentRpc = 0x7DD40C3B2ED9079Eull;
inline constexpr uint64_t kEnvKeyCheckpoint = 0xE9CB98105C3E68A7ull;
inline constexpr uint64_t kEnvKeyService = 0x233C8D59889E32F0ull;
inline constexpr uint64_t kEnvKeyTriggerArea = 0x5AB60D79146B6B3Cull;

inline constexpr uint64_t kEnvTagCheckpoint6894 = 0x08D1734800006894ull;
inline constexpr uint64_t kEnvTagService0FAC = 0x08D1734800000FACull;
inline constexpr uint32_t kStoryActorServiceHash = 0x303B6E25u;
inline constexpr size_t kEnvCheckpointBlobSize = 72;

struct LaunchEnvelopeEntry {
  uint64_t key_hash = 0;
  uint64_t slot_index = 0;
  uint64_t tag = 0;
  size_t blob_offset = 0;
  uint32_t blob_size = 0;
};

struct LaunchEnvelopeInfo {
  bool valid = false;
  bool canonical_slots = false;
  uint32_t entry_count = 0;
  int checkpoint_index = -1;
  int checkpoint_key_count = 0;
  bool has_parent_rpc = false;
  bool has_story_service = false;
  bool has_trigger_area = false;
  uint32_t service_hash = 0;
  uint32_t service_id = 0;
  bool has_checkpoint_blob = false;
  uint32_t existing_checkpoint = 0;
  std::vector<LaunchEnvelopeEntry> entries;
};

// Validates and inspects a serialized 0x2AF7 launch envelope.
bool ParseLaunchEnvelope(const uint8_t* data, size_t size, LaunchEnvelopeInfo* out);

// Replaces or inserts a 72-byte 0x6894 checkpoint record for `checkpoint_hash` in sorted
// low-32-bit key order and renumbers all envelope slot indices. Returns false on invalid input.
bool SpliceCheckpointEnvelope(const uint8_t* src, size_t size, uint32_t checkpoint_hash,
                              std::vector<uint8_t>* out, std::string* mode = nullptr);

// Rewrites the {service_id, service_hash} pair of the embedded 0x0FAC service descriptor in place.
bool PatchEnvelopeServiceId(std::vector<uint8_t>* bytes, uint32_t service_id, uint32_t service_hash);

// The story's service among the descriptors that lie in a piece of the script heap: the highest id, which is the last the
// game gave, or `best` where none is higher; 0 for none. The game starts a script of the story's soon after a save is
// loaded and then perhaps not again for a long while: a plugin that comes later never sees the id in a launch.
uint32_t StoryServiceIn(const uint8_t* data, size_t size, uint32_t best = 0);

// Whether a script the game is about to start may be a mission's checkpoint instead: one of the helpers of the free world, which
// their keepers start again by themselves. Never one with an area to be walked into, nor a mission with a checkpoint of its own.
bool CanCarryAMission(const LaunchEnvelopeInfo& env);

}  // namespace gta6d
