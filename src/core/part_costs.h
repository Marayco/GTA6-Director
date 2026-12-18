#pragma once

// What each part of the plugin's frame costs (the latency pass, 2026-12-18): a step of the game's script tick, a part of
// the director's tick, the jobs other threads posted. Each part keeps its last time, a running average (about the last
// second at 30 frames a second), its worst and its total since the table was emptied; `tick parts` shows them,
// costliest first.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace gta6d {

struct PartCost {
  const char* name = "";   // a string that lives as long as the program (a literal)
  double last_ms = 0;
  double average_ms = 0;
  double worst_ms = 0;
  double total_ms = 0;
  uint64_t runs = 0;
};

inline constexpr double kPartCostAverageWeight = 1.0 / 32.0;

class PartCosts {
 public:
  void Add(const char* name, double ms) {
    PartCost* part = Find(name);
    if (!part) {
      parts_.push_back(PartCost{});
      part = &parts_.back();
      part->name = name;
      part->average_ms = ms;
    }
    part->last_ms = ms;
    part->average_ms += (ms - part->average_ms) * kPartCostAverageWeight;
    part->worst_ms = std::max(part->worst_ms, ms);
    part->total_ms += ms;
    ++part->runs;
  }

  void Clear() { parts_.clear(); }

  // Costliest first, by the total since the table was emptied.
  std::vector<PartCost> Sorted() const {
    std::vector<PartCost> out = parts_;
    std::stable_sort(out.begin(), out.end(), [](const PartCost& a, const PartCost& b) { return a.total_ms > b.total_ms; });
    return out;
  }

  const PartCost* Of(const char* name) const {
    for (const PartCost& part : parts_) {
      if (std::strcmp(part.name, name) == 0) return &part;
    }
    return nullptr;
  }

 private:
  PartCost* Find(const char* name) {
    for (PartCost& part : parts_) {
      if (part.name == name || std::strcmp(part.name, name) == 0) return &part;
    }
    return nullptr;
  }

  std::vector<PartCost> parts_;
};

}  // namespace gta6d
