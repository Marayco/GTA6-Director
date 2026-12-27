#pragma once

// How often the game's lock has to be given back after one of its functions was cut off in the middle.
//
// The game's natives take one lock round what they read. It counts how often the thread that has it took it, and any
// other thread waits until the count is back at 0. A native that faults never gets to the end, where it gives the lock
// back: the rest of the game then waited for it for good.

#include <cstdint>

namespace gta6d {

// The lock as it lies in the game's memory: its owner in the upper half of `word`, and how often that one took it.
struct LockSeen {
  uint64_t word = 0;
  uint32_t count = 0;
  uint32_t owner() const { return static_cast<uint32_t>(word >> 32); }
};
inline constexpr uint32_t kNobody = 0xFFFFFFFFu;

// `before`: as it was before the function was called. `now`: right after this thread took it once more, so the owner is this
// thread. Returns how often it is to be given back, the one just taken among them.
inline uint32_t TimesToGiveBack(const LockSeen& before, const LockSeen& now) {
  if (now.owner() == kNobody || now.count == 0) return 0;
  const uint32_t had = before.owner() == now.owner() ? before.count : 0;
  return now.count > had ? now.count - had : 0;
}

}  // namespace gta6d
