#include "core/model_key.h"

#include <cstring>
#include <string>

namespace gta6d {
namespace {

uint64_t Rotl(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }

uint64_t Mix(uint64_t k) {
  k ^= k >> 33;
  k *= 0xff51afd7ed558ccdull;
  k ^= k >> 33;
  k *= 0xc4ceb9fe1a85ec53ull;
  k ^= k >> 33;
  return k;
}

char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

}  // namespace

uint64_t ModelKey(std::string_view name) {
  if (name.size() == 18 && name[0] == '0' && (name[1] == 'x' || name[1] == 'X')) {
    uint64_t key = 0;
    bool hex = true;
    for (size_t i = 2; i < name.size() && hex; ++i) {
      const char c = Lower(name[i]);
      const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
      hex = digit >= 0;
      key = (key << 4) | static_cast<uint64_t>(digit < 0 ? 0 : digit);
    }
    if (hex) return key;
  }
  std::string lower(name);
  for (char& c : lower) c = Lower(c);
  const uint8_t* data = reinterpret_cast<const uint8_t*>(lower.data());
  const size_t length = lower.size();
  const size_t blocks = length / 16;
  const uint64_t c1 = 0x87c37b91114253d5ull;
  const uint64_t c2 = 0x4cf5ad432745937full;
  uint64_t h1 = 0;
  uint64_t h2 = 0;
  for (size_t i = 0; i < blocks; ++i) {
    uint64_t k1 = 0;
    uint64_t k2 = 0;
    std::memcpy(&k1, data + i * 16, 8);
    std::memcpy(&k2, data + i * 16 + 8, 8);
    k1 *= c1;
    k1 = Rotl(k1, 31);
    k1 *= c2;
    h1 ^= k1;
    h1 = Rotl(h1, 27);
    h1 += h2;
    h1 = h1 * 5 + 0x52dce729;
    k2 *= c2;
    k2 = Rotl(k2, 33);
    k2 *= c1;
    h2 ^= k2;
    h2 = Rotl(h2, 31);
    h2 += h1;
    h2 = h2 * 5 + 0x38495ab5;
  }
  const uint8_t* tail = data + blocks * 16;
  const size_t rest = length & 15;
  uint64_t k1 = 0;
  uint64_t k2 = 0;
  for (size_t i = rest; i > 8; --i) k2 ^= static_cast<uint64_t>(tail[i - 1]) << ((i - 9) * 8);
  if (rest > 8) {
    k2 *= c2;
    k2 = Rotl(k2, 33);
    k2 *= c1;
    h2 ^= k2;
  }
  for (size_t i = rest < 8 ? rest : 8; i > 0; --i) k1 ^= static_cast<uint64_t>(tail[i - 1]) << ((i - 1) * 8);
  if (rest > 0) {
    k1 *= c1;
    k1 = Rotl(k1, 31);
    k1 *= c2;
    h1 ^= k1;
  }
  h1 ^= length;
  h2 ^= length;
  h1 += h2;
  h2 += h1;
  h1 = Mix(h1);
  h2 = Mix(h2);
  h1 += h2;
  return h1;
}

uint32_t Joaat(std::string_view name) {
  uint32_t h = 0;
  for (const char raw : name) {
    h += static_cast<uint8_t>(Lower(raw));
    h += h << 10;
    h ^= h >> 6;
  }
  h += h << 3;
  h ^= h >> 11;
  h += h << 15;
  return h;
}

std::string KeyName(uint64_t key) {
  static const char kDigits[] = "0123456789ABCDEF";
  std::string name = "0x";
  for (int shift = 60; shift >= 0; shift -= 4) name.push_back(kDigits[(key >> shift) & 0xF]);
  return name;
}

}  // namespace gta6d
