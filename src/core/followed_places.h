#pragma once

// Whose place among those a recording follows (plugin/record.h) goes to one that comes much nearer, once all are taken.
// Nothing here knows the game.

#include <cstddef>
#include <vector>

namespace gta6d {

struct HeldPlace {
  float away = 0;       // metres from the person
  bool stays = false;   // goes with the person, or is taken by one who does
};
// The new one must be at less than this share of the other's distance, and this many metres nearer: or two that pass each
// other would change places again and again.
inline constexpr float kPlaceShare = 0.5f;
inline constexpr float kPlaceMetres = 20.0f;

// The farthest of `held` that does not stay, when one `away` metres off is that much nearer; -1 when none gives its place.
inline int PlaceGiven(const std::vector<HeldPlace>& held, float away) {
  int farthest = -1;
  for (size_t i = 0; i < held.size(); ++i) {
    if (held[i].stays) continue;
    if (farthest < 0 || held[i].away > held[static_cast<size_t>(farthest)].away) farthest = static_cast<int>(i);
  }
  if (farthest < 0) return -1;
  const float had = held[static_cast<size_t>(farthest)].away;
  return away < had * kPlaceShare && away + kPlaceMetres < had ? farthest : -1;
}

}  // namespace gta6d
