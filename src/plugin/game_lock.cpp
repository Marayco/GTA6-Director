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
constexpr Routine kFooting{0x4DA10F0, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00}};
constexpr uint32_t kLockRva = 0x0AAD44E0;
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
    for (const Routine* one : {&kTake, &kGive, &kPedOf, &kFooting}) {
      uint8_t now[sizeof one->starts] = {};
      if (known > 0 && (!kinhook::memory::ReadSafe(image.base + one->rva, now, sizeof now) || std::memcmp(now, one->starts, sizeof now) != 0)) known = -1;
    }
    if (known < 0) log::Line("game lock: the game's routines are not where 1.0.2.1 has them");
    g_known.store(known, std::memory_order_release);
  }
  return known > 0 ? image.base : 0;
}

LockSeen Read(uintptr_t base) {
  const uintptr_t lock = base + kLockRva;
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

// 1 it has the part, 0 not, -1 the look faulted.
int FootingGuarded(uintptr_t base, const natives::Entity& ped) {
  __try {
    natives::Entity ref = ped;
    const uintptr_t object = reinterpret_cast<uintptr_t (*)(natives::Entity*)>(base + kPedOf.rva)(&ref);
    if (!object) return 0;
    return reinterpret_cast<uintptr_t (*)(uint32_t)>(base + kFooting.rva)(*reinterpret_cast<const uint32_t*>(object + kPedIndexOff)) != 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}

}  // namespace

LockSeen Look() {
  const uintptr_t base = Base();
  return base ? Read(base) : LockSeen{static_cast<uint64_t>(kNobody) << 32, 0};
}

uint32_t GiveBack(const LockSeen& before) {
  const uintptr_t base = Base();
  // Taken once more first: from then on its owner is this thread, whatever the native left.
  if (!base || !Guarded(base + kTake.rva, base + kLockRva)) return 0;
  const uint32_t times = TimesToGiveBack(before, Read(base));
  for (uint32_t i = 0; i < times; ++i) {
    if (!Guarded(base + kGive.rva, base + kLockRva)) return i;
  }
  return times;
}

bool HasFooting(const natives::Entity& ped) {
  if (!ped.valid()) return false;
  const uintptr_t base = Base();
  if (!base) return true;
  const LockSeen before = Read(base);
  if (!Guarded(base + kTake.rva, base + kLockRva)) return false;
  const int footing = FootingGuarded(base, ped);
  // As often as it was taken, and what a fault on the way left of it.
  if (footing < 0) {
    GiveBack(before);
  } else {
    Guarded(base + kGive.rva, base + kLockRva);
  }
  return footing > 0;
}

}  // namespace gta6d::game_lock
