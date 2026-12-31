#include "plugin/world_doors.h"

#include <climits>
#include <cstring>

#include <kinhook/core/memory.hpp>

#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/game_image.h"
#include "plugin/game_lock.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/physics_rest.h"

namespace gta6d::world_doors {
namespace {

constexpr uint32_t kRecords = 0x7C22DF0, kObjects = 0xABBE7E0, kScripts = 0x9E24D78;
constexpr uint32_t kIsADoor = 0x633F2B0;   // what a record begins with
constexpr uint32_t kRecordSize = 0x130, kMostRecords = 4096, kMostObjects = 0x20000;
constexpr uint32_t kIndexBits = 0x1FFFF, kStateBits = 0x7FE0000;   // of an object's number, and of its state
constexpr float kCell = 32.0f;   // metres
constexpr uint32_t kSaid = 0x40;   // of a record: where what it is now is said
constexpr uint32_t kByScripts = 8, kOverThat[] = {9, 10, 12};

// The game's walk through the records: mov rsi, [kRecords]. How far one is open and what it is now, where it is told:
// vpinsrw xmm1, xmm0, [rsi+0xEA], 0; mov ecx, [rcx+0x34]. And where a script takes a place: mov rcx, [kScripts].
struct Code {
  uint32_t rva;
  uint8_t is[12];
};
constexpr Code kCode[] = {{0x2BF9956, {0x48, 0x8B, 0x35, 0x93, 0x94, 0x02, 0x05, 0x31, 0xFF, 0x48, 0xC7, 0x05}},
                          {0x1DDF9B5, {0xC5, 0xF9, 0xC4, 0x8E, 0xEA, 0x00, 0x00, 0x00, 0x00, 0x8B, 0x49, 0x34}},
                          {0x1FBC3B7, {0x48, 0x8B, 0x0D, 0xBA, 0x89, 0xE6, 0x07, 0x49, 0xB8, 0x00, 0x00, 0x00}}};

constexpr uint64_t kSetOpen = 0x74747C1F19CCFE39, kIsThere = 0x03F702CB2068322B;
constexpr uint64_t kSay = 0x395269F19E3F424E, kSayNothing = 0xADC134C21B0AB75D;

bool Known() {
  static const bool known = [] {
    bool same = game_lock::Known();
    for (const Code& one : kCode) {
      uint8_t is[sizeof one.is] = {};
      same = same && kinhook::memory::ReadSafe(game_image::Get().base + one.rva, is, sizeof is) && std::memcmp(is, one.is, sizeof is) == 0;
    }
    if (!same) log::Line("doors: the game's doors are not where they are known to be: none is recorded, and none moves with a film");
    return same;
  }();
  return known;
}

template <typename T>
T At(uintptr_t address) {
  return *reinterpret_cast<const volatile T*>(address);
}

struct Store {
  uintptr_t first = 0, states = 0;
  uint32_t size = 0, room = 0, mask = 0;
  bool Open(uintptr_t at) {
    const uintptr_t store = At<uintptr_t>(at);
    if (!store) return false;
    first = At<uintptr_t>(store);
    size = At<uint32_t>(store + 0x08);
    room = At<uint32_t>(store + 0x0C);
    states = At<uintptr_t>(store + 0x28);
    mask = At<uint32_t>(store + 0x30);
    return first && states && size && room && mask;
  }
  uint32_t State(uint32_t i) const { return At<uint32_t>(states + i * 4ull); }
};

struct Read {
  uint64_t id;
  WorldDoorRecord is;
  uint8_t type;
  float at[3];   // the game's axes
  uint32_t index;    // its object's place in the store
  uint32_t number;   // ... and number
};
struct Walk {
  uintptr_t base = 0;
  Read* found = nullptr;   // room for kMostRecords
  uint32_t count = 0;
  DoorRoom room;
  bool fits = false;
};

WorldDoorRecord::Said SaidIn(uintptr_t record, uint32_t place) {
  return {At<uint32_t>(record + kSaid + place * 8), At<uint32_t>(record + kSaid + place * 8 + 4)};
}

// With the natives' lock held; a fault in it ends it (game_lock::Under).
void Go(void* with) {
  Walk& walk = *static_cast<Walk*>(with);
  Store records, objects;
  if (!records.Open(walk.base + kRecords) || records.size != kRecordSize || records.room > kMostRecords) return;
  if (!objects.Open(walk.base + kObjects) || objects.size < 0xF0 || objects.room > kMostObjects) return;
  walk.fits = true;
  for (uint32_t i = 0; i < records.room; ++i) {
    if ((records.State(i) & records.mask) != records.mask) {
      walk.room.Count(0);
      continue;
    }
    const uintptr_t record = records.first + static_cast<uintptr_t>(i) * records.size;
    if (At<uintptr_t>(record) != walk.base + kIsADoor) continue;
    Read& one = walk.found[walk.count];
    one.is.use = At<uint8_t>(record + 0x22);
    walk.room.Count(one.is.use);
    one.id = At<uint64_t>(record + 0x10);
    if (one.id == 0) continue;
    one.type = At<uint8_t>(record + 0x20);
    one.is.is = At<uint32_t>(record + 0x34);
    one.is.scripts = SaidIn(record, kByScripts);
    for (int k = 0; k < 3; ++k) one.is.over[k] = SaidIn(record, kOverThat[k]);
    one.is.script = At<uint32_t>(record + 0xD4);
    one.is.open = At<uint16_t>(record + 0xEA);
    one.is.object = false;
    const uint32_t number = At<uint32_t>(record + 0x2C), index = number & kIndexBits;
    if (index < objects.room) {
      const uint32_t state = objects.State(index);
      const uintptr_t object = objects.first + static_cast<uintptr_t>(index) * objects.size;
      if ((~state & objects.mask) == 0 && (state & kStateBits) == (number & ~kIndexBits)) {
        one.is.object = true;
        for (uint32_t k = 0; k < 3; ++k) one.at[k] = (k < 2 ? kCell * static_cast<float>(At<int16_t>(object + 0x7C + k * 2)) : 0.0f) + At<float>(object + 0x70 + k * 4);
        // The record has the place in the store and the state alone; the thing itself has the number the store goes by.
        one.index = index;
        one.number = At<uint32_t>(object + 0x9C);
      }
    }
    ++walk.count;
  }
}

void Say(uint64_t id, int which, int what, int no_more) {
  natives::Call(kSay, natives::Args().U(id).B(true).I(which).I(what).I(no_more));
}

struct Doors {
  std::vector<Door> all;
  DoorRoom room;
};
DoorsReadLast<Doors> g_read;

bool ReadAll(Doors* doors) {
  doors->all.clear();
  static bool faulted = false;
  if (faulted || !Known()) return false;
  static std::vector<Read> found(kMostRecords);
  Walk walk;
  walk.base = game_image::Get().base;
  walk.found = found.data();
  if (!game_lock::Under(&Go, &walk)) {
    faulted = true;
    log::Line("doors: the game's records of its doors faulted and are not read again");
    return false;
  }
  if (!walk.fits) {
    static bool said = false;
    if (!said) log::Line("doors: the game's store of doors is not as it is known to be");
    said = true;
    return false;
  }
  doors->room = walk.room;
  doors->all.reserve(walk.count);
  for (uint32_t i = 0; i < walk.count; ++i) {
    const Read& one = found[i];
    Door& door = doors->all.emplace_back();
    door.look.id = one.id;
    door.look.type = one.type;
    door.now = NowOf(one.is);
    door.look.open = door.now.open;
    door.look.broken = door.now.off;
    if (one.is.object) {
      natives::Vec3 at;
      at.x = one.at[0];
      at.y = one.at[1];
      at.z = one.at[2];
      game::FromGame(at, door.look.at);
      door.object = one.index;
      door.number = one.number;
    }
  }
  return true;
}

}  // namespace

const std::vector<Door>* All(DoorRoom* room) {
  const Doors* const doors = g_read.Get(game_clock::Ticks(), &ReadAll);
  if (!doors) return nullptr;
  if (room) room->records = doors->room.records;
  return &doors->all;
}

bool IsThere(uint64_t id) { return natives::Call(kIsThere, natives::Args().U(id)).Bool(); }

int PlacesLeft() {
  uintptr_t store = 0;
  uint32_t room = 0, used = 0;
  if (!Known() || !kinhook::memory::ReadSafe(game_image::Get().base + kScripts, &store, sizeof store) || !store ||
      !kinhook::memory::ReadSafe(store + 0x0C, &room, sizeof room) || !kinhook::memory::ReadSafe(store + 0x10, &used, sizeof used)) {
    return 0;
  }
  return used < room && room <= INT_MAX ? static_cast<int>(room - used) : 0;
}

void Tell(uint64_t id, const HeldWorldDoor::Tell& tell) {
  using Lock = HeldWorldDoor::Lock;
  if (tell.any()) g_read.Told();
  if (tell.unlock) Say(id, 1, 0, 0);
  if (tell.open) natives::Call(kSetOpen, natives::Args().U(id).F(tell.to).B(true).I(0));
  if (tell.open) physics_rest::Put();
  if (tell.lock == Lock::NobodySays) natives::Call(kSayNothing, natives::Args().U(id).B(true));
  if (tell.lock == Lock::Unsaid) Say(id, 0, 0, 1);
  if (tell.lock == Lock::Says) Say(id, 1, 1, 0);
}

void LockAgain(uint64_t id) {
  g_read.Told();
  Say(id, 1, 1, 0);
}

}  // namespace gta6d::world_doors
