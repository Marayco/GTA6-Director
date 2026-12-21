#include "plugin/clip_player.h"

#include <windows.h>

#include <cstring>

#include <kinhook/core/memory.hpp>

#include "plugin/game_image.h"
#include "plugin/log.h"

namespace gta6d::clip_player {
namespace {

constexpr uint64_t kPlayEntityScriptedAnim = 0xB818030E885E113Aull;   // (entity, the block's pointer)
constexpr uint64_t kRequestAnimDict = 0xCDE06B4B579D5D52ull;          // (hash)
constexpr uint64_t kRemoveAnimDict = 0xAC5CC2B9B89CEBAFull;           // (hash)
constexpr uint64_t kHasAnimDictLoaded = 0xFF64BF35D8009017ull;        // (hash) -> bool
constexpr uint64_t kDoesAnimDictExist = 0xF280EAF2AC80BB34ull;        // (hash) -> bool
constexpr uint32_t kBuild = 1794606036;                                // Xbox Series 1.0.2.1

// The dictionary store, as offsets into the image of 1.0.2.1 (game+0x446CCC0, HAS_ANIM_DICT_LOADED's implementation,
// and game+0x1396220, the clip lookup):
constexpr uint32_t kRemapCountRva = 0x07BDF420, kRemapTableRva = 0x07BDF428;   // u32 count (a power of two), {u32 from, u32 to}[]
constexpr uint32_t kEntriesRva = 0x0AB3CE78, kBucketsRva = 0x0AB3CE88, kBucketCountRva = 0x0AB3CE90;   // {u32 hash, u32 slot, u32 next}
constexpr uint32_t kPoolRva = 0x0AB3CDF8;   // +56 the objects, +64 their size, +96 a bit for each slot in use
constexpr uint32_t kSlotMask = 0x3FFFFF;
constexpr uint32_t kMapOff = 0x48, kMapCountOff = 0x50;   // in a dictionary: its clips' buckets and their count
constexpr uint32_t kClipNameOff = 0x28;                   // in a clip: { char* text, u16 length }
constexpr uint32_t kClipSecondsOff = 0x78;                // in a clip: its length, seconds

template <typename T>
bool Read(uintptr_t at, T* out) {
  return at >= 0x10000 && kinhook::memory::ReadSafe(at, out, sizeof(T));
}

bool ThisBuild(std::string* why) {
  const game_image::Image& image = game_image::Get();
  if (!image.base) {
    if (why) *why = "the game's image was not found";
    return false;
  }
  if (image.timestamp != kBuild) {
    if (why) *why = "the clip player is read from build 1.0.2.1 only";
    return false;
  }
  return true;
}

// The object of a loaded dictionary, 0 when there is none.
uintptr_t DictObject(uint32_t hash, std::string* why) {
  const uintptr_t base = game_image::Get().base;
  uint32_t remaps = 0;
  uintptr_t table = 0;
  if (Read(base + kRemapCountRva, &remaps) && remaps && (remaps & (remaps - 1)) == 0 && Read(base + kRemapTableRva, &table)) {
    uint32_t at = hash & (remaps - 1);
    for (uint32_t tries = 0; tries < remaps; ++tries) {
      uint32_t pair[2] = {};
      if (!Read(table + 8ull * at, &pair) || pair[0] == 0) break;
      if (pair[0] == hash) {
        hash = pair[1];
        break;
      }
      at = (at + 1) & (remaps - 1);
    }
  }
  uintptr_t buckets = 0, entries = 0;
  uint32_t count = 0;
  if (!Read(base + kBucketsRva, &buckets) || !Read(base + kEntriesRva, &entries) || !Read(base + kBucketCountRva, &count) ||
      !count) {
    if (why) *why = "the dictionary store was not readable";
    return 0;
  }
  uint32_t entry = 0;
  if (!Read(buckets + 4ull * (hash % count), &entry)) return 0;
  uint32_t found[3] = {};
  for (int steps = 0; entry != 0xFFFFFFFFu && steps < 4096; ++steps) {
    if (!Read(entries + 12ull * entry, &found)) return 0;
    if (found[0] == hash) break;
    entry = found[2];
  }
  if (entry == 0xFFFFFFFFu || found[0] != hash) {
    if (why) *why = "the game has no such dictionary";
    return 0;
  }
  const uint32_t slot = found[1] & kSlotMask;
  uintptr_t objects = 0, bits = 0;
  uint32_t size = 0;
  uint8_t byte = 0;
  if (slot == kSlotMask || !Read(base + kPoolRva + 56, &objects) || !Read(base + kPoolRva + 64, &size) ||
      !Read(base + kPoolRva + 96, &bits) || !Read(bits + (slot >> 3), &byte) || !((byte >> (slot & 7)) & 1)) {
    if (why) *why = "the dictionary is not in memory: load it first";
    return 0;
  }
  uintptr_t object = 0;
  if (!Read(objects + static_cast<uintptr_t>(size) * slot, &object) || !object) {
    if (why) *why = "the dictionary is not in memory: load it first";
    return 0;
  }
  return object;
}

void PlayGuarded(const natives::Entity& ped, const uint8_t* block, bool* faulted) {
  __try {
    natives::Call(kPlayEntityScriptedAnim, natives::Args().E(ped).U(reinterpret_cast<uint64_t>(block)));
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    *faulted = true;
  }
}

}  // namespace

uint32_t Joaat(const std::string& text) {
  uint32_t h = 0;
  for (const char raw : text) {
    const unsigned char c = static_cast<unsigned char>(raw >= 'A' && raw <= 'Z' ? raw - 'A' + 'a' : raw);
    h += c;
    h += h << 10;
    h ^= h >> 6;
  }
  h += h << 3;
  h ^= h >> 11;
  h += h << 15;
  return h;
}

bool DictExists(uint32_t dict) { return natives::Call(kDoesAnimDictExist, natives::Args().I(static_cast<int32_t>(dict))).Bool(); }
void RemoveDict(uint32_t dict) { natives::Call(kRemoveAnimDict, natives::Args().I(static_cast<int32_t>(dict))); }
void RequestDict(uint32_t dict) { natives::Call(kRequestAnimDict, natives::Args().I(static_cast<int32_t>(dict))); }
bool DictLoaded(uint32_t dict) { return natives::Call(kHasAnimDictLoaded, natives::Args().I(static_cast<int32_t>(dict))).Bool(); }

bool Play(const natives::Entity& ped, const ClipAsk& ask, std::string* why) {
  if (!ThisBuild(why)) return false;
  if (!ask.dict || !ask.clip) {
    if (why) *why = "no dictionary or clip";
    return false;
  }
  // The block: 8 bytes the task does not read, then the fields (clip_player.h). Kept static: nothing reads it after
  // the call (the task copies what it takes), but the game is given no pointer into a stack that is gone.
  alignas(16) static uint8_t block[0x200];
  std::memset(block, 0, sizeof block);
  uint8_t* d = block + 8;
  std::memcpy(d + 0x00, &ask.dict, 4);
  std::memcpy(d + 0x04, &ask.clip, 4);
  std::memcpy(d + 0x08, &ask.phase, 4);
  std::memcpy(d + 0x0C, &ask.rate, 4);
  const float one = 1.0f;
  std::memcpy(d + 0x10, &one, 4);
  if (ask.filter) std::memcpy(d + 0x14, &ask.filter, 4);
  std::memcpy(d + 0x18, &ask.blend_in, 4);
  std::memcpy(d + 0x1C, &ask.blend_out, 4);
  std::memcpy(d + 0x20, &ask.time_ms, 4);
  std::memcpy(d + 0x30, &ask.flags, 8);
  std::memcpy(d + 0x38, &ask.flags2, 8);
  std::memcpy(d + 0x40, &ask.flags3, 8);
  const float blend = 8.0f;
  std::memcpy(d + 0x48, &blend, 4);
  if (ask.anchored) {
    std::memcpy(d + 0x50, ask.place, 12);
    std::memcpy(d + 0x60, ask.rotation, 12);
  }
  for (const auto& [offset, value] : ask.pokes) {
    if (offset + 4 <= sizeof block - 8) std::memcpy(d + offset, &value, 4);
  }
  bool faulted = false;
  PlayGuarded(ped, block, &faulted);
  if (faulted) {
    if (why) *why = "the game's clip player faulted";
    log::Line("clip: PLAY_ENTITY_SCRIPTED_ANIM faulted (%08X %08X)", ask.dict, ask.clip);
    return false;
  }
  return true;
}

bool ClipsOf(uint32_t dict, std::vector<ClipName>* out, std::string* why) {
  out->clear();
  if (!ThisBuild(why)) return false;
  const uintptr_t object = DictObject(dict, why);
  if (!object) return false;
  uintptr_t buckets = 0;
  uint32_t count = 0;
  if (!Read(object + kMapOff, &buckets) || !Read(object + kMapCountOff, &count) || count > 100000) {
    if (why) *why = "the dictionary's clips were not readable";
    return false;
  }
  for (uint32_t i = 0; i < count; ++i) {
    uintptr_t node = 0;
    if (!Read(buckets + 8ull * i, &node)) break;
    for (int steps = 0; node && steps < 4096; ++steps) {
      uint64_t three[3] = {};
      if (!Read(node, &three)) break;
      ClipName clip;
      clip.hash = static_cast<uint32_t>(three[0] & 0xFFFFFFFFu);
      struct {
        uint64_t text;
        uint16_t length;
      } name = {};
      if (Read(three[1] + kClipNameOff, &name) && name.text && name.length && name.length < 512) {
        std::string text(name.length, '\0');
        if (kinhook::memory::ReadSafe(name.text, text.data(), name.length)) {
          if (text.rfind("pack:/", 0) == 0) text.erase(0, 6);
          if (text.size() > 5 && text.compare(text.size() - 5, 5, ".clip") == 0) text.erase(text.size() - 5);
          clip.name = text;
        }
      }
      float seconds = 0;
      if (Read(three[1] + kClipSecondsOff, &seconds) && seconds > 0 && seconds < 3600) clip.seconds = seconds;
      out->push_back(std::move(clip));
      node = static_cast<uintptr_t>(three[2]);
    }
  }
  return true;
}

}  // namespace gta6d::clip_player
