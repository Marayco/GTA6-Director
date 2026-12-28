#pragma once

// The array some of the game's natives hand back instead of filling the buffer they are given: an object of its scripts'
// own, behind a pointer in the first cell of that buffer. Its head has the count at +0x08, the room at +0x0C and the bytes
// of one element at +0x10; the elements begin at +0x28. It is the game's to free: read at once and never kept.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace gta6d {

constexpr size_t kScriptArrayHead = 0x28;

// How many elements it has, from its head; -1 when its elements are not of `size` bytes, or it cannot be such an array:
// more in it than it has room for, or than `most`.
inline int ScriptArrayCount(const void* head, uint32_t size, uint32_t most) {
  uint32_t said[3];   // count, room, the bytes of one
  std::memcpy(said, static_cast<const uint8_t*>(head) + 0x08, sizeof said);
  if (said[2] != size || said[0] > said[1] || said[0] > most) return -1;
  return static_cast<int>(said[0]);
}

}  // namespace gta6d
