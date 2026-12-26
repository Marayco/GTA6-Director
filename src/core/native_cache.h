#pragma once

// Where each native's handler was found in one game image, kept between plugin loads (the latency pass, 2026-12-18).
//
// Binding the natives reads the start of every function of the game's image: from 50 ms to 5.7 s on the same game,
// as much of that code as Windows had paged out (this machine has 16 GB and the game uses most of it). The handlers
// found are written down with the image's timestamp and size; the next plugin in that image reads them back, and
// each is checked by the same reading as the scan (plugin/natives.cpp IdOf) on its own function only. One that does
// not match, or a file of another image, and the whole image is scanned again.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace gta6d {

struct CachedNative {
  uint64_t id = 0;
  uint32_t begin = 0;   // the handler's function, as offsets from the image's base
  uint32_t end = 0;
};

struct NativeCache {
  uint32_t timestamp = 0;   // the image's PE timestamp
  uint32_t size = 0;        // and its SizeOfImage
  std::vector<CachedNative> natives;
};

// The number goes up when handlers are told in another way: a longer list of the same image is never written over.
inline constexpr char kNativeCacheHeader[] = "gta6director natives 1";

// The file's name for an image.
inline std::string NativeCacheName(uint32_t timestamp, uint32_t size) {
  char name[64];
  std::snprintf(name, sizeof name, "natives-%u-%08X.txt", timestamp, size);
  return name;
}

inline std::string NativeCacheText(const NativeCache& cache) {
  std::string text = kNativeCacheHeader;
  char line[64];
  std::snprintf(line, sizeof line, "\n%u %08X %zu\n", cache.timestamp, cache.size, cache.natives.size());
  text += line;
  for (const CachedNative& one : cache.natives) {
    std::snprintf(line, sizeof line, "%016llX %08X %08X\n", static_cast<unsigned long long>(one.id), one.begin, one.end);
    text += line;
  }
  return text;
}

// False for text that is not a whole cache (a file cut short says how many it holds, and holds fewer).
inline bool ReadNativeCache(const std::string& text, NativeCache* out) {
  const size_t header = text.find('\n');
  if (header == std::string::npos || text.compare(0, header, kNativeCacheHeader) != 0) return false;
  const char* at = text.c_str() + header + 1;
  char* next = nullptr;
  NativeCache cache;
  cache.timestamp = static_cast<uint32_t>(std::strtoul(at, &next, 10));
  if (next == at) return false;
  at = next;
  cache.size = static_cast<uint32_t>(std::strtoul(at, &next, 16));
  if (next == at) return false;
  at = next;
  const unsigned long long count = std::strtoull(at, &next, 10);
  if (next == at || count == 0 || count > 100000) return false;
  at = next;
  cache.natives.reserve(static_cast<size_t>(count));
  for (unsigned long long i = 0; i < count; ++i) {
    CachedNative one;
    one.id = std::strtoull(at, &next, 16);
    if (next == at) return false;
    at = next;
    one.begin = static_cast<uint32_t>(std::strtoul(at, &next, 16));
    if (next == at) return false;
    at = next;
    one.end = static_cast<uint32_t>(std::strtoul(at, &next, 16));
    if (next == at || one.end <= one.begin || one.id == 0) return false;
    at = next;
    cache.natives.push_back(one);
  }
  *out = std::move(cache);
  return true;
}

// How many a cache of this image holds; 0 when it is none, or another image's.
inline size_t CachedCount(const std::string& text, uint32_t timestamp, uint32_t size) {
  NativeCache cache;
  return ReadNativeCache(text, &cache) && cache.timestamp == timestamp && cache.size == size ? cache.natives.size() : 0;
}

}  // namespace gta6d
