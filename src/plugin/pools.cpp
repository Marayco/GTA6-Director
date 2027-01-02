#include "plugin/pools.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <utility>

#include <kinhook/core/memory.hpp>

#include "core/reference_room.h"
#include "core/store_entry.h"
#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/game_lock.h"
#include "plugin/log.h"

namespace gta6d::pools {
namespace {

constexpr uint32_t kStores = 0xABBE7C0;
constexpr uint32_t kReferenceOf = 0x1FBBAC0;
constexpr uint8_t kReferenceStarts[12] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0xC5, 0xF8, 0x57, 0xC0, 0x44};
constexpr uint32_t kFasteningOf = 0x4DE6250;
constexpr uint8_t kFasteningStarts[] = {0xB8, 0x11, 0x05, 0x00, 0x00, 0x48, 0x8D, 0x15, 0x54, 0x91, 0xDD, 0x05, 0xC4, 0xE2, 0x78, 0xF7, 0xC1, 0x4C,
                                          0x69, 0xC0, 0x38, 0x02, 0x00, 0x00, 0x41, 0x8B, 0x44, 0x10, 0x14, 0x85, 0xC0, 0x74, 0x44};
constexpr uint32_t kWeaponOf = 0x4EAA5A0;
constexpr uint8_t kWeaponStarts[] = {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x17, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x09, 0x48, 0x8B, 0x80, 0x08,
                                     0x1F, 0x00, 0x00};
// ... and what that calls for what it keeps of the object.
constexpr uint32_t kWeaponPartOf = 0x4EAA5C0;
constexpr uint8_t kWeaponPartStarts[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x08, 0x00, 0x75, 0x23, 0x81, 0xE1, 0xFF, 0xFF, 0x01, 0x00,
                                         0x0F, 0xAF, 0x0D, 0x49, 0x3A, 0xD1, 0x05};
// Where the game writes a weapon slot's item pointer (+0x20) and canonical base weapon hash (*(item + 0x20) -> slot + 0x28).
constexpr uint32_t kSetsTheWeaponHash = 0x1345970;
constexpr uint8_t kSetsTheWeaponHashSo[] = {0x48, 0x89, 0x51, 0x20, 0x48, 0x85, 0xD2, 0x74, 0x07, 0x8B, 0x42, 0x20, 0x89, 0x41, 0x28, 0xC3};
// Legacy fallback signature: call kWeaponOf, then +0x28, +0x28 and the inner archetype hash at +0x20.
constexpr uint32_t kTakesTheWeapon = 0x3AF0B75;
constexpr uint8_t kTakesTheWeaponSo[] = {0xE8, 0x26, 0x9A, 0x3B, 0x01, 0x48, 0x85, 0xC0, 0x74, 0x1C, 0x48, 0x8B, 0x40, 0x28, 0x48, 0x85, 0xC0, 0x74,
                                         0x13, 0x48, 0x8B, 0x40, 0x28, 0x4C, 0x8B, 0x6C, 0x24, 0x68, 0x48, 0x85, 0xC0, 0x74, 0x0A, 0x8B, 0x40, 0x20};
// Persistent 16-byte map GUID getter (entity, out_guid16) and 64-bit folder (out_id, aligned_guid16).
constexpr uint32_t kGetMapGuid = 0x52CAC70;
constexpr uint8_t kGetMapGuidStarts[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0xC5, 0xF8, 0x57, 0xC0, 0xC5, 0xF8, 0x11, 0x02, 0x8B, 0x81};
constexpr uint32_t kFoldMapGuid = 0x5258970;
constexpr uint8_t kFoldMapGuidStarts[] = {0x56, 0xC5, 0xF9, 0x6F, 0x02, 0xC4, 0xE2, 0x79, 0x17, 0xC0, 0x0F, 0x84, 0x64, 0x01, 0x00, 0x00};
constexpr uint32_t kModelOf = 0x4E929D0;
constexpr uint8_t kModelStarts[] = {0x81, 0xE1, 0xFF, 0xFF, 0x3F, 0x00, 0x81, 0xF9, 0xFF, 0xFF, 0x3F, 0x00, 0x74, 0x3B, 0x48, 0x8B, 0x05, 0xDB, 0x32, 0x84, 0x02};
constexpr uint32_t kMoreOf = 0x4DD11E0;
constexpr uint8_t kMoreStarts[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x08, 0x00, 0x75, 0x3A, 0x81, 0xE1, 0xFF, 0xFF, 0x01, 0x00,
                                   0x0F, 0xAF, 0x0D, 0x29, 0xCE, 0xDE, 0x05};
// GET_PED_NEARBY_PEDS takes the stores' address here: lea rbp, [kStores].
constexpr uint32_t kTakesTheStores = 0x4BEAE36;
constexpr uint8_t kTakesThem[7] = {0x48, 0x8D, 0x2D, 0x83, 0x39, 0xFD, 0x05};

// A store that is not within these is not one.
constexpr uint32_t kLeastSize = 0xF0, kMostSize = 0x10000, kMostRoom = 0x8000;

constexpr float kCell = 32.0f;   // metres

// Of the references: none are made here when no more than these are left.
constexpr uint32_t kLeftForTheGame = kLeftAt[static_cast<size_t>(RoomStep::Many)];
constexpr uint32_t kNoObject = 0x1FFFF;     // the place in its store of one that is none

// An entry's number: its place in the store, and its kind above that.
constexpr uint32_t kKindFrom = 17, kNumberBits = (1u << 22) - 1;
static_assert(kMostRoom <= 1u << kKindFrom);

struct Found {
  uintptr_t object = 0;
  float away = 0;
  uint64_t entity[2] = {};
  uint32_t number = 0, flags = 0, population = 0;
  uint64_t model = 0;
  bool fastened = false;
  uint64_t on[2] = {};
  uint32_t on_number = 0;
  uint64_t on_model = 0;
  int bone = -1;
  float offset[3] = {}, turn[4] = {};
  bool is_weapon = false;
  uint32_t weapon = 0;
};
struct NearPick {
  uintptr_t object = 0;
  float dist_sq = 0;
};
struct Walk {
  uintptr_t base = 0;
  uint32_t kind = 0;
  float at[3] = {};   // the game's axes
  float within = 0;
  bool fastenings = false;   // how each is fastened is wanted too
  bool weapons = false;      // ... and of what is fastened, which is a weapon
  bool makes = false;        // references where there are none
  uint32_t spare = 0;        // ... and how many of them, `short_of` those that got none
  uint32_t short_of = 0;
  bool fits = false;
  uint32_t all = 0;
  size_t most = 0, count = 0;
  NearPick* picks = nullptr;   // scratch room for `most` lightweight {object, dist_sq} picks
  Found* found = nullptr;      // room for `most`, the nearest first
};

// The kind of population kept with a ped or a vehicle, as GET_ENTITY_POPULATION_TYPE gives it: 1 stays, 2 to 8 are one
// more, everything else is 0 (its table: game+0x6536C64).
constexpr uint32_t PopulationFrom(uint32_t kept) { return kept == 1 ? 1 : kept >= 2 && kept <= 8 ? kept + 1 : 0; }

template <typename T>
T At(uintptr_t address) {
  return *reinterpret_cast<const volatile T*>(address);
}

// A store as it is now, and its entries by their place. With the natives' lock held.
struct Store {
  uint32_t kind = 0;
  uintptr_t first = 0, states = 0;
  uint32_t size = 0, room = 0, used = 0, mask = 0;

  bool Open(uintptr_t base, uint32_t of) {
    kind = of;
    const uintptr_t store = At<uintptr_t>(base + kStores + kind * 8u);
    if (!store) return false;
    first = At<uintptr_t>(store);
    size = At<uint32_t>(store + 0x08);
    room = At<uint32_t>(store + 0x0C);
    used = At<uint32_t>(store + 0x10);
    states = At<uintptr_t>(store + 0x28);
    mask = At<uint32_t>(store + 0x30);
    return first && states && size >= kLeastSize && size <= kMostSize && size % 16 == 0 && room != 0 && room <= kMostRoom && used <= room && mask != 0;
  }
  // The one at a place, 0 when nothing is there.
  uintptr_t Object(uint32_t i) const {
    if (i >= room || (At<uint32_t>(states + i * 4ull) & mask) != mask) return 0;
    const uintptr_t object = first + static_cast<uintptr_t>(i) * size;
    if (At<uint8_t>(object + 0x30) != kind) return 0;
    // The natives come by a number they were given; here the entry has to have the number of its place itself.
    return (At<uint32_t>(object + 0x9C) & kNumberBits) == (kind << kKindFrom | i) ? object : 0;
  }
};
// Where one is, by the game's axes.
float PlaceOf(uintptr_t object, uint32_t k) {
  return (k < 2 ? kCell * static_cast<float>(At<int16_t>(object + 0x7C + k * 2)) : 0.0f) + At<float>(object + 0x70 + k * 4);
}
uint64_t ModelKey(uintptr_t base, uintptr_t object) {
  const uintptr_t described = At<uintptr_t>(object + 0x20);
  if (!described) return 0;
  const uintptr_t model = reinterpret_cast<uintptr_t (*)(uint32_t)>(base + kModelOf)(At<uint32_t>(described + 0x5C));
  return model ? At<uint64_t>(model + 0x60) : 0;
}
template <size_t kCount>
bool Reads(uint32_t rva, const uint8_t (&wanted)[kCount]) {
  uint8_t is[kCount] = {};
  return kinhook::memory::ReadSafe(game_image::Get().base + rva, is, kCount) && std::memcmp(is, wanted, kCount) == 0;
}

bool BaseWeaponHashFits() {
  static const bool fits = Reads(kSetsTheWeaponHash, kSetsTheWeaponHashSo);
  return fits;
}

std::atomic<bool> g_map_id_faulted{false};

// Which weapon one of the game's is, 0 where that cannot be read. By guarded reads: were a place wrong here, nothing else would
// stop being read for it. Single +0x28 -> +0x20 gives the canonical base weapon hash (verified by kSetsTheWeaponHash); falls back
// to the legacy double +0x28 -> +0x28 -> +0x20 chain only when kSetsTheWeaponHash does not match.
uint32_t HashOf(uintptr_t weapon) {
  uintptr_t item = 0;
  uint32_t hash = 0;
  if (!kinhook::memory::ReadSafe(weapon + 0x28, &item, sizeof item) || !item) return 0;
  if (BaseWeaponHashFits()) {
    return kinhook::memory::ReadSafe(item + 0x20, &hash, sizeof hash) ? hash : 0;
  }
  uintptr_t said = 0;
  if (!kinhook::memory::ReadSafe(item + 0x28, &said, sizeof said) || !said) return 0;
  return kinhook::memory::ReadSafe(said + 0x20, &hash, sizeof hash) ? hash : 0;
}

// Persistent 64-bit map id for an object, called under game_lock::Under only when MapIdFits() is true.
uint64_t MapIdOf(uintptr_t base, uintptr_t object) {
  if (!base || !object || g_map_id_faulted.load(std::memory_order_relaxed)) return 0;
  alignas(16) uint32_t buf[4] = {};
  uint64_t id = 0;
  __try {
    using GetMapGuidFn = void* (*)(uintptr_t, void*);
    using FoldMapGuidFn = uint64_t (*)(uint64_t*, const void*);
    reinterpret_cast<GetMapGuidFn>(base + kGetMapGuid)(object, buf);
    if ((buf[0] | buf[1] | buf[2] | buf[3]) == 0) return 0;
    return reinterpret_cast<FoldMapGuidFn>(base + kFoldMapGuid)(&id, buf);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_map_id_faulted.store(true, std::memory_order_release);
    return 0;
  }
}

// The stores for what things hang on: that is followed only where one of them has it (core/store_entry.h). Opened as they are wanted.
struct Stores {
  uintptr_t base = 0;
  Store of[8];
  bool opened[8] = {};

  // Its number, 0 when no store has it.
  uint32_t NumberOf(uintptr_t on) {
    const uint32_t kind = StoreThatHas(on, [this](uint32_t wanted) -> const Store& {
      if (!opened[wanted] && !of[wanted].Open(base, wanted)) of[wanted] = Store{};
      opened[wanted] = true;
      return of[wanted];
    });
    return kind != 0 ? At<uint32_t>(on + 0x9C) : 0;
  }
};
using ReferenceOf = void (*)(uintptr_t, uint64_t*, uint32_t);
enum : uint32_t { kOnlyKnown = 0, kMakeOne = 2 };

// Max-heap sift-down on a lightweight NearPick array (POD only; safe inside game_lock::Under).
void SiftDownPick(NearPick* picks, size_t count, size_t root) {
  const NearPick value = picks[root];
  for (;;) {
    size_t child = root * 2 + 1;
    if (child >= count) break;
    if (child + 1 < count && picks[child + 1].dist_sq > picks[child].dist_sq) ++child;
    if (!(picks[child].dist_sq > value.dist_sq)) break;
    picks[root] = picks[child];
    root = child;
  }
  picks[root] = value;
}

// With the natives' lock held; a fault in it ends it (game_lock::Under).
void Go(void* with) {
  Walk& walk = *static_cast<Walk*>(with);
  Store store;
  if (!store.Open(walk.base, walk.kind)) return;
  walk.fits = true;
  walk.all = store.used;
  const float limit_sq = walk.within * walk.within;
  NearPick* const picks = walk.picks;
  bool heap_built = false;
  for (uint32_t i = 0; i < store.room; ++i) {
    const uintptr_t object = store.Object(i);
    if (!object) continue;
    float square = 0;
    for (uint32_t k = 0; k < 3; ++k) {
      const float by = PlaceOf(object, k) - walk.at[k];
      square += by * by;
    }
    if (!(square <= limit_sq)) continue;   // nor one that is nowhere
    if (walk.most == 0) continue;
    if (walk.count < walk.most) {
      picks[walk.count++] = {object, square};
    } else {
      if (!heap_built) {
        for (size_t idx = walk.count / 2; idx > 0; --idx) SiftDownPick(picks, walk.count, idx - 1);
        heap_built = true;
      }
      if (square < picks[0].dist_sq) {
        picks[0] = {object, square};
        SiftDownPick(picks, walk.count, 0);
      }
    }
  }
  std::sort(picks, picks + walk.count, [](const NearPick& a, const NearPick& b) { return a.dist_sq < b.dist_sq; });
  for (size_t i = 0; i < walk.count; ++i) {
    walk.found[i] = Found{};
    walk.found[i].object = picks[i].object;
    walk.found[i].away = std::sqrt(picks[i].dist_sq);
  }
  Stores stores{walk.base};
  for (size_t i = 0; i < walk.count; ++i) {
    Found& one = walk.found[i];
    const auto reference_of = reinterpret_cast<ReferenceOf>(walk.base + kReferenceOf);
    reference_of(one.object, one.entity, kOnlyKnown);
    if (walk.makes && !one.entity[0] && !one.entity[1]) {
      if (walk.spare == 0) {
        ++walk.short_of;
        continue;
      }
      --walk.spare;
      reference_of(one.object, one.entity, kMakeOne);
      natives::CountMade(1);
    }
    one.number = At<uint32_t>(one.object + 0x9C);
    one.model = ModelKey(walk.base, one.object);
    one.flags = At<uint32_t>(one.object + 0x34);
    one.population = PopulationFrom((At<uint32_t>(one.object + 0xE8) >> 18) & 0xF);
    if (!walk.fastenings) continue;
    const uintptr_t how = reinterpret_cast<uintptr_t (*)(uint32_t)>(walk.base + kFasteningOf)(At<uint32_t>(one.object + 0x9C));
    const uintptr_t on = how ? At<uintptr_t>(how + 0x10) : 0;
    if (!on) continue;
    one.fastened = true;
    one.on_number = stores.NumberOf(on);
    if (one.on_number != 0) {
      reference_of(on, one.on, kOnlyKnown);
      const uint32_t kind = At<uint8_t>(on + 0x30);
      if (kind >= static_cast<uint32_t>(Kind::Vehicles) && kind <= static_cast<uint32_t>(Kind::Objects)) one.on_model = ModelKey(walk.base, on);
    }
    one.bone = At<int32_t>(how + 0xC0);
    for (uint32_t k = 0; k < 3; ++k) one.offset[k] = At<float>(how + 0x50 + k * 4);
    for (uint32_t k = 0; k < 4; ++k) one.turn[k] = At<float>(how + 0x60 + k * 4);
    if (!walk.weapons) continue;
    const uintptr_t weapon = reinterpret_cast<uintptr_t (*)(uint32_t)>(walk.base + kWeaponOf)(one.number);
    one.is_weapon = weapon != 0;
    one.weapon = weapon ? HashOf(weapon) : 0;
  }
}

// Whether the game's code is what this was read from; the script thread's own, looked at once.
bool CodeFits() {
  static const bool fits = [] {
    return game_lock::Known() && Reads(kReferenceOf, kReferenceStarts) && Reads(kTakesTheStores, kTakesThem) && Reads(kModelOf, kModelStarts);
  }();
  return fits;
}
bool MoreFits() {
  static const bool fits = CodeFits() && Reads(kMoreOf, kMoreStarts);
  return fits;
}
bool MapIdFits() {
  static const bool fits = [] {
    const bool same = CodeFits() && Reads(kGetMapGuid, kGetMapGuidStarts) && Reads(kFoldMapGuid, kFoldMapGuidStarts);
    if (!same) log::Line("pools: the game's persistent map id routines are not where they are known to be");
    return same;
  }();
  return fits;
}
void NoteMapIdFault() {
  static bool said = false;
  if (g_map_id_faulted.load(std::memory_order_acquire) && !said) {
    said = true;
    log::Line("pools: reading persistent map ids faulted and is disabled for the rest of this session");
  }
}

// How many references may be made now. Where their store is not known nothing is made of many things at once either.
std::atomic<uint32_t> g_most_references{0};
uint32_t Spare() {
  const References now = Count();
  if (now.room == 0) return 0;
  return now.used + kLeftForTheGame < now.room ? now.room - now.used - kLeftForTheGame : 0;
}
void SayShort(uint32_t of) {
  static ULONGLONG next = 0;
  const ULONGLONG now = GetTickCount64();
  if (now < next) return;
  next = now + 10000;
  const References are = Count();
  log::Line("pools: the game has %u of %u references in use: %u things are left alone", are.used, are.room, of);
}

uint32_t g_walks = 0;   // through the store of objects

// Whether who is around is taken from the stores of peds and vehicles too (cutscene/camera-area actors and city sweeps).
bool g_in_use = true;
bool g_known = false;     // the person's character was found where it is
bool g_faulted = false;   // never again
bool g_said = false;

}  // namespace

bool Fastenings() {
  static const bool fits = [] {
    const bool same = CodeFits() && Reads(kFasteningOf, kFasteningStarts);
    if (!same) log::Line("pools: the game does not tell how things are fastened: what somebody holds is not recorded");
    return same;
  }();
  return fits;
}

bool Weapons() {
  static const bool fits = [] {
    const bool same = CodeFits() && Reads(kWeaponOf, kWeaponStarts) && Reads(kWeaponPartOf, kWeaponPartStarts) &&
                      (BaseWeaponHashFits() || Reads(kTakesTheWeapon, kTakesTheWeaponSo));
    if (!same) log::Line("pools: the game does not tell which object is a weapon: what is on somebody beside one is not recorded");
    return same;
  }();
  return fits;
}

bool MapIds() { return MapIdFits() && !g_map_id_faulted.load(std::memory_order_acquire); }

bool Around(Kind kind, const float place[3], float within, std::vector<Near>* out, size_t* all, size_t most) {
  out->clear();
  if (all) *all = 0;
  if (g_faulted || !CodeFits()) return false;
  // Script-thread scratch buffers reused across calls without zero-initializing unused slots.
  const size_t cap = most < kMostAtAll ? most : kMostAtAll;
  static std::vector<Found> found;
  static std::vector<NearPick> picks;
  if (found.size() < cap) found.resize(cap);
  if (picks.size() < cap) picks.resize(cap);
  Walk walk;
  walk.most = cap;
  walk.picks = picks.data();
  walk.found = found.data();
  walk.base = game_image::Get().base;
  walk.kind = static_cast<uint32_t>(kind);
  const natives::Vec3 at = game::ToGame(place);
  walk.at[0] = at.x;
  walk.at[1] = at.y;
  walk.at[2] = at.z;
  walk.within = within;
  walk.fastenings = kind == Kind::Objects && Fastenings();
  walk.weapons = walk.fastenings && Weapons();
  if (kind == Kind::Objects) ++g_walks;
  walk.makes = kind != Kind::Objects;
  walk.spare = walk.makes ? Spare() : 0;
  if (!game_lock::Under(&Go, &walk)) {
    g_faulted = true;
    log::Line("pools: the game's store of kind %u faulted and is not read again", walk.kind);
    return false;
  }
  if (!walk.fits) return false;
  if (all) *all = walk.all;
  if (walk.short_of > 0) SayShort(walk.short_of);
  for (size_t i = 0; i < walk.count; ++i) {
    const Found& one = walk.found[i];
    const natives::Entity entity{one.entity[0], one.entity[1]};
    if (walk.makes && !entity.valid()) continue;
    Near& near_it = out->emplace_back();
    near_it.entity = entity;
    near_it.number = one.number;
    near_it.model = one.model;
    near_it.fastened = one.fastened;
    near_it.away = one.away;
    near_it.shown = (one.flags & 1u) != 0;
    near_it.population = one.population;
    near_it.on = natives::Entity{one.on[0], one.on[1]};
    near_it.on_number = one.on_number;
    near_it.on_model = one.on_model;
    near_it.bone = one.bone;
    std::memcpy(near_it.offset, one.offset, sizeof near_it.offset);
    std::memcpy(near_it.turn, one.turn, sizeof near_it.turn);
    near_it.is_weapon = one.is_weapon;
    near_it.weapon = one.weapon;
  }
  return true;
}

bool Known(const natives::Entity& player) {
  if (!g_in_use) return false;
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

namespace {

struct Whole {
  uintptr_t base = 0;
  Kept* out = nullptr;
  size_t room = 0, count = 0;
  bool fits = false;
};
void ReadAll(void* with) {
  Whole& whole = *static_cast<Whole*>(with);
  Store store;
  if (!store.Open(whole.base, static_cast<uint32_t>(Kind::Objects))) return;
  whole.fits = true;
  for (uint32_t i = 0; i < store.room && whole.count < whole.room; ++i) {
    const uintptr_t object = store.Object(i);
    if (!object) continue;
    Kept& one = whole.out[whole.count++];
    one.number = At<uint32_t>(object + 0x9C);
    one.flags = At<uint32_t>(object + 0x34);
    one.state = At<uint32_t>(object + 0xB0);
    one.body = At<uintptr_t>(object + 0x28) != 0;
    for (uint32_t k = 0; k < 3; ++k) one.at[k] = PlaceOf(object, k);
    for (uint32_t row = 0; row < 3; ++row) {
      for (uint32_t k = 0; k < 3; ++k) one.axes[row * 3 + k] = At<float>(object + 0x40 + row * 0x10 + k * 4);
    }
  }
}

struct Everywhere {
  uintptr_t base = 0;
  uint32_t kind = 0;
  bool models = false;
  Place* out = nullptr;
  size_t room = 0, count = 0;
  bool fits = false;
};
void ReadPlaces(void* with) {
  Everywhere& all = *static_cast<Everywhere*>(with);
  Store store;
  if (!store.Open(all.base, all.kind)) return;
  all.fits = true;
  for (uint32_t i = 0; i < store.room && all.count < all.room; ++i) {
    const uintptr_t object = store.Object(i);
    if (!object) continue;
    Place& one = all.out[all.count++];
    one.number = At<uint32_t>(object + 0x9C);
    for (uint32_t k = 0; k < 3; ++k) one.at[k] = PlaceOf(object, k);
    one.model = all.models ? ModelKey(all.base, object) : 0;
  }
}

struct Single {
  uintptr_t base = 0;
  uint32_t kind = static_cast<uint32_t>(Kind::Objects);
  uint32_t number = 0;
  bool more = false, make = false;
  bool there = false;
  uint64_t entity[2] = {};
  uint64_t model = 0;
  uint32_t part_of = 0;
  bool fastened = false, fastenings = false;
  uint32_t on_number = 0, flags = 0, state = 0;
  float at[3] = {};
  int bone = -1;
};
void ReadOne(void* with) {
  Single& one = *static_cast<Single*>(with);
  Store store;
  if (!store.Open(one.base, one.kind)) return;
  const uintptr_t object = store.Object(one.number & ((1u << kKindFrom) - 1));
  if (!object || At<uint32_t>(object + 0x9C) != one.number) return;
  one.there = true;
  const auto reference_of = reinterpret_cast<ReferenceOf>(one.base + kReferenceOf);
  reference_of(object, one.entity, kOnlyKnown);
  if (one.make && !one.entity[0] && !one.entity[1]) {
    reference_of(object, one.entity, kMakeOne);
    natives::CountMade(1);
  }
  if (!one.more) return;
  one.flags = At<uint32_t>(object + 0x34);
  one.state = At<uint32_t>(object + 0xB0);
  for (uint32_t k = 0; k < 3; ++k) one.at[k] = PlaceOf(object, k);
  one.model = ModelKey(one.base, object);
  if (const uintptr_t kept = reinterpret_cast<uintptr_t (*)(uint32_t)>(one.base + kMoreOf)(one.number)) {
    const uint32_t from = At<uint32_t>(kept + 0x27C);
    if ((from & kNoObject) != kNoObject) one.part_of = from;
  }
  if (one.fastenings) {
    const uintptr_t how = reinterpret_cast<uintptr_t (*)(uint32_t)>(one.base + kFasteningOf)(one.number);
    const uintptr_t on = how ? At<uintptr_t>(how + 0x10) : 0;
    one.fastened = on != 0;
    if (on) one.bone = At<int32_t>(how + 0xC0);
    if (on) one.on_number = Stores{one.base}.NumberOf(on);
  }
}
bool Under(void (*what)(void*), void* with) {
  if (game_lock::Under(what, with)) return true;
  g_faulted = true;
  log::Line("pools: one of the game's stores faulted: none of them is read again");
  return false;
}

// Where the parts of a thing are that hang together by joints.
struct Parts {
  bool body = false;
  uintptr_t first = 0;
  uint32_t count = 0, made = 0;
};
struct JointWalk {
  uintptr_t base = 0;
  const Jointed* things = nullptr;
  Parts* out = nullptr;   // one for each
  size_t count = 0;
  bool fits = false;
};
void FindParts(void* with) {
  JointWalk& walk = *static_cast<JointWalk*>(with);
  Store store;
  if (!store.Open(walk.base, static_cast<uint32_t>(Kind::Objects))) return;
  walk.fits = true;
  for (size_t i = 0; i < walk.count; ++i) {
    const uint32_t number = walk.things[i].number;
    const uintptr_t object = store.Object(number & kPlaceBits);
    const uintptr_t body = object && At<uint32_t>(object + 0x9C) == number ? At<uintptr_t>(object + 0x28) : 0;
    if (body) walk.out[i] = {true, At<uintptr_t>(body + 0x1B0), At<uint32_t>(body + 0x1B8), At<uint32_t>(body + 0x1D0)};
  }
}

void FillVegObject(uintptr_t base, uintptr_t object, bool map_ids, VegObject* out) {
  *out = VegObject{};
  out->number = At<uint32_t>(object + 0x9C);
  if (map_ids) out->id = MapIdOf(base, object);
  out->model = ModelKey(base, object);
  const natives::Vec3 game_at{PlaceOf(object, 0), PlaceOf(object, 1), PlaceOf(object, 2)};
  // Caller converts game_at -> director axes outside game_lock::Under.
  out->at[0] = game_at.x;
  out->at[1] = game_at.y;
  out->at[2] = game_at.z;
  out->state = At<uint32_t>(object + 0xB0);
  out->body = At<uintptr_t>(object + 0x28);
  out->frag = At<uintptr_t>(object + 0x38);
  if (out->body) {
    out->joints_ptr = At<uintptr_t>(out->body + 0x1B0);
    out->joint_count = At<uint32_t>(out->body + 0x1B8);
    out->joints_prev = At<uintptr_t>(out->body + 0x1C0);
    out->joint_made = At<uint32_t>(out->body + 0x1D0);
  }
  const auto reference_of = reinterpret_cast<ReferenceOf>(base + kReferenceOf);
  uint64_t ref[2] = {};
  reference_of(object, ref, kOnlyKnown);
  out->entity = natives::Entity{ref[0], ref[1]};
}

struct VegNearWalk {
  uintptr_t base = 0;
  const float* passers_game_xyz = nullptr;
  size_t passer_count = 0;
  float radius_sq = 0.0f;
  bool map_ids = false;
  bool fastenings = false;
  VegObject* out = nullptr;
  size_t room = 0;
  size_t count = 0;
  bool fits = false;
};

void WalkActiveVegNear(void* with) {
  VegNearWalk& walk = *static_cast<VegNearWalk*>(with);
  Store store;
  if (!store.Open(walk.base, static_cast<uint32_t>(Kind::Objects))) return;
  walk.fits = true;
  for (uint32_t i = 0; i < store.room && walk.count < walk.room; ++i) {
    const uintptr_t object = store.Object(i);
    if (!object) continue;
    // Skip dormant plants immediately in one pointer check.
    const uintptr_t body = At<uintptr_t>(object + 0x28);
    if (!body) continue;
    const uint32_t state = At<uint32_t>(object + 0xB0);
    // Interactive articulated foliage has bit 0x10 set and kRests (0x40) clear.
    if ((state & 0x10u) == 0 || (state & kRests) != 0) continue;
    const uint32_t jcnt = At<uint32_t>(body + 0x1B8);
    const uintptr_t jptr = At<uintptr_t>(body + 0x1B0);
    if (!jptr || jcnt < 2 || jcnt > 64) continue;
    const float gx = PlaceOf(object, 0), gy = PlaceOf(object, 1), gz = PlaceOf(object, 2);
    bool near_any = false;
    for (size_t p = 0; p < walk.passer_count; ++p) {
      const float dx = gx - walk.passers_game_xyz[p * 3 + 0];
      const float dy = gy - walk.passers_game_xyz[p * 3 + 1];
      const float dz = gz - walk.passers_game_xyz[p * 3 + 2];
      if (dx * dx + dy * dy + dz * dz <= walk.radius_sq) {
        near_any = true;
        break;
      }
    }
    if (!near_any) continue;
    if (walk.fastenings) {
      const uint32_t number = At<uint32_t>(object + 0x9C);
      const uintptr_t how = reinterpret_cast<uintptr_t (*)(uint32_t)>(walk.base + kFasteningOf)(number);
      if (how && At<uintptr_t>(how + 0x10) != 0) continue;
    }
    FillVegObject(walk.base, object, walk.map_ids, &walk.out[walk.count++]);
  }
}

struct VegFindWalk {
  uintptr_t base = 0;
  uint64_t map_id = 0;
  uint64_t model = 0;
  float game_at[3] = {};
  float radius_sq = 0.0f;
  bool map_ids = false;
  bool found = false;
  VegObject out{};
  bool fits = false;
};

void WalkFindVeg(void* with) {
  VegFindWalk& walk = *static_cast<VegFindWalk*>(with);
  Store store;
  if (!store.Open(walk.base, static_cast<uint32_t>(Kind::Objects))) return;
  walk.fits = true;
  float best_sq = walk.radius_sq;
  uintptr_t best_obj = 0;
  for (uint32_t i = 0; i < store.room; ++i) {
    const uintptr_t object = store.Object(i);
    if (!object) continue;
    if (walk.map_id != 0 && walk.map_ids) {
      if (MapIdOf(walk.base, object) == walk.map_id) {
        best_obj = object;
        break;
      }
    }
    if (walk.model != 0) {
      const float dx = PlaceOf(object, 0) - walk.game_at[0];
      const float dy = PlaceOf(object, 1) - walk.game_at[1];
      const float dz = PlaceOf(object, 2) - walk.game_at[2];
      const float sq = dx * dx + dy * dy + dz * dz;
      if (sq <= best_sq && ModelKey(walk.base, object) == walk.model) {
        best_sq = sq;
        best_obj = object;
      }
    }
  }
  if (best_obj) {
    FillVegObject(walk.base, best_obj, walk.map_ids, &walk.out);
    walk.found = true;
  }
}

struct VegNumberWalk {
  uintptr_t base = 0;
  uint32_t number = 0;
  bool map_ids = false;
  bool found = false;
  VegObject out{};
  bool fits = false;
};

void WalkVegByNumber(void* with) {
  VegNumberWalk& walk = *static_cast<VegNumberWalk*>(with);
  Store store;
  if (!store.Open(walk.base, static_cast<uint32_t>(Kind::Objects))) return;
  walk.fits = true;
  const uintptr_t object = store.Object(walk.number & kPlaceBits);
  if (object && At<uint32_t>(object + 0x9C) == walk.number) {
    FillVegObject(walk.base, object, walk.map_ids, &walk.out);
    walk.found = true;
  }
}

// Reads one Store 4 object into a ThingSample under game_lock::Under; creates zero script references.
void FillThingSample(uintptr_t base, uintptr_t object, bool map_ids, bool more_fits, bool fastenings, bool weapons, Stores* stores,
                     ThingSample* out) {
  *out = ThingSample{};
  out->number = At<uint32_t>(object + 0x9C);
  if (map_ids) out->id = MapIdOf(base, object);
  out->model = ModelKey(base, object);
  for (uint32_t k = 0; k < 3; ++k) out->at[k] = PlaceOf(object, k);
  for (uint32_t row = 0; row < 3; ++row) {
    for (uint32_t k = 0; k < 3; ++k) out->axes[row * 3 + k] = At<float>(object + 0x40 + row * 0x10 + k * 4);
  }
  const uint32_t state = At<uint32_t>(object + 0xB0);
  const uint32_t flags = At<uint32_t>(object + 0x34);
  const uint32_t pop_word = At<uint32_t>(object + 0xE8);
  out->state = state;
  out->of_the_map = (state & kOfTheMap) != 0;
  out->broken = (state & kBroken) != 0;
  out->body = At<uintptr_t>(object + 0x28) != 0;
  out->shown = (flags & 0x01u) != 0;
  out->fixed = (flags & 0x20000u) != 0;
  out->solid = (At<uint8_t>(object + 0x31) & 0x02u) != 0;
  out->part = (At<uint8_t>(object + 0x100) & 0x20u) != 0;
  out->mission = (pop_word & 0x380000u) == 0x180000u;
  out->population = PopulationFrom((pop_word >> 18) & 0xFu);
  const auto reference_of = reinterpret_cast<ReferenceOf>(base + kReferenceOf);
  uint64_t ref[2] = {};
  reference_of(object, ref, kOnlyKnown);
  out->entity = natives::Entity{ref[0], ref[1]};
  if (more_fits) {
    if (const uintptr_t kept = reinterpret_cast<uintptr_t (*)(uint32_t)>(base + kMoreOf)(out->number)) {
      const uint32_t from = At<uint32_t>(kept + 0x27C);
      if ((from & kNoObject) != kNoObject) {
        out->part_of = from;
        out->part = true;
      }
    }
  }
  if (fastenings) {
    const uintptr_t how = reinterpret_cast<uintptr_t (*)(uint32_t)>(base + kFasteningOf)(out->number);
    const uintptr_t on = how ? At<uintptr_t>(how + 0x10) : 0;
    if (on) {
      out->fastened = true;
      out->on_number = stores->NumberOf(on);
      if (out->on_number != 0) {
        uint64_t on_ref[2] = {};
        reference_of(on, on_ref, kOnlyKnown);
        out->on = natives::Entity{on_ref[0], on_ref[1]};
        const uint32_t kind = At<uint8_t>(on + 0x30);
        if (kind >= static_cast<uint32_t>(Kind::Vehicles) && kind <= static_cast<uint32_t>(Kind::Objects)) {
          out->on_model = ModelKey(base, on);
        }
      }
      out->bone = At<int32_t>(how + 0xC0);
      for (uint32_t k = 0; k < 3; ++k) out->offset[k] = At<float>(how + 0x50 + k * 4);
      for (uint32_t k = 0; k < 4; ++k) out->turn[k] = At<float>(how + 0x60 + k * 4);
    }
  }
  if (weapons) {
    const uintptr_t weapon = reinterpret_cast<uintptr_t (*)(uint32_t)>(base + kWeaponOf)(out->number);
    out->is_weapon = weapon != 0;
    out->weapon = weapon ? HashOf(weapon) : 0;
  }
}

struct ThingsAroundWalk {
  uintptr_t base = 0;
  float at[3] = {};
  float within = 0;
  bool bounded = false;
  bool map_ids = false;
  bool more = false;
  bool fastenings = false;
  bool weapons = false;
  ThingSample* out = nullptr;
  size_t room = 0, count = 0;
  bool fits = false;
};
void ReadObjectsAround(void* with) {
  ThingsAroundWalk& walk = *static_cast<ThingsAroundWalk*>(with);
  Store store;
  if (!store.Open(walk.base, static_cast<uint32_t>(Kind::Objects))) return;
  walk.fits = true;
  Stores stores{walk.base};
  const double limit_sq = static_cast<double>(walk.within) * walk.within;
  for (uint32_t i = 0; i < store.room && walk.count < walk.room; ++i) {
    const uintptr_t object = store.Object(i);
    if (!object) continue;
    if (walk.bounded) {
      double square = 0;
      for (uint32_t k = 0; k < 3; ++k) {
        const double by = static_cast<double>(PlaceOf(object, k)) - walk.at[k];
        square += by * by;
      }
      if (!(square <= limit_sq)) continue;
    }
    FillThingSample(walk.base, object, walk.map_ids, walk.more, walk.fastenings, walk.weapons, &stores, &walk.out[walk.count++]);
  }
}

struct ThingsByNumberWalk {
  uintptr_t base = 0;
  const uint32_t* numbers = nullptr;
  size_t number_count = 0;
  bool map_ids = false;
  bool more = false;
  bool fastenings = false;
  bool weapons = false;
  ThingSample* out = nullptr;
  size_t count = 0;
  bool fits = false;
};
void ReadObjectsByNumber(void* with) {
  ThingsByNumberWalk& walk = *static_cast<ThingsByNumberWalk*>(with);
  Store store;
  if (!store.Open(walk.base, static_cast<uint32_t>(Kind::Objects))) return;
  walk.fits = true;
  Stores stores{walk.base};
  for (size_t i = 0; i < walk.number_count; ++i) {
    const uint32_t number = walk.numbers[i];
    const uintptr_t object = store.Object(number & kPlaceBits);
    if (!object || At<uint32_t>(object + 0x9C) != number) continue;
    FillThingSample(walk.base, object, walk.map_ids, walk.more, walk.fastenings, walk.weapons, &stores, &walk.out[walk.count++]);
  }
}

}  // namespace

bool ObjectsAround(const float at[3], float within, std::vector<ThingSample>* out, bool detail) {
  if (!out) return false;
  out->clear();
  if (g_faulted || !CodeFits()) return false;
  ThingsAroundWalk walk;
  walk.base = game_image::Get().base;
  if (at && within > 0.0f) {
    const natives::Vec3 game_at = game::ToGame(at);
    walk.at[0] = game_at.x;
    walk.at[1] = game_at.y;
    walk.at[2] = game_at.z;
    walk.within = within;
    walk.bounded = true;
  } else if (at && !(within <= 0.0f)) {
    return false;
  }
  walk.map_ids = MapIds();
  walk.more = detail && MoreFits();
  walk.fastenings = detail && Fastenings();
  walk.weapons = detail && Weapons();
  ++g_walks;
  static std::vector<ThingSample> scratch;
  if (scratch.size() < kMostRoom) scratch.resize(kMostRoom);
  walk.out = scratch.data();
  walk.room = scratch.size();
  const bool read = Under(&ReadObjectsAround, &walk) && walk.fits;
  NoteMapIdFault();
  if (read) out->assign(scratch.begin(), scratch.begin() + static_cast<std::ptrdiff_t>(walk.count));
  else out->clear();
  return read;
}

bool ObjectsByNumber(const std::vector<uint32_t>& numbers, std::vector<ThingSample>* out) {
  if (!out) return false;
  out->clear();
  if (g_faulted || !CodeFits()) return false;
  if (numbers.empty()) return true;
  ThingsByNumberWalk walk;
  walk.base = game_image::Get().base;
  walk.numbers = numbers.data();
  walk.number_count = numbers.size();
  walk.map_ids = MapIds();
  walk.more = MoreFits();
  walk.fastenings = Fastenings();
  walk.weapons = Weapons();
  static std::vector<ThingSample> scratch;
  if (scratch.size() < numbers.size()) scratch.resize(numbers.size());
  walk.out = scratch.data();
  const bool read = Under(&ReadObjectsByNumber, &walk) && walk.fits;
  NoteMapIdFault();
  if (read) out->assign(scratch.begin(), scratch.begin() + static_cast<std::ptrdiff_t>(walk.count));
  else out->clear();
  return read;
}

bool ReferenceOfNumber(uint32_t number, bool make, natives::Entity* out) {
  if (out) *out = natives::Entity{};
  if (g_faulted || !CodeFits() || number == 0) return false;
  const uint32_t kind = (number >> kKindFrom) & 0x1Fu;
  if (kind < 1 || kind > 6) return false;
  Single one;
  one.kind = kind;
  one.base = game_image::Get().base;
  one.number = number;
  one.make = make && Spare() > 0;
  if (!Under(&ReadOne, &one) || !one.there) return false;
  const natives::Entity entity{one.entity[0], one.entity[1]};
  if (make && !entity.valid() && !one.make) SayShort(1);
  if (!entity.valid()) return false;
  if (out) *out = entity;
  return true;
}

bool Joints(const std::vector<Jointed>& things, std::vector<SceneryJoints>* out) {
  static bool faulted = false;
  out->assign(things.size(), SceneryJoints{});
  if (faulted || g_faulted || !CodeFits()) return false;
  static std::vector<Parts> found;
  found.assign(things.size(), Parts{});
  JointWalk walk;
  walk.base = game_image::Get().base;
  walk.things = things.data();
  walk.out = found.data();
  walk.count = things.size();
  if (!game_lock::Under(&FindParts, &walk)) {
    faulted = true;
    log::Line("pools: the joints of the game's things faulted and are not read again: what falls in them stays as it lies");
    return false;
  }
  // The parts themselves are no more the lock's than the frame's they were made for, and a body of another kind may have something
  // else there: each is read on its own, and one that cannot be is left out. Without any now there is nothing to read, nor
  // where they were made for no frame since they were last read: each takes a system call.
  static float parts[kMostJointParts][12];
  for (size_t i = 0; i < found.size(); ++i) {
    const Parts& one = found[i];
    if (!one.body || one.count > kMostJointParts) continue;
    (*out)[i] = JointsNow(one.first ? one.count : 0, one.made, things[i].known, [&]() -> const float* {
      return kinhook::memory::ReadSafe(one.first, parts, one.count * sizeof parts[0]) ? parts[0] : nullptr;
    });
  }
  return walk.fits;
}

bool ActiveVegetationNear(const float* passers_xyz, size_t passer_count, float radius, std::vector<VegObject>* out) {
  if (!out) return false;
  out->clear();
  if (g_faulted || !CodeFits() || !passers_xyz || passer_count == 0 || radius <= 0.0f) return false;
  static std::vector<float> passers_game;
  passers_game.resize(passer_count * 3);
  for (size_t i = 0; i < passer_count; ++i) {
    const natives::Vec3 g = game::ToGame(passers_xyz + i * 3);
    passers_game[i * 3 + 0] = g.x;
    passers_game[i * 3 + 1] = g.y;
    passers_game[i * 3 + 2] = g.z;
  }
  static std::vector<VegObject> scratch(128);
  VegNearWalk walk;
  walk.base = game_image::Get().base;
  walk.passers_game_xyz = passers_game.data();
  walk.passer_count = passer_count;
  walk.radius_sq = radius * radius;
  walk.map_ids = MapIds();
  walk.fastenings = Fastenings();
  walk.out = scratch.data();
  walk.room = scratch.size();
  const bool ok = Under(&WalkActiveVegNear, &walk) && walk.fits;
  NoteMapIdFault();
  if (!ok) return false;
  out->assign(scratch.begin(), scratch.begin() + static_cast<std::ptrdiff_t>(walk.count));
  for (VegObject& v : *out) game::FromGame(natives::Vec3{v.at[0], v.at[1], v.at[2]}, v.at);
  return true;
}

bool FindVegetation(uint64_t map_id, uint64_t model, const float director_at[3], float radius, VegObject* out) {
  if (!out) return false;
  *out = VegObject{};
  if (g_faulted || !CodeFits() || (!map_id && !model) || !director_at || radius <= 0.0f) return false;
  const natives::Vec3 g = game::ToGame(director_at);
  VegFindWalk walk;
  walk.base = game_image::Get().base;
  walk.map_id = map_id;
  walk.model = model;
  walk.game_at[0] = g.x;
  walk.game_at[1] = g.y;
  walk.game_at[2] = g.z;
  walk.radius_sq = radius * radius;
  walk.map_ids = MapIds();
  const bool ok = Under(&WalkFindVeg, &walk) && walk.fits && walk.found;
  NoteMapIdFault();
  if (!ok) return false;
  *out = walk.out;
  game::FromGame(natives::Vec3{out->at[0], out->at[1], out->at[2]}, out->at);
  return true;
}

bool ReadVegetationByNumber(uint32_t number, VegObject* out) {
  if (!out) return false;
  *out = VegObject{};
  if (g_faulted || !CodeFits() || number == 0) return false;
  VegNumberWalk walk;
  walk.base = game_image::Get().base;
  walk.number = number;
  walk.map_ids = MapIds();
  const bool ok = Under(&WalkVegByNumber, &walk) && walk.fits && walk.found;
  NoteMapIdFault();
  if (!ok) return false;
  *out = walk.out;
  game::FromGame(natives::Vec3{out->at[0], out->at[1], out->at[2]}, out->at);
  return true;
}

bool Objects(std::vector<Kept>* out) {
  if (g_faulted || !CodeFits()) return false;
  Whole whole;
  whole.base = game_image::Get().base;
  ++g_walks;
  static std::vector<Kept> scratch;
  if (scratch.size() < kMostRoom) scratch.resize(kMostRoom);
  whole.out = scratch.data();
  whole.room = scratch.size();
  const bool read = Under(&ReadAll, &whole) && whole.fits;
  if (read) out->assign(scratch.begin(), scratch.begin() + static_cast<std::ptrdiff_t>(whole.count));
  else out->clear();
  return read;
}

bool Places(Kind kind, std::vector<Place>* out, bool models) {
  out->clear();
  if (g_faulted || !CodeFits()) return false;
  static std::vector<Place> room(kMostAtAll);   // on the script thread only, and kept: a recording looks some twelve times a second
  Everywhere all;
  all.base = game_image::Get().base;
  all.kind = static_cast<uint32_t>(kind);
  all.models = models;
  all.out = room.data();
  all.room = room.size();
  if (!Under(&ReadPlaces, &all) || !all.fits) return false;
  out->assign(room.begin(), room.begin() + static_cast<std::ptrdiff_t>(all.count));
  for (Place& one : *out) game::FromGame(natives::Vec3{one.at[0], one.at[1], one.at[2]}, one.at);
  return true;
}

bool Ask(uint32_t number, More* out, Kind kind) {
  *out = More{};
  if (g_faulted || !MoreFits()) return false;
  Single one;
  one.kind = static_cast<uint32_t>(kind);
  one.base = game_image::Get().base;
  one.number = number;
  one.more = true;
  one.fastenings = Fastenings();
  if (!Under(&ReadOne, &one) || !one.there) return false;
  out->model = one.model;
  out->part_of = one.part_of;
  out->fastened = one.fastened;
  out->known = natives::Entity{one.entity[0], one.entity[1]};
  out->on_number = one.on_number;
  out->flags = one.flags;
  out->state = one.state;
  std::memcpy(out->at, one.at, sizeof out->at);
  out->bone = one.bone;
  return true;
}

uint32_t Walks() { return g_walks; }

natives::Entity ReferenceTo(uint32_t number, Kind kind) {
  if (g_faulted || !CodeFits()) return natives::Entity{};
  Single one;
  one.kind = static_cast<uint32_t>(kind);
  one.base = game_image::Get().base;
  one.number = number;
  one.make = Spare() > 0;
  if (!Under(&ReadOne, &one)) return natives::Entity{};
  const natives::Entity entity{one.entity[0], one.entity[1]};
  if (one.there && !entity.valid() && !one.make) SayShort(1);
  return entity;
}

References Count() {
  References now;
  const natives::ReferenceStore is = natives::References();
  if (is.room == 0) return now;
  now.room = is.room;
  now.used = is.used;
  uint32_t most = g_most_references.load();
  while (most < now.used && !g_most_references.compare_exchange_weak(most, now.used)) {
  }
  now.most = std::max(most, now.used);
  return now;
}

bool HowMany(uint32_t* vehicles, uint32_t* people, uint32_t* objects) {
  static const bool known = Reads(kTakesTheStores, kTakesThem);
  const auto used = [](Kind kind, uint32_t* out) {
    uintptr_t store = 0;
    return kinhook::memory::ReadSafe(game_image::Get().base + kStores + static_cast<uint32_t>(kind) * 8u, &store, sizeof store) && store &&
           kinhook::memory::ReadSafe(store + 0x10, out, sizeof *out);
  };
  return known && used(Kind::Vehicles, vehicles) && used(Kind::People, people) && used(Kind::Objects, objects);
}

}  // namespace gta6d::pools
