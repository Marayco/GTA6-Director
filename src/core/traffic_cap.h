#pragma once

// The lasting upper limit of the game's own traffic (1.0.2.1: the float at game+0xA4A7D1C, 1 as the game starts). The game
// takes the smaller of it and the density told for the frame, and sets the density back each frame, but never this. Up to
// 0.2.9 a film with a recorded street told it 0 every tick, taken for a native that holds for its frame only: from the first
// such film on no traffic came any more until the game was started again. No native that sets it is told now, the density of
// each frame is enough. One set to 0 by an older Director in this process is put back once as the plugin comes.
//
// Nothing here asks the game.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace gta6d {

enum class CapHeal { kLeft, kWaits, kBack };

// What to do with the limit as the plugin comes. Only a 0 is ours, and only while no script of the game has the person's
// character: a mission may close its streets so, and is waited for. Anything between is somebody's wish.
inline CapHeal HealTrafficCap(float cap, bool mission) {
  if (cap != 0.0f) return CapHeal::kLeft;
  return mission ? CapHeal::kWaits : CapHeal::kBack;
}

// Where the limit lies, by the code of the native that puts it back to 1, from its handler on: the second call in it loads
// the 1 and goes on to the instruction that writes the limit. `read(at, out, bytes)` copies the game's code, or says it cannot
// be read. 0 where anything is not as it was read.
template <typename Read>
uintptr_t TrafficCapFrom(uintptr_t handler, const Read& read) {
  const auto to = [](uintptr_t after, const uint8_t* rel) {
    int32_t by = 0;
    std::memcpy(&by, rel, sizeof by);
    return after + static_cast<uintptr_t>(static_cast<intptr_t>(by));
  };
  uint8_t code[31];
  constexpr uint8_t kStart[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x83, 0x79, 0x10, 0x00, 0x78, 0x21, 0x48, 0x8D, 0x35};
  constexpr uint8_t kCalls[] = {0x48, 0x89, 0xF1, 0xE8};
  if (!handler || !read(handler, code, sizeof code) || std::memcmp(code, kStart, sizeof kStart) != 0 ||
      std::memcmp(code + 18, kCalls, sizeof kCalls) != 0 || code[26] != 0xE8) {
    return 0;
  }
  const uintptr_t clears = to(handler + 31, code + 27);
  constexpr uint8_t kLoads[] = {0xC5, 0xFA, 0x10, 0x05};
  float one = 0;
  if (!read(clears, code, 13) || std::memcmp(code, kLoads, sizeof kLoads) != 0 || code[8] != 0xE9 ||
      !read(to(clears + 8, code + 4), &one, sizeof one) || one != 1.0f) {
    return 0;
  }
  const uintptr_t writes = to(clears + 13, code + 9);
  constexpr uint8_t kWrites[] = {0xC5, 0xFA, 0x11, 0x05};
  if (!read(writes, code, 9) || std::memcmp(code, kWrites, sizeof kWrites) != 0 || code[8] != 0xC3) return 0;
  return to(writes + 8, code + 4);
}

}  // namespace gta6d
