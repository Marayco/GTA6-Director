#include "plugin/blasts.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>

#include <kinhook/core/memory.hpp>
#include <kinhook/core/types.hpp>
#include <kinhook/hooks/hook_engine.hpp>

#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/pools.h"

namespace gta6d::blasts {
namespace {

using kinhook::memory::ReadSafe;

constexpr uint32_t kList = 0x7645500, kStore = 0x76462D0;
constexpr uint32_t kAllSlots = 32;
constexpr uint32_t kSizeOfOne = 0x1FA0, kMostRoom = 0x1000;
// Where the game puts one into the list: lea r14, [kList], and on by 16 for a jet. And where it looks for room: mov r10, [kStore].
constexpr uint32_t kPutsOne = 0x2519CD6, kLooksForRoom = 0x2519940;
constexpr uint8_t kPutsOneSo[] = {0x4C, 0x8D, 0x35, 0x23, 0xB8, 0x12, 0x05, 0xC1, 0xE2, 0x04, 0x4C, 0x01, 0xF0, 0x8D, 0x4A, 0x10};
constexpr uint8_t kLooksSo[] = {0x4C, 0x8B, 0x15, 0x89, 0xC9, 0x12, 0x05, 0x41, 0x8B, 0x42, 0x0C, 0x41, 0x3B, 0x42, 0x10};
// Prologue of the routine that inserts a blast into the 32-slot list: void* __fastcall(uintptr_t entry, uint32_t delay_ms).
constexpr uint32_t kInsertBlast = 0x2519CB0;
constexpr uint8_t kInsertBlastStarts[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0x48, 0x8D, 0x0D, 0xF5};
// The place around which nothing is shown, and how far, 0 for none; and a bit for each free look for what its fire may burn on.
constexpr uint32_t kNoneShownAt = 0x92AC910, kFreeLooks = 0x6B15F80;

constexpr size_t kMaxCaptured = 128;
constexpr uint32_t kDrainMs = 2000;

using InsertBlastFn = void* (*)(uintptr_t entry, uint32_t delay_ms);

kinhook::hooks::InlineHook g_insert_hook;
std::atomic<uintptr_t> g_insert_target{0};
std::atomic<bool> g_insert_hooked{false};
std::atomic<bool> g_insert_active{false};
std::atomic<bool> g_insert_gone{true};
std::atomic<int> g_inside{0};
std::mutex g_hook_mutex;
std::mutex g_captured_mutex;
std::deque<RunningBlast> g_captured[2];   // for each Reader its own

struct Inside {
  Inside() { g_inside.fetch_add(1, std::memory_order_acq_rel); }
  ~Inside() { g_inside.fetch_sub(1, std::memory_order_acq_rel); }
};

struct Store {
  uintptr_t first = 0;
  uint32_t size = 0, room = 0, used = 0;
};
bool Open(Store* store) {
  uintptr_t at = 0;
  if (!ReadSafe(game_image::Get().base + kStore, &at, sizeof at) || !at) return false;
  struct {
    uintptr_t first;
    uint32_t size, room, used;
  } is = {};
  if (!ReadSafe(at, &is, 0x14)) return false;
  store->first = is.first;
  store->size = is.size;
  store->room = is.room;
  store->used = is.used;
  return is.first && is.size == kSizeOfOne && is.room != 0 && is.room <= kMostRoom;
}

template <typename T>
bool Read(uintptr_t at, T* out) { return ReadSafe(at, out, sizeof *out); }

bool InStore(const Store& store, uintptr_t entry) {
  return entry >= store.first && (entry - store.first) % kSizeOfOne == 0 && (entry - store.first) / kSizeOfOne < store.room;
}

bool ReadOne(uintptr_t entry, RunningBlast* out, bool require_begun = true) {
  if (require_begun) {
    uint8_t begun = 0;
    if (!Read(entry + 0x1131, &begun) || begun != 1) return false;
  }
  uint8_t unseen = 0;
  uintptr_t what = 0;
  float at[3] = {};
  if (!Read(entry, &out->kind) || !Read(entry + 0x10, &what) || !ReadSafe(entry + 0x60, at, sizeof at) || !Read(entry + 0x10EC, &out->size) ||
      !Read(entry + 0x1122, &unseen) || !Read(entry + 0x1A68, &out->birth)) {
    return false;
  }
  if (out->kind < 0 || out->kind > kLastBlastKind) return false;
  if (!std::isfinite(at[0]) || !std::isfinite(at[1]) || !std::isfinite(at[2]) || !std::isfinite(out->size)) return false;
  natives::Vec3 place{};
  place.x = at[0];
  place.y = at[1];
  place.z = at[2];
  game::FromGame(place, out->at);
  out->entry = entry;
  out->echo = unseen != 0;
  // What blew up may be gone by now: it counts only when it is as one of the game's is.
  out->vehicle = false;
  out->object = 0;
  uint8_t kind = 0;
  uint32_t number = 0;
  if (what && Read(what + 0x30, &kind) && Read(what + 0x9C, &number)) {
    constexpr uint32_t kKindFrom = 17, kKindBits = 0x1F;   // of a number (plugin/pools.h)
    const bool fits = (number >> kKindFrom & kKindBits) == kind;
    out->vehicle = fits && kind == static_cast<uint8_t>(pools::Kind::Vehicles);
    out->object = fits && kind == static_cast<uint8_t>(pools::Kind::Objects) ? number : 0;
  }
  return true;
}

bool ReadHookedGuarded(uintptr_t entry, RunningBlast* out) {
  __try {
    Store store;
    if (!Open(&store) || !InStore(store, entry)) return false;
    return ReadOne(entry, out, false);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

void CaptureHooked(uintptr_t entry) {
  RunningBlast one;
  if (!ReadHookedGuarded(entry, &one)) return;
  std::lock_guard<std::mutex> lock(g_captured_mutex);
  for (std::deque<RunningBlast>& captured : g_captured) {
    const auto same = [&](const RunningBlast& existing) { return existing.entry == one.entry && existing.birth == one.birth; };
    if (std::any_of(captured.begin(), captured.end(), same)) continue;
    if (captured.size() >= kMaxCaptured) captured.pop_front();
    captured.push_back(one);
  }
}

void* OnInsertBlast(uintptr_t entry, uint32_t delay_ms) {
  Inside inside;
  const auto admitted = g_insert_hook.Rundown().TryEnter();
  if (!admitted) {
    for (int i = 0; i < 2000 && !g_insert_gone.load(std::memory_order_acquire); ++i) Sleep(1);
    return reinterpret_cast<InsertBlastFn>(g_insert_target.load(std::memory_order_acquire))(entry, delay_ms);
  }
  void* const result = g_insert_hook.Original<InsertBlastFn>()(entry, delay_ms);
  // Only capture immediate blasts (delay_ms == 0) in OnInsertBlast. Delayed blasts (delay_ms > 0) are
  // scheduled ahead of time and detonated later; blasts::Running() captures them at exact detonation when
  // begun == 1 so mission/C4 blasts never blow up early on playback.
  if (result != nullptr && delay_ms == 0 && g_insert_active.load(std::memory_order_acquire)) {
    CaptureHooked(reinterpret_cast<uintptr_t>(result));
  }
  return result;
}

}  // namespace

bool Known() {
  static const bool known = [] {
    uint8_t puts[sizeof kPutsOneSo] = {}, looks[sizeof kLooksSo] = {};
    const uintptr_t base = game_image::Get().base;
    const bool same = base && ReadSafe(base + kPutsOne, puts, sizeof puts) && std::memcmp(puts, kPutsOneSo, sizeof puts) == 0 &&
                      ReadSafe(base + kLooksForRoom, looks, sizeof looks) && std::memcmp(looks, kLooksSo, sizeof looks) == 0;
    if (!same) log::Line("blasts: the game's explosions are not where they are known to be: none is recorded, nor told from another as a film plays");
    return same;
  }();
  return known;
}

void Install() {
  std::lock_guard<std::mutex> lock(g_hook_mutex);
  if (g_insert_hooked.load(std::memory_order_acquire) || !Known()) return;
  const uintptr_t base = game_image::Get().base;
  if (!base) return;
  const uintptr_t target = base + kInsertBlast;
  uint8_t prologue[sizeof kInsertBlastStarts] = {};
  if (!ReadSafe(target, prologue, sizeof prologue) || std::memcmp(prologue, kInsertBlastStarts, sizeof prologue) != 0) {
    log::Line("blasts: explosion insertion routine is not where it is known to be: single-frame hook disabled");
    return;
  }
  kinhook::hooks::InlineHookConfig config;
  config.name = "InsertBlast";
  config.target = target;
  config.detour = reinterpret_cast<uintptr_t>(&OnInsertBlast);
  config.preimages.push_back({"InsertBlast prologue", target, "41 56 56 57 53 48 83 EC 28 48 89 CE 48 8D 0D F5"});
  g_insert_target.store(target, std::memory_order_release);
  g_insert_hook.Rundown().Reset();
  g_insert_gone.store(false, std::memory_order_release);
  g_insert_active.store(true, std::memory_order_release);
  kinhook::Status status = g_insert_hook.Install(config);
  if (!status) {
    config.allow_far_patch = true;
    status = g_insert_hook.Install(config);
  }
  if (!status) {
    g_insert_active.store(false, std::memory_order_release);
    g_insert_gone.store(true, std::memory_order_release);
    log::Line("blasts: cannot hook explosion insertion: %s %s", kinhook::StatusCodeName(status.code), status.detail.c_str());
    return;
  }
  g_insert_hooked.store(true, std::memory_order_release);
  log::Line("blasts: hooked explosion insertion at game+0x%X", kInsertBlast);
}

void Shutdown() {
  std::lock_guard<std::mutex> lock(g_hook_mutex);
  g_insert_active.store(false, std::memory_order_release);
  if (!g_insert_hooked.load(std::memory_order_acquire)) {
    std::lock_guard<std::mutex> cap_lock(g_captured_mutex);
    for (std::deque<RunningBlast>& captured : g_captured) captured.clear();
    return;
  }
  const kinhook::Status intact = g_insert_hook.VerifyIntegrity();
  if (!intact) {
    log::Line("blasts: explosion insertion hook was patched again by someone else: leaving the detour in");
    return;
  }
  const kinhook::Status status = g_insert_hook.Remove(kDrainMs);
  if (!status) {
    log::Line("blasts: explosion insertion hook could not be removed cleanly: %s %s", kinhook::StatusCodeName(status.code), status.detail.c_str());
    if (g_insert_hook.installed()) g_insert_hook.Rundown().Reset();
    return;
  }
  g_insert_gone.store(true, std::memory_order_release);
  g_insert_hooked.store(false, std::memory_order_release);
  const ULONGLONG deadline = GetTickCount64() + kDrainMs;
  while (g_inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
  if (g_inside.load(std::memory_order_acquire) == 0) Sleep(50);
  else log::Line("blasts: a thread is still inside the explosion insertion hook");
  {
    std::lock_guard<std::mutex> cap_lock(g_captured_mutex);
    for (std::deque<RunningBlast>& captured : g_captured) captured.clear();
  }
  log::Line("blasts: explosion insertion hook removed");
}

bool Running(Reader reader, std::vector<RunningBlast>* out) {
  if (!out) return false;
  out->clear();
  if (!Known()) return false;
  std::deque<RunningBlast> hooked;
  {
    std::lock_guard<std::mutex> lock(g_captured_mutex);
    hooked.swap(g_captured[static_cast<size_t>(reader)]);
  }
  // The hook sees one before it has begun: one that still runs is told as it is by now.
  const auto tell = [&](const RunningBlast& one) {
    const auto had = std::find_if(out->begin(), out->end(), [&](const RunningBlast& existing) { return existing.entry == one.entry && existing.birth == one.birth; });
    if (had != out->end()) *had = one;
    else out->push_back(one);
  };
  for (const RunningBlast& one : hooked) tell(one);
  Store store;
  if (!Open(&store)) {
    static bool said = false;
    if (!said) log::Line("blasts: the game's store of explosions is not as it is known to be: %u bytes each, room for %u", store.size, store.room);
    said = true;
    return !out->empty();
  }
  const uintptr_t list = game_image::Get().base + kList;
  uintptr_t entries[kAllSlots] = {};
  if (!ReadSafe(list, entries, sizeof entries)) return !out->empty();
  for (uint32_t i = 0; i < kAllSlots; ++i) {
    const uintptr_t entry = entries[i];
    if (!InStore(store, entry)) continue;
    RunningBlast one;
    if (!ReadOne(entry, &one, true)) continue;
    // Another may have taken its place meanwhile.
    uintptr_t still = 0;
    uint32_t birth = 0;
    if (!Read(list + i * sizeof entry, &still) || still != entry || !Read(entry + 0x1A68, &birth) || birth != one.birth) continue;
    tell(one);
  }
  return true;
}

uint32_t NumberOf(const natives::Entity& thing, const BlastList& list, size_t fresh) {
  if (!thing.valid()) return 0;
  const std::vector<BlastList::One>& all = list.all();
  for (size_t i = all.size() - fresh; i < all.size(); ++i) {
    pools::More more;
    if (all[i].blast.object != 0 && pools::Ask(all[i].blast.object, &more) && more.known == thing) return all[i].blast.object;
  }
  return 0;
}

std::string Room() {
  if (!Known()) return "the game's explosions are not known";
  Store store;
  const bool open = Open(&store);
  float none_shown[4] = {};
  uint64_t free_looks = 0;
  const uintptr_t base = game_image::Get().base;
  const bool read = ReadSafe(base + kNoneShownAt, none_shown, sizeof none_shown) && Read(base + kFreeLooks, &free_looks);
  int looks = 0;
  for (; free_looks; free_looks &= free_looks - 1) ++looks;
  char line[200];
  std::snprintf(line, sizeof line, "%u of %u explosions%s, none shown within %.1f m of the game's (%.1f, %.1f, %.1f), %d of 64 looks free%s", store.used, store.room,
                open ? "" : " (not as known)", none_shown[3], none_shown[0], none_shown[1], none_shown[2], looks, read ? "" : " (not read)");
  return line;
}

}  // namespace gta6d::blasts
