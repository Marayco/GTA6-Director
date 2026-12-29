#include "plugin/exposure.h"

#include <cstdint>
#include <cstring>

#include <kinhook/core/memory.hpp>

#include "plugin/game_image.h"
#include "plugin/log.h"

namespace gta6d::exposure {
namespace {

using kinhook::memory::ReadSafe;
using kinhook::memory::WriteSafe;

// Where the game itself gives the order: mov dword [kFramesLeft], 3, and back. These bytes are in its code once.
constexpr uint32_t kFramesLeft = 0x7659800, kGivesIt = 0x555323B;
constexpr uint8_t kGivesItSo[] = {0xC7, 0x05, 0xBB, 0x65, 0x10, 0x02, 0x03, 0x00, 0x00, 0x00, 0xE9, 0x6C, 0xFE, 0xFF, 0xFF};
constexpr uint32_t kAnew = 3;

}  // namespace

bool Known() {
  const uintptr_t base = game_image::Get().base;
  if (!base) return false;
  static const bool known = [base] {
    uint8_t code[sizeof kGivesItSo] = {};
    const bool same = ReadSafe(base + kGivesIt, code, sizeof code) && std::memcmp(code, kGivesItSo, sizeof code) == 0;
    if (!same) log::Line("exposure: the game's order to begin it anew is not where it is known to be: the world runs a moment instead");
    return same;
  }();
  return known;
}

bool BeginAnew() {
  if (!Known()) return false;
  const uintptr_t at = game_image::Get().base + kFramesLeft;
  uint32_t left = 0;
  if (!ReadSafe(at, &left, sizeof left) || left > kAnew) return false;
  return WriteSafe(at, &kAnew, sizeof kAnew);
}

}  // namespace gta6d::exposure
