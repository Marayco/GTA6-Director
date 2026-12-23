#pragma once

// Measures in the game where the performances' clips carry a body over the ground (core/performance_ways.h): each clip is
// told at moments of it to actors that stand by, and where the game has them then is read. `anim ways` runs it, to make
// data/performance_ways.txt; a film only reads that list.

#include <cstdint>
#include <string>
#include <vector>

namespace gta6d::clip_ways {

enum class What {
  Ways,      // where a clip carries the body: "<dictionary>|<clip>|<way>", those that go somewhere
  Heights,   // how far it is over or under its mark in the middle of a clip: "<dictionary>|<clip>|<millimetres>", from 3 cm
  Floors,    // how high the lower foot is over the mark, for the clips whose floor rises: "<dictionary>|<clip>|floor|<phase>:<millimetres>;..."
};
struct Measured {
  size_t next = 0;                    // the first performance of the list not looked at
  size_t looked_at = 0;
  std::vector<std::string> lines;
  std::vector<std::string> missing;   // those whose dictionary did not come: "<dictionary>|<clip>"
};
// Performances `first` and on of the list, `count` of them at the most, on these actors, each at its mark, for `most_ms`
// at the most. `ticks`: how many the game gets to put a body where a clip it was told has it. Off the script thread; the
// world has to run.
bool Measure(What what, const std::vector<uint64_t>& actors, size_t first, size_t count, int ticks, uint32_t most_ms, Measured* out,
             std::string* error);

}  // namespace gta6d::clip_ways
