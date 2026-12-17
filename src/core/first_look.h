#pragma once

// The look an actor keeps (GTA VI). A film's actor whose outfit is "the game's own" (0) got another random look each
// time its ped was made: after every plugin swap and crash, and on each undo back to it. The game does not say which
// look a ped wears; what it says is which of the
// model's looks have their files in memory, and right after it made the ped the look it chose is among them. So the
// first ped's look is taken from those and kept in the film as the actor's outfit, and every ped after it wears it.

#include <cstdint>
#include <vector>

namespace gta6d {

// The look (from 0) to keep for a model with `count` looks, of which `resident` (indices from 0) have their files in
// memory, `seed` picking among several: the one resident look; one of the resident ones; with none, one of all.
// -1 for a model without looks.
inline int FirstLook(int count, const std::vector<int>& resident, uint32_t seed) {
  if (count <= 0) return -1;
  std::vector<int> in;
  for (const int look : resident) {
    if (look >= 0 && look < count) in.push_back(look);
  }
  // A small mix of the seed: neighbouring items do not pick neighbouring looks.
  seed ^= seed >> 16;
  seed *= 0x7FEB352Du;
  seed ^= seed >> 15;
  if (!in.empty()) return in[seed % in.size()];
  return static_cast<int>(seed % static_cast<uint32_t>(count));
}

// How long after its ped was made a look is read: its files are in by then.
inline constexpr unsigned kLookSettlesMs = 1000;

}  // namespace gta6d
