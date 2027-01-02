#pragma once

#include <cstdint>
#include <cstring>

namespace gta6d {

// Tequila Native v1.1.0, render/screen.rs and shaders/screen.hlsl. The scene
// and interface share a draw. COVERED is bit zero of the third root constant.
// Require the exact layout, adjacent texture slots and plausible canvas size.
inline uint32_t TequilaScreenFlags(const void* data, unsigned count, unsigned parameter, unsigned offset) {
  if (!data || count != 23 || parameter || offset) return 0;
  uint32_t words[6];
  std::memcpy(words, data, sizeof(words));
  if (words[0] == UINT32_MAX || words[1] != words[0] + 1 || (words[2] & ~255u) || !(words[2] & 1u)) return 0;
  float width, height;
  std::memcpy(&width, words + 4, sizeof(width));
  std::memcpy(&height, words + 5, sizeof(height));
  return width >= 320 && height >= 180 && width <= 16384 && height <= 16384 ? words[2] : 0;
}

}  // namespace gta6d
