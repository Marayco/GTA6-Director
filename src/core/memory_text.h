#pragma once

// How much memory the game and the plugin in it hold, and what else can run out, in words for the log (plugin/memory_watch.h).

#include <cstdint>
#include <cstdio>
#include <string>

namespace gta6d {

struct MemoryNow {
  uint64_t private_bytes = 0;     // the process's own; 0: not known
  uint64_t graphics_bytes = 0;    // what it uses on the graphics card; 0: not known
  uint64_t graphics_budget = 0;   // what Windows leaves it there before it moves things out; 0: not known
  uint32_t handles = 0;           // the process's, of Windows; 0: not known
  // The references scripts have of the game's people, vehicles and objects (plugin/pools.h): in use, at most at one time, and
  // how many there is room for; 0: not known. With none left the game ends itself.
  uint32_t references = 0, most_references = 0, room_for_references = 0;
  uint32_t made_references = 0;                     // for what the plugin asked, since it came: some of them may be gone
  uint32_t vehicles = 0, people = 0, things = 0;    // the game has; without any people that is not known
};

inline std::string Gigabytes(uint64_t bytes) {
  char text[32];
  std::snprintf(text, sizeof text, "%.1f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
  return text;
}

// "12.3 GB private, 9.1 GB of 11.2 GB on the graphics card, 5210 handles, 380 of 1850 references (at most 912,
// 45 made for the director), 210 vehicles, 96 people and 5120 things".
inline std::string MemorySaid(const MemoryNow& now) {
  std::string said = now.private_bytes ? Gigabytes(now.private_bytes) + " private" : "private not known";
  if (now.graphics_bytes) {
    said += ", " + Gigabytes(now.graphics_bytes);
    if (now.graphics_budget) said += " of " + Gigabytes(now.graphics_budget);
    said += " on the graphics card";
  } else {
    said += ", graphics card not known";
  }
  if (now.handles) said += ", " + std::to_string(now.handles) + " handles";
  if (now.room_for_references) {
    said += ", " + std::to_string(now.references) + " of " + std::to_string(now.room_for_references) + " references (at most " +
            std::to_string(now.most_references) + ", " + std::to_string(now.made_references) + " made for the director)";
  }
  if (now.people) {
    said += ", " + std::to_string(now.vehicles) + " vehicles, " + std::to_string(now.people) + " people and " + std::to_string(now.things) + " things";
  }
  return said;
}

}  // namespace gta6d
