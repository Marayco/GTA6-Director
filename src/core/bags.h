#pragma once

// The bags that a crew carries its loot in. Each has 186 bones, and as those rest it is a full one, 48 by 36 by 27 centimetres. The game
// makes one with another pose on them, in which it lies flat and empty with its strap hidden, until its scene fills it: made anew for a
// film it was flat on every back. A recording says so of one that is flat (core/prop_looks.h keeps what is off its rest); of one that is
// full, and in all recordings of before this was known, it says nothing.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/body_channels.h"
#include "core/body_track.h"

namespace gta6d {

inline constexpr size_t kLootBagBones = 186;
inline constexpr int kLootBagStrap = 3;   // the bone its strap hangs on

inline bool IsALootBag(uint64_t model) {
  // On Lucia, on Jason and in the hands of all five in a recording of 2026-12-30; Karim's; Jason's in another of that day.
  return model == 0x63C15DFB3B6BAB3Full || model == 0x5182A734220D9206ull || model == 0xB0AD09C94AAE77B6ull;
}

// The pose of a full one: every bone as it rests, but the strap, which stays as the game has it: worn or carried that is not there.
// Nothing for one whose bones are others.
inline std::vector<BodyBone> FullLootBag(size_t bones) {
  std::vector<BodyBone> pose;
  if (bones != kLootBagBones) return pose;
  pose.resize(bones);
  for (BodyBone& bone : pose) bone.turn_is = bone.place_is = bone.size_is = BodyIs::Rest;
  pose[kLootBagStrap].size_is = BodyIs::Live;
  return pose;
}

}  // namespace gta6d
