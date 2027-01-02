#pragma once

// A weapon, or something that is thrown or shot, made as a thing by itself (plugin/spawn.cpp AskWeaponThing). Made as a plain
// object of the same model it has the right shape and is black: its colours are not in its model, the game's code for weapons
// puts them on, and what is told here goes through that.
//
// An order the game does not take ends in nothing at all: its task is at work until the game is left. So what it would not
// take is looked for before it is asked. (Read in the program of Xbox Series 1.0.2.1; not tried in the running game yet.)

#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>

namespace gta6d {

// The cells of the call: 0x90 bytes of the order itself, a cancel token and the token of the task's type.
inline constexpr int kWeaponThingCells = 20;

// By the hash of a weapon, or by that of ammunition: one of them, the other is 0. By ammunition only the look is made, with
// no weapon in it: nothing takes a place in the game's list of what flies, and nothing can go off. `place` is the game's.
// `parts`: where a list of a weapon's parts is, which may be empty but has to be there (EmptyParts).
inline void WeaponThingOrder(uint32_t weapon, uint32_t ammo, const float place[3], uint64_t parts, uint64_t (&cells)[kWeaponThingCells],
                             uint32_t setup = 0) {
  std::memset(cells, 0, sizeof cells);
  cells[2] = static_cast<uint64_t>(ammo) | (weapon ? (static_cast<uint64_t>(setup) << 32) : 0ull);   // +0x10 ammo, +0x14 weapon setup
  cells[3] = weapon;                      // +0x18
  cells[4] = weapon ? parts : 0;          // +0x20
  std::memcpy(&cells[8], place, 12);      // +0x40; its turn at +0x50 stays 0
  cells[12] = 2ull | (1ull << 48);        // +0x60: the order of the turn; +0x66: 1, as the game's own have it
  // +0x78 stays 0: with 1 it would be there to be picked up. +0x80: 0, no count of rounds is told.
}

// An empty or populated ScriptArray<uint32_t> of weapon component hashes: count at +0x08, capacity at +0x0C,
// stride (4) at +0x10, elements starting at +0x28 (matching core/script_array.h kScriptArrayHead).
inline constexpr size_t kMaxWeaponParts = 40;
inline constexpr size_t kPartsBytes = 0x28 + kMaxWeaponParts * sizeof(uint32_t);
inline void EmptyParts(uint8_t (&parts)[kPartsBytes]) {
  const uint32_t cap = static_cast<uint32_t>(kMaxWeaponParts);
  const uint32_t each = 4;
  std::memset(parts, 0, sizeof parts);
  std::memcpy(parts + 0x0C, &cap, sizeof cap);
  std::memcpy(parts + 0x10, &each, sizeof each);
}
inline void FillParts(uint8_t (&parts)[kPartsBytes], const std::vector<uint32_t>& list) {
  EmptyParts(parts);
  uint32_t count = 0;
  for (const uint32_t hash : list) {
    if (hash == 0 || count >= kMaxWeaponParts) continue;
    std::memcpy(parts + 0x28 + static_cast<size_t>(count) * sizeof(uint32_t), &hash, sizeof hash);
    ++count;
  }
  std::memcpy(parts + 0x08, &count, sizeof count);
}

// Reads the game's memory, false for what is not there.
using ReadGame = std::function<bool(uint64_t at, void* out, size_t size)>;

// Whether the game would make something by this ammunition: it is in the game's table, loaded, and has a look of its own. The
// table: +0x14 how many, +0x18 where each is, 4 bytes counted from `base`. Each: +0x19 that it is loaded, +0x20 its hash,
// +0x2C how many parts its look has, +0x30 a list of them, 8 bytes each. It is gone over as the game does it itself.
inline bool AmmoToBeMade(uint64_t table, uint64_t base, uint32_t ammo, const ReadGame& read) {
  constexpr uint32_t kMost = 4096, kMostLooks = 64;
  uint32_t count = 0;
  uint64_t list = 0;
  if (ammo == 0 || base == 0 || table == 0 || !read(table + 0x14, &count, 4) || !read(table + 0x18, &list, 8)) return false;
  if (count == 0 || count > kMost || list == 0) return false;
  std::vector<uint32_t> places(count);
  if (!read(list, places.data(), count * sizeof(uint32_t))) return false;
  for (const uint32_t place : places) {
    uint8_t one[0x38];
    if (place == 0 || !read(base + place, one, sizeof one)) continue;
    uint32_t hash = 0, parts = 0;
    uint64_t first = 0;
    std::memcpy(&hash, one + 0x20, 4);
    if (hash != ammo) continue;
    std::memcpy(&parts, one + 0x2C, 4);
    std::memcpy(&first, one + 0x30, 8);
    if (one[0x19] != 1 || parts == 0 || parts > kMostLooks || first == 0) return false;
    std::vector<uint64_t> looks(parts);
    if (!read(first, looks.data(), parts * sizeof(uint64_t))) return false;
    for (const uint64_t look : looks) {
      if (look == 0) return false;
    }
    return true;
  }
  return false;
}

// The asks for one thing the film wants there: one the game does not make, or that goes again, is asked for twice more, and then left.
class AsksForOne {
 public:
  static constexpr int kMost = 3;
  bool May() const { return !under_way_ && !there_ && asks_ < kMost; }
  bool GivenUp() const { return !under_way_ && !there_ && asks_ >= kMost; }
  int asks() const { return asks_; }
  void Asked() {
    ++asks_;
    under_way_ = true;
  }
  void Came() {
    under_way_ = false;
    there_ = true;
  }
  void DidNotCome() { under_way_ = there_ = false; }   // or is gone

 private:
  int asks_ = 0;
  bool under_way_ = false, there_ = false;
};

// How many places of one of the game's stores are taken: +0x0C how many it has, +0x28 a state each, 4 bytes, and +0x30 the
// bits that are all set in the state of a taken one. -1 where it cannot be read.
inline int PlacesTaken(uint64_t store, const ReadGame& read) {
  constexpr uint32_t kMost = 65536;
  uint32_t room = 0, mask = 0;
  uint64_t list = 0;
  if (store == 0 || !read(store + 0x0C, &room, 4) || !read(store + 0x28, &list, 8) || !read(store + 0x30, &mask, 4)) return -1;
  if (room == 0 || room > kMost || mask == 0) return -1;
  std::vector<uint32_t> states(room);
  if (!read(list, states.data(), room * sizeof(uint32_t))) return -1;
  int taken = 0;
  for (const uint32_t state : states) taken += (state & mask) == mask ? 1 : 0;
  return taken;
}

// What came is what was wanted: by the hash of ammunition it may be a box of it. `wanted` 0: whatever it is; `is` 0: the game
// did not say.
inline bool RightThing(uint64_t is, uint64_t wanted) { return is != 0 && (wanted == 0 || is == wanted); }

}  // namespace gta6d
