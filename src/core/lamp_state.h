#pragma once

// How many of the game's lamps are switched off, for the log: a mission or a robbery switches them, and the same room lies dark in one
// session and lit in the next. Only counted and said. Nothing here touches the game (plugin/place_state.h does).
//
// The game's tables, of Xbox Series 1.0.2.1. A place with lamps, 0x30 bytes: +0x1C how many it has, +0x20 where their numbers are,
// +0x28 its name's hash, +0x2C 1 while it is switched on and 0 while it is off. A lamp, 0x18 bytes: +0x00 kind index, +0x04 subkind
// index, +0x08 the number of its place (all bits set for none), +0x0C preset/look index, +0x10 tag hash, +0x14 flags (bit 0 on,
// bits 1..2 preset mode: 0 TOD, 2 arr16 named preset, 6 arr32 fallback/held-at-slot, bit 3 forced 1.0 intensity); its number is its
// place in the table, and that of none 0. A subkind, 0x40 bytes: +0x04 arr16 count, +0x08 arr16 ptr (stride 0x10, +0x00 preset hash),
// +0x14 arr32 count, +0x18 arr32 ptr (stride 0x20, +0x00 preset hash), +0x30 subkind hash, +0x34 active slot, +0x38 override active.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gta6d {

inline constexpr size_t kLampPlaceBytes = 0x30, kLampBytes = 0x18, kLampSubkindBytes = 0x40;
inline constexpr size_t kLampArr16Bytes = 0x10, kLampArr32Bytes = 0x20;
inline constexpr uint8_t kLampFlagOn = 0x01;
inline constexpr uint8_t kLampFlagPresetMask = 0x06;
inline constexpr uint8_t kLampFlagArr16Preset = 0x02;
inline constexpr uint8_t kLampFlagArr32Preset = 0x06;
inline constexpr uint8_t kLampFlagForcedIntensity = 0x08;
inline constexpr uint32_t kMostLampSubkinds = 4096, kMostLampPresets = 1024;
inline constexpr float kLampsWithin = 60.0f;   // metres from the camera

struct LampEntry {
  uint32_t kind = 0;
  uint32_t subkind = 0;
  uint32_t place = 0xFFFFFFFF;
  uint32_t preset_index = 0;
  uint32_t tag = 0;
  uint8_t flags = 0;
  bool on() const { return (flags & kLampFlagOn) != 0; }
  uint8_t preset_mode() const { return static_cast<uint8_t>(flags & kLampFlagPresetMask); }
  bool has_preset() const {
    const uint8_t mode = preset_mode();
    return mode == kLampFlagArr16Preset || mode == kLampFlagArr32Preset;
  }
};
// Parses one 0x18-byte lamp entry from the game's table.
LampEntry ReadLampEntry(const uint8_t* bytes);

struct LampSubkindInfo {
  uint32_t arr16_count = 0;
  uint64_t arr16_at = 0;
  uint32_t arr32_count = 0;
  uint64_t arr32_at = 0;
  uint32_t hash = 0;
  uint32_t active_slot = 0xFFFFFFFF;
  bool override_active = false;
};
// Parses one 0x40-byte lamp subkind record. False if pointers are null or counts are impossible.
bool ReadLampSubkind(const uint8_t* bytes, LampSubkindInfo* out);

struct LampsSeen {
  static constexpr size_t kMostNames = 8;
  size_t places = 0, places_off = 0;
  std::vector<uint32_t> names_off;   // the names' hashes of the first of those that are off
  size_t lamps = 0, off = 0;
  std::optional<std::vector<uint32_t>> around;   // the numbers of the lamps near the camera, in order, each once; none: not looked for
  size_t around_off = 0, around_held = 0;
};
// Whether the game can have so many places and lamps.
bool CanBeLamps(uint32_t places, uint32_t lamps);
// The next places, and after all of them the next lamps, as the game has them: counted in. False for some that cannot be.
bool AddLampPlaces(const uint8_t* bytes, size_t count, LampsSeen* seen);
bool AddLamps(const uint8_t* bytes, size_t count, LampsSeen* seen);

// "lamps: 12 of 117570 are switched off, and 3 of 3597 places with lamps (0x1b9b3cdb ...); within 60 m of the camera 4 of 37;
// timecycle modifier 45; 21:05". `seen` null, `modifier` none and `hour` below 0: not read. `modifier` below 0: none is on.
std::string LampsText(const LampsSeen* seen, std::optional<int> modifier, double hour);

}  // namespace gta6d
