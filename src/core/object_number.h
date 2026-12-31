#pragma once

// The two numbers the game has for one object of its store (Xbox Series 1.0.2.1; plugin/pools.h). They are not the same, and one is
// never found by looking for the other:
//   a handle     what the store itself gives, and what holders keep: bits 0 to 16 its place in the store, from bit 17 on which of those
//                that had the place it is. So a person's weapon has it at +0x18, and a lift its cab at +0x90.
//   the number   what the object has at +0x9C: bits 0 to 16 the place, 17 to 21 its kind, from bit 22 on which of those it is.

#include <cstdint>

namespace gta6d {

inline constexpr uint32_t kObjectPlaceBits = 0x1FFFF;
inline constexpr uint32_t kObjectKind = 4;

constexpr uint32_t ObjectNumberOfHandle(uint32_t handle) {
  const uint32_t which = (handle >> 17) & 0x3FFu;
  return which << 22 | kObjectKind << 17 | (handle & kObjectPlaceBits);
}

}  // namespace gta6d
