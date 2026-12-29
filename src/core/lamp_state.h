#pragma once

// How many of the game's lamps are switched off, for the log: a mission or a robbery switches them, and the same room lies dark in one
// session and lit in the next. Only counted and said. Nothing here touches the game (plugin/place_state.h does).
//
// The game's tables, of Xbox Series 1.0.2.1. A place with lamps, 0x30 bytes: +0x1C how many it has, +0x20 where their numbers are,
// +0x28 its name's hash, +0x2C 1 while it is switched on and 0 while it is off. A lamp, 0x18 bytes: +0x08 the number of its place,
// all bits set for none, +0x14 bit 0 that it is on, bit 1 that it is held at one of its looks, whatever the hour; its number is its
// place in the table, and that of none 0.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gta6d {

inline constexpr size_t kLampPlaceBytes = 0x30, kLampBytes = 0x18;
inline constexpr float kLampsWithin = 60.0f;   // metres from the camera

struct LampsSeen {
  static constexpr size_t kMostNames = 8;
  size_t places = 0, places_off = 0;
  std::vector<uint32_t> names_off;   // the names' hashes of the first of those that are off
  size_t lamps = 0, off = 0;
  std::optional<std::vector<uint32_t>> around;   // the numbers of the lamps near the camera, in order, each once; none: not looked for
  size_t around_off = 0, around_held = 0;
};
// Whether the game can have so many places and lamps.
bool CanBeLamps(uint32_t places, uint32_t lamps);
// The next places, and after all of them the next lamps, as the game has them: counted in. False for some that cannot be.
bool AddLampPlaces(const uint8_t* bytes, size_t count, LampsSeen* seen);
bool AddLamps(const uint8_t* bytes, size_t count, LampsSeen* seen);

// "lamps: 12 of 117570 are switched off, and 3 of 3597 places with lamps (0x1b9b3cdb ...); within 60 m of the camera 4 of 37;
// timecycle modifier 45; 21:05". `seen` null, `modifier` none and `hour` below 0: not read. `modifier` below 0: none is on.
std::string LampsText(const LampsSeen* seen, std::optional<int> modifier, double hour);

}  // namespace gta6d
