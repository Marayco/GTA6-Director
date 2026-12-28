#pragma once

// How much memory the game and the plugin in it hold, in words for the log (plugin/memory_watch.h).

#include <cstdint>
#include <cstdio>
#include <string>

namespace gta6d {

struct MemoryNow {
  uint64_t private_bytes = 0;     // the process's own; 0: not known
  uint64_t graphics_bytes = 0;    // what it uses on the graphics card; 0: not known
  uint64_t graphics_budget = 0;   // what Windows leaves it there before it moves things out; 0: not known
};

inline std::string Gigabytes(uint64_t bytes) {
  char text[32];
  std::snprintf(text, sizeof text, "%.1f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
  return text;
}

// "12.3 GB private, 9.1 GB of 11.2 GB on the graphics card".
inline std::string MemorySaid(const MemoryNow& now) {
  std::string said = now.private_bytes ? Gigabytes(now.private_bytes) + " private" : "private not known";
  if (!now.graphics_bytes) return said + ", graphics card not known";
  said += ", " + Gigabytes(now.graphics_bytes);
  if (now.graphics_budget) said += " of " + Gigabytes(now.graphics_budget);
  return said + " on the graphics card";
}

}  // namespace gta6d
