#include "plugin/pools.h"

#include <cmath>
#include <cstring>
#include <utility>

#include <kinhook/core/memory.hpp>

#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/game_lock.h"
#include "plugin/log.h"

namespace gta6d::pools {
namespace {

constexpr uint32_t kStores = 0xABBE7C0;
constexpr uint32_t kReferenceOf = 0x1FBBAC0;
constexpr uint8_t kReferenceStarts[12] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0xC5, 0xF8, 0x57, 0xC0, 0x44};
// GET_PED_NEARBY_PEDS takes the stores' address here: lea rbp, [kStores].
constexpr uint32_t kTakesTheStores = 0x4BEAE36;
constexpr uint8_t kTakesThem[7] = {0x48, 0x8D, 0x2D, 0x83, 0x39, 0xFD, 0x05};

// A store that is not within these is not one.
constexpr uint32_t kLeastSize = 0xF0, kMostSize = 0x10000, kMostRoom = 0x4000;

// An entry's number: its place in the store, and its kind above that.
constexpr uint32_t kKindFrom = 17, kNumberBits = (1u << 22) - 1;
static_assert(kMostRoom <= 1u << kKindFrom);

struct Found {
  uintptr_t object = 0;
  float away = 0;
  uint64_t entity[2] = {};
  uint32_t flags = 0, population = 0;
};
struct Walk {
  uintptr_t base = 0;
  uint32_t kind = 0;
  float at[3] = {};   // the game's axes
  float within = 0;
  bool fits = false;
  uint32_t all = 0;
  size_t most = 0, count = 0;
  Found* found = nullptr;   // room for `most`, the nearest first
};

// The kind of population kept with a ped or a vehicle, as GET_ENTITY_POPULATION_TYPE gives it: 1 stays, 2 to 8 are one
// more, everything else is 0 (its table: game+0x6536C64).
constexpr uint32_t PopulationFrom(uint32_t kept) { return kept == 1 ? 1 : kept >= 2 && kept <= 8 ? kept + 1 : 0; }

template <typename T>
T At(uintptr_t address) {
  return *reinterpret_cast<const volatile T*>(address);
}

// With the natives' lock held; a fault in it ends it (game_lock::Under).
void Go(void* with) {
  Walk& walk = *static_cast<Walk*>(with);
  const uintptr_t store = At<uintptr_t>(walk.base + kStores + walk.kind * 8u);
  if (!store) return;
  const uintptr_t first = At<uintptr_t>(store);
  const uint32_t size = At<uint32_t>(store + 0x08), room = At<uint32_t>(store + 0x0C), used = At<uint32_t>(store + 0x10);
  const uintptr_t states = At<uintptr_t>(store + 0x28);
  const uint32_t mask = At<uint32_t>(store + 0x30);
  if (!first || !states || size < kLeastSize || size > kMostSize || size % 16 != 0 || room == 0 || room > kMostRoom || used > room || mask == 0) return;
  walk.fits = true;
  walk.all = used;
  for (uint32_t i = 0; i < room; ++i) {
    if ((At<uint32_t>(states + i * 4ull) & mask) != mask) continue;
    const uintptr_t object = first + static_cast<uintptr_t>(i) * size;
    if (At<uint8_t>(object + 0x30) != walk.kind) continue;
    // The natives come by a number they were given; here the entry has to have the number of its place itself.
    if ((At<uint32_t>(object + 0x9C) & kNumberBits) != (walk.kind << kKindFrom | i)) continue;
    float square = 0;
    for (uint32_t k = 0; k < 3; ++k) {
      const float by = At<float>(object + 0x70 + k * 4) - walk.at[k];
      square += by * by;
    }
    if (!(square <= walk.within * walk.within)) continue;   // nor one that is nowhere
    const float away = std::sqrt(square);
    size_t to = walk.count < walk.most ? walk.count++ : walk.most;
    while (to > 0 && walk.found[to - 1].away > away) {
      if (to < walk.most) walk.found[to] = walk.found[to - 1];
      --to;
    }
    if (to < walk.most) walk.found[to] = Found{object, away, {}, 0, 0};
  }
  for (size_t i = 0; i < walk.count; ++i) {
    Found& one = walk.found[i];
    reinterpret_cast<void (*)(uintptr_t, uint64_t*, uint32_t)>(walk.base + kReferenceOf)(one.object, one.entity, 2);
    one.flags = At<uint32_t>(one.object + 0x34);
    one.population = PopulationFrom((At<uint32_t>(one.object + 0xE8) >> 18) & 0xF);
  }
}

// Whether the game's code is what this was read from; the script thread's own, looked at once.
bool CodeFits() {
  static const bool fits = [] {
    const uintptr_t base = game_image::Get().base;
    uint8_t reference[sizeof kReferenceStarts] = {}, takes[sizeof kTakesThem] = {};
    return game_lock::Known() && kinhook::memory::ReadSafe(base + kReferenceOf, reference, sizeof reference) &&
           std::memcmp(reference, kReferenceStarts, sizeof reference) == 0 && kinhook::memory::ReadSafe(base + kTakesTheStores, takes, sizeof takes) &&
           std::memcmp(takes, kTakesThem, sizeof takes) == 0;
  }();
  return fits;
}

bool g_known = false;     // the person's character was found where it is
bool g_faulted = false;   // never again
bool g_said = false;

}  // namespace

bool Around(Kind kind, const float place[3], float within, std::vector<Near>* out, size_t* all, size_t most) {
  out->clear();
  if (all) *all = 0;
  if (g_faulted || !CodeFits()) return false;
  // Gone with this call: where the game had somebody holds only while the lock is held. Too many for the thread's stack.
  std::vector<Found> found(most < kMostAtAll ? most : kMostAtAll);
  Walk walk;
  walk.most = found.size();
  walk.found = found.data();
  walk.base = game_image::Get().base;
  walk.kind = static_cast<uint32_t>(kind);
  const natives::Vec3 at = game::ToGame(place);
  walk.at[0] = at.x;
  walk.at[1] = at.y;
  walk.at[2] = at.z;
  walk.within = within;
  if (!game_lock::Under(&Go, &walk)) {
    g_faulted = true;
    log::Line("pools: the game's store of kind %u faulted and is not read again", walk.kind);
    return false;
  }
  if (!walk.fits) return false;
  if (all) *all = walk.all;
  for (size_t i = 0; i < walk.count; ++i) {
    const Found& one = walk.found[i];
    const natives::Entity entity{one.entity[0], one.entity[1]};
    if (entity.valid()) out->push_back({entity, one.away, (one.flags & 1u) != 0, one.population});
  }
  return true;
}

bool Known(const natives::Entity& player) {
  if (g_known || g_faulted) return g_known && !g_faulted;
  float at[3] = {};
  if (!game::Where(player, at, nullptr)) return false;
  std::vector<Near> near_it;
  size_t all = 0;
  const bool read = Around(Kind::People, at, 2.0f, &near_it, &all);
  for (const Near& one : near_it) g_known = g_known || one.entity == player;
  if (g_known) {
    log::Line("pools: the game has %zu peds, the person's character among them", all);
  } else if (!std::exchange(g_said, true)) {
    log::Line("pools: the person's character is not in the game's store of peds (%s, %zu in it): it is not used", read ? "it was read" : "it could not be read", all);
  }
  return g_known;
}

}  // namespace gta6d::pools
