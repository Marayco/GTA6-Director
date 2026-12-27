#include "plugin/game_lock.h"

#include <windows.h>

#include <atomic>
#include <cstring>

#include <kinhook/core/memory.hpp>

#include "plugin/game_image.h"
#include "plugin/log.h"

namespace gta6d::game_lock {
namespace {

constexpr uint32_t kBuild = 1794606036;   // Xbox Series 1.0.2.1

struct Routine {
  uint32_t rva;
  uint8_t starts[12];   // looked at before it is ever called
};
constexpr Routine kTake{0x4B40, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28}};
constexpr Routine kGive{0x4D9DAB0, {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10, 0x75, 0x2A, 0x49, 0xB8, 0x00, 0x00}};
constexpr Routine kPedOf{0x526E340, {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x86, 0x8F, 0x1C, 0xFB, 0x48, 0x85}};
constexpr Routine kPart46{0x4DA10F0, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00}};
constexpr Routine kPart47{0x4DD7540, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00}};
constexpr uint32_t kCountOff = 0x10;
constexpr uint32_t kPedIndexOff = 0x9C;

using LockCall = void (*)(uintptr_t);

std::atomic<int> g_known{0};   // 1 the game's routines are where they are known, -1 not

// The game's base where the routines are the known ones, otherwise 0.
uintptr_t Base() {
  const game_image::Image& image = game_image::Get();
  if (!image.base) return 0;
  int known = g_known.load(std::memory_order_acquire);
  if (known == 0) {
    known = image.timestamp == kBuild ? 1 : -1;
    for (const Routine* one : {&kTake, &kGive, &kPedOf, &kPart46, &kPart47}) {
      uint8_t now[sizeof one->starts] = {};
      const uintptr_t at = image.base + one->rva;
      const bool exact = kinhook::memory::ReadSafe(at, now, sizeof now) && std::memcmp(now, one->starts, sizeof now) == 0;
      const bool detoured =
          one == &kTake && game_image::NativeDetourSlot(at, one->starts + 5, sizeof one->starts - 5) != nullptr;
      if (known > 0 && !exact && !detoured) known = -1;
    }
    if (known < 0) log::Line("game lock: the game's routines are not where 1.0.2.1 has them");
    g_known.store(known, std::memory_order_release);
  }
  return known > 0 ? image.base : 0;
}

LockSeen Read(uintptr_t lock) {
  LockSeen seen;
  seen.word = *reinterpret_cast<const volatile uint64_t*>(lock);
  seen.count = *reinterpret_cast<const volatile uint32_t*>(lock + kCountOff);
  return seen;
}

bool Guarded(uintptr_t routine, uintptr_t lock) {
  __try {
    reinterpret_cast<LockCall>(routine)(lock);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

bool CallGuarded(void (*what)(void*), void* with) {
  __try {
    what(with);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

// The ped's parts, a bit for each; -1 the look faulted.
constexpr int kThere = 1, kHas46 = 2, kHas47 = 4;
int PartsGuarded(uintptr_t base, const natives::Entity& ped) {
  using PartOf = uintptr_t (*)(uint32_t);
  __try {
    natives::Entity ref = ped;
    const uintptr_t object = reinterpret_cast<uintptr_t (*)(natives::Entity*)>(base + kPedOf.rva)(&ref);
    if (!object) return 0;
    const uint32_t index = *reinterpret_cast<const uint32_t*>(object + kPedIndexOff);
    return kThere | (reinterpret_cast<PartOf>(base + kPart46.rva)(index) ? kHas46 : 0) |
           (reinterpret_cast<PartOf>(base + kPart47.rva)(index) ? kHas47 : 0);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}

// The ped's parts, looked at under the natives' lock; 0 for no ped and after a fault.
int PartsOf(uintptr_t base, const natives::Entity& ped) {
  const uintptr_t lock = base + static_cast<uint32_t>(Lock::Natives);
  const LockSeen before = Read(lock);
  if (!Guarded(base + kTake.rva, lock)) return 0;
  const int parts = PartsGuarded(base, ped);
  // As often as it was taken, and what a fault on the way left of it.
  if (parts < 0) {
    GiveBack(before);
    return 0;
  }
  Guarded(base + kGive.rva, lock);
  return parts;
}

}  // namespace

bool Known() { return Base() != 0; }

bool Under(void (*what)(void*), void* with) {
  const uintptr_t base = Base();
  if (!base) return false;
  const uintptr_t lock = base + static_cast<uint32_t>(Lock::Natives);
  const LockSeen before = Read(lock);
  if (!Guarded(base + kTake.rva, lock)) return false;
  if (!CallGuarded(what, with)) {
    GiveBack(before);
    return false;
  }
  Guarded(base + kGive.rva, lock);
  return true;
}

LockSeen Look(Lock lock) {
  const uintptr_t base = Base();
  return base ? Read(base + static_cast<uint32_t>(lock)) : LockSeen{static_cast<uint64_t>(kNobody) << 32, 0};
}

uint32_t GiveBack(const LockSeen& before, Lock which) {
  const uintptr_t base = Base();
  const uintptr_t lock = base + static_cast<uint32_t>(which);
  // Taken once more first: from then on its owner is this thread, whatever the native left.
  if (!base || !Guarded(base + kTake.rva, lock)) return 0;
  const uint32_t times = TimesToGiveBack(before, Read(lock));
  for (uint32_t i = 0; i < times; ++i) {
    if (!Guarded(base + kGive.rva, lock)) return i;
  }
  return times;
}

bool IsPed(const natives::Entity& entity) {
  if (!entity.valid()) return false;
  const uintptr_t base = Base();
  return base && (PartsOf(base, entity) & kThere);
}

bool HasFooting(const natives::Entity& ped) {
  if (!ped.valid()) return false;
  const uintptr_t base = Base();
  if (!base) return true;
  const int parts = PartsOf(base, ped);
  return (parts & kThere) && (!(parts & kHas47) || (parts & kHas46));
}

bool MayAskInAir(const natives::Entity& ped) {
  if (!ped.valid()) return false;
  const uintptr_t base = Base();
  return !base || (PartsOf(base, ped) & kHas46);
}

}  // namespace gta6d::game_lock
