#pragma once

// The names the game knows its things by.
//
// GTA VI keys a model (a ped, a vehicle, a prop) by 64 bits: the low half of MurmurHash3's
// x64 128-bit hash (seed 0) of the model's name in lower case. Kerosene found and checked it
// (github.com/ACDevkit/Kerosene, src/util.cpp: all 327 keys of the game's vehicle table and the
// player's own, "player_story000_00" = 0x6B13B6B43F959856). Names of other things (a camera's
// kind) are still the older 32-bit hash, "joaat".

#include <cstdint>
#include <string>
#include <string_view>

namespace gta6d {

// The 64-bit key of a model's name. Upper and lower case give the same key. A name that is "0x" and
// sixteen hexadecimal digits is the key itself: a model known by its key alone, such as one of the
// street's people whose name is in none of the director's lists (core/recorded_scene.h).
uint64_t ModelKey(std::string_view name);
// The name ModelKey reads as `key` itself: "0x" and sixteen digits.
std::string KeyName(uint64_t key);

// Jenkins's one-at-a-time hash of `name` in lower case.
uint32_t Joaat(std::string_view name);

}  // namespace gta6d
