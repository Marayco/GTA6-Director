#include "core/flying_things.h"

#include <algorithm>
#include <iterator>

#include "core/object_number.h"

namespace gta6d {
namespace {

constexpr uint64_t kFlying = 0x99AAF70;
constexpr uint32_t kMostRoom = 4096, kLeastSize = 0x30, kMostSize = 0x10000, kKindBits = 0x3E0000;

template <typename T>
bool Get(const ReadGame& read, uint64_t at, T* out) {
  return at != 0 && read(at, out, sizeof *out);
}

struct InTheAir {
  uint32_t weapon;
  uint64_t model;
  bool launched;
};
constexpr InTheAir kInTheAir[] = {
    {0x9C7767FE, 0xc258a2c81732452b, true},    // Arras Bullhead
    {0x7115D13A, 0x67ee03729e1c8801, true},    // Deever Tech GLR40
    {0x1FEF3CBD, 0xca3aaf4f1951a334, true},    // Hauners H-AT
    {0x9A605B86, 0x67ee03729e1c8801, true},    // Hillinger Boomer
    {0x82ACE2D4, 0xfe740115588deb06, false},   // Flash Grenade
    {0x517AB3F0, 0x6cf00997711a6e1d, false},   // Molotov
    {0x25EAE03C, 0xea459c59d4c46f6c, false},   // Sticky Bomb
};
const InTheAir* Known(uint32_t weapon) {
  const auto one = std::find_if(std::begin(kInTheAir), std::end(kInTheAir), [&](const InTheAir& is) { return is.weapon == weapon; });
  return one == std::end(kInTheAir) ? nullptr : one;
}

}  // namespace

bool ThingsLetGo(uint64_t base, const ReadGame& read, std::vector<FlyingThing>* out) {
  out->clear();
  uint64_t store = 0, first = 0, list = 0;
  uint32_t size = 0, room = 0, mask = 0;
  if (base == 0 || !Get(read, base + kFlying, &store) || !Get(read, store, &first) || !Get(read, store + 0x08, &size) || !Get(read, store + 0x0C, &room) ||
      !Get(read, store + 0x28, &list) || !Get(read, store + 0x30, &mask)) {
    return false;
  }
  if (first == 0 || list == 0 || mask == 0 || room == 0 || room > kMostRoom || size < kLeastSize || size > kMostSize) return false;
  std::vector<uint32_t> states(room);
  if (!read(list, states.data(), room * sizeof(uint32_t))) return false;
  for (uint32_t i = 0; i < room; ++i) {
    if ((states[i] & mask) != mask) continue;
    const uint64_t record = first + static_cast<uint64_t>(i) * size;
    uint32_t flags = 0;
    uint64_t object = 0, kind = 0;
    FlyingThing one;
    if (!Get(read, record + 0x20, &flags) || (flags & 1u) == 0 || !Get(read, record + 0x08, &object)) continue;
    object &= ~uint64_t{0xF};
    if (!Get(read, object + 0x9C, &one.number) || (one.number & kKindBits) != kObjectKind << 17) continue;
    if (!Get(read, record + 0x18, &kind) || !Get(read, kind + 0x20, &one.ammo)) one.ammo = 0;
    out->push_back(one);
  }
  return true;
}

bool IsLauncher(uint32_t weapon) {
  const InTheAir* const one = Known(weapon);
  return one && one->launched;
}

uint64_t ModelInTheAir(uint32_t weapon) {
  const InTheAir* const one = Known(weapon);
  return one ? one->model : 0;
}

}  // namespace gta6d
