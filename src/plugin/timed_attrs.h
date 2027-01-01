#pragma once

// Prevents the game's per-entity timed attribute component (Xbox Series 1.0.2.1, game+0x51D7140) from overflowing
// the global 40,000-slot component queue during sub-millisecond export steps and standing frames (core/timed_attrs.h).

#include <cstdint>

namespace gta6d::timed_attrs {

struct Stats {
  bool in = false;
  bool faulted = false;
  uint64_t ticks = 0;
  uint64_t compacted = 0;
  uint64_t dropped = 0;
};

// Installs the hook on the timed attribute update routine. Safe to call once on plugin start.
bool Install();
// Removes the hook and drains active calls before plugin unload.
bool Remove();
Stats Get();

}  // namespace gta6d::timed_attrs
