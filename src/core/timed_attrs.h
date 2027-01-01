#pragma once

// Compaction and sub-millisecond time remainder for the game's per-entity timed attribute list (plugin/timed_attrs.cpp).
//
// In build 1.0.2.1, the game's timed attribute component ticks its millisecond timers by truncating
// (int)(1000.0f * accum_dt) and then zeroing accum_dt even when the truncated result is 0 ms. During
// sub-millisecond export steps (high/maximum motion blur) and standing frames (kStandStep / kCreepStep),
// per-frame 55 ms attribute modifiers accumulate hundreds of duplicate entries per ped without expiring
// and replay every entry into the fixed 40,000-slot global queue on each tick, overflowing it (int 3).

#include <cmath>
#include <cstdint>
#include <cstring>

namespace gta6d {

// Exact 24-byte (0x18) entry in the game's timed-attribute array ([comp + 0x70], count at [comp + 0x6C]).
struct TimedAttrEntry {
  uint64_t key = 0;      // +0x00 attribute key hash (high 32 bits)
  uint32_t value = 0;    // +0x08 payload (float or integer)
  uint32_t type = 0;     // +0x0C value type
  uint32_t flags = 0;    // +0x10 modifier flags (bit 0 / bit 17 = overwrite; bits 1..4 = combine; bit 16 = decay)
  uint32_t rem_ms = 0;   // +0x14 remaining duration in milliseconds
};
static_assert(sizeof(TimedAttrEntry) == 24, "TimedAttrEntry must match the game's 0x18-byte entry");

// Flags that change combining, special dispatch, or per-tick linear decay: never deduplicated.
inline constexpr uint32_t kTimedAttrNoDedupMask = 0x1019Eu;
// Flags that unconditionally overwrite an existing active entry of the same key (0x529AA10).
inline constexpr uint32_t kTimedAttrOverwriteMask = 0x20001u;
// Safety ceiling per entity: pool_99AB2A8 holds at most 300 entities, so 300 * 64 = 19,200 stays well under the 40,000-slot queue.
inline constexpr uint32_t kMaxTimedAttrsPerEntity = 64;

inline bool IsPureOverwriteTimedAttr(uint32_t flags) {
  return (flags & kTimedAttrNoDedupMask) == 0 && (flags & kTimedAttrOverwriteMask) != 0;
}

// Compacts `entries[0 .. count-1]` in place without allocating memory, preserving chronological order.
// 1. Drops any pure-overwrite entry that is completely shadowed by a later entry with the same (key, type, flags)
//    and remaining duration >= the older entry's remaining duration.
// 2. If `max_entries > 0` and more than `max_entries` still survive, keeps the newest `max_entries`.
// Returns the new entry count (<= count).
inline uint32_t CompactTimedAttrs(TimedAttrEntry* entries, uint32_t count, uint32_t max_entries = kMaxTimedAttrsPerEntity) {
  if (!entries || count <= 1) return count;
  uint32_t write = count;
  for (uint32_t idx = count; idx-- > 0;) {
    const TimedAttrEntry& e = entries[idx];
    bool shadowed = false;
    if (IsPureOverwriteTimedAttr(e.flags)) {
      for (uint32_t j = write; j < count; ++j) {
        if (entries[j].key == e.key && entries[j].type == e.type && entries[j].flags == e.flags &&
            entries[j].rem_ms >= e.rem_ms) {
          shadowed = true;
          break;
        }
      }
    }
    if (!shadowed) {
      --write;
      if (write != idx) entries[write] = e;
    }
  }
  uint32_t kept = count - write;
  if (max_entries > 0 && kept > max_entries) {
    write += kept - max_entries;
    kept = max_entries;
  }
  if (write > 0 && kept > 0) {
    std::memmove(entries, entries + write, static_cast<size_t>(kept) * sizeof(TimedAttrEntry));
  }
  return kept;
}

// Sub-millisecond remainder in seconds left over after truncating (accum_before + step_dt) to whole milliseconds.
inline float SubMillisecondRemainder(float accum_before, float step_dt) {
  if (!std::isfinite(accum_before) || !std::isfinite(step_dt)) return 0.0f;
  const float base = accum_before > 0.0f ? accum_before : 0.0f;
  const float step = step_dt > 0.0f ? step_dt : 0.0f;
  const float total = base + step;
  if (!(total > 0.0f)) return 0.0f;
  const float whole_ms = std::floor(total * 1000.0f);
  const float rem = total - whole_ms * 0.001f;
  if (!(rem > 0.0f)) return 0.0f;
  return rem < 0.000999f ? rem : 0.000999f;
}

}  // namespace gta6d
