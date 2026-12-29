#include "plugin/pools.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <utility>

#include <kinhook/core/memory.hpp>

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
// Where the game asks which weapon an object is: call kWeaponOf, then +0x28, +0x28 and the hash at +0x20.
constexpr uint32_t kTakesTheWeapon = 0x3AF0B75;
constexpr uint8_t kTakesTheWeaponSo[] = {0xE8, 0x26, 0x9A, 0x3B, 0x01, 0x48, 0x85, 0xC0, 0x74, 0x1C, 0x48, 0x8B, 0x40, 0x28, 0x48, 0x85, 0xC0, 0x74,
                                         0x13, 0x48, 0x8B, 0x40, 0x28, 0x4C, 0x8B, 0x6C, 0x24, 0x68, 0x48, 0x85, 0xC0, 0x74, 0x0A, 0x8B, 0x40, 0x20};
// Where the game takes one of its store of references: mov rcx, [kReferences], and the end it makes when none is left.
constexpr uint32_t kTakesAReference = 0xD3BB32, kReferences = 0x98F84A0;
constexpr uint8_t kTakesAReferenceSo[] = {0x48, 0x8B, 0x0D, 0x67, 0xC9, 0xBB, 0x08, 0x49, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
                                          0x48, 0x8B, 0x41, 0x20, 0x3D, 0xFE, 0xFF, 0xFF, 0x00, 0x0F, 0x84, 0x9D, 0x00, 0x00, 0x00};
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

constexpr uint32_t kLeftForTheGame = 300;   // of the references: none are made here when no more than these are left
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
  Found* found = nullptr;   // room for `most`, the nearest first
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
// Which weapon one of the game's is, 0 where that cannot be read. By guarded reads: were a place wrong here, nothing else would
// stop being read for it.
uint32_t HashOf(uintptr_t weapon) {
  uintptr_t kind = 0, said = 0;
  uint32_t hash = 0;
  if (!kinhook::memory::ReadSafe(weapon + 0x28, &kind, sizeof kind) || !kind) return 0;
  if (!kinhook::memory::ReadSafe(kind + 0x28, &said, sizeof said) || !said) return 0;
  return kinhook::memory::ReadSafe(said + 0x20, &hash, sizeof hash) ? hash : 0;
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

// With the natives' lock held; a fault in it ends it (game_lock::Under).
void Go(void* with) {
  Walk& walk = *static_cast<Walk*>(with);
  Store store;
  if (!store.Open(walk.base, walk.kind)) return;
  walk.fits = true;
  walk.all = store.used;
  for (uint32_t i = 0; i < store.room; ++i) {
    const uintptr_t object = store.Object(i);
    if (!object) continue;
    float square = 0;
    for (uint32_t k = 0; k < 3; ++k) {
      const float by = PlaceOf(object, k) - walk.at[k];
      square += by * by;
    }
    if (!(square <= walk.within * walk.within)) continue;   // nor one that is nowhere
    const float away = std::sqrt(square);
    size_t to = walk.count < walk.most ? walk.count++ : walk.most;
    while (to > 0 && walk.found[to - 1].away > away) {
      if (to < walk.most) walk.found[to] = walk.found[to - 1];
      --to;
    }
    if (to < walk.most) {
      walk.found[to] = Found{};
      walk.found[to].object = object;
      walk.found[to].away = away;
    }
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

template <size_t kCount>
bool Reads(uint32_t rva, const uint8_t (&wanted)[kCount]) {
  uint8_t is[kCount] = {};
  return kinhook::memory::ReadSafe(game_image::Get().base + rva, is, kCount) && std::memcmp(is, wanted, kCount) == 0;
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
                      Reads(kTakesTheWeapon, kTakesTheWeaponSo);
    if (!same) log::Line("pools: the game does not tell which object is a weapon: what is on somebody beside one is not recorded");
    return same;
  }();
  return fits;
}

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
  if (one.make && !one.entity[0] && !one.entity[1]) reference_of(object, one.entity, kMakeOne);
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

}  // namespace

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

bool Objects(std::vector<Kept>* out) {
  if (g_faulted || !CodeFits()) return false;
  Whole whole;
  whole.base = game_image::Get().base;
  ++g_walks;
  out->resize(kMostRoom);
  whole.out = out->data();
  whole.room = out->size();
  const bool read = Under(&ReadAll, &whole) && whole.fits;
  out->resize(read ? whole.count : 0);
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
  static const bool known = Reads(kTakesAReference, kTakesAReferenceSo);
  References now;
  uintptr_t store = 0;
  uint32_t is[2] = {};
  if (!known || !kinhook::memory::ReadSafe(game_image::Get().base + kReferences, &store, sizeof store) || !store ||
      !kinhook::memory::ReadSafe(store + 0x0C, is, sizeof is) || is[0] == 0 || is[0] > 1u << 24 || is[1] > is[0]) {
    return now;
  }
  now.room = is[0];
  now.used = is[1];
  uint32_t most = g_most_references.load();
  while (most < now.used && !g_most_references.compare_exchange_weak(most, now.used)) {
  }
  now.most = std::max(most, now.used);
  return now;
}

}  // namespace gta6d::pools
