#include "plugin/natives.h"

#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iterator>
#include <mutex>
#include <unordered_map>

#include "core/native_cache.h"
#include "core/reference_room.h"
#include "plugin/game_image.h"
#include "plugin/game_lock.h"
#include "plugin/log.h"
#include "ui/files.h"

namespace gta6d::natives {
namespace {

std::mutex g_mutex;
std::unordered_map<uint64_t, uintptr_t> g_handlers;
std::atomic<uint32_t> g_faults{0};
std::atomic<uint64_t> g_last_faulted{0};
std::atomic<uint32_t> g_in_script_call{0};   // the Windows thread that is in one (InScriptCall), 0 for none
std::atomic<bool> g_said_outside{false};

// This Windows thread's number, as GetCurrentThreadId gives it: read where that reads it, without the call.
uint32_t ThisWindowsThread() { return __readgsdword(0x48); }

// The function table of the image: where each function begins and ends.
bool FunctionTable(const game_image::Image& image, const RUNTIME_FUNCTION** table, size_t* count) {
  __try {
    const auto* base = reinterpret_cast<const uint8_t*>(image.base);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    if (!dir.VirtualAddress || !dir.Size) return false;
    *table = reinterpret_cast<const RUNTIME_FUNCTION*>(base + dir.VirtualAddress);
    *count = dir.Size / sizeof(RUNTIME_FUNCTION);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

// The id a function loads in its cold block, when it is a native's handler. 0 for any other.
uint64_t IdOf(const game_image::Image& image, uint32_t begin, uint32_t end) {
  __try {
    const uint8_t* f = reinterpret_cast<const uint8_t*>(image.base) + begin;
    const uint32_t length = end - begin < 0x50 ? end - begin : 0x50;
    for (uint32_t o = 0; o + 4 <= length; ++o) {
      if (f[o] != 0x83 || f[o + 1] != 0x79 || f[o + 2] != 0x10 || f[o + 3] != 0x00) continue;   // cmp dword [rcx+10h], 0
      const uint8_t* target = nullptr;
      for (uint32_t k = o + 4; k < o + 16 && k + 6 <= end - begin; ++k) {
        if (f[k] == 0x78) {   // js rel8
          target = f + k + 2 + static_cast<int8_t>(f[k + 1]);
          break;
        }
        if (f[k] == 0x0F && f[k + 1] == 0x88) {   // js rel32
          int32_t rel = 0;
          std::memcpy(&rel, f + k + 2, 4);
          target = f + k + 6 + rel;
          break;
        }
      }
      const uintptr_t at = reinterpret_cast<uintptr_t>(target);
      if (!target || at < image.text_begin || at + 24 > image.text_end) return 0;
      for (int k = 0; k < 14; ++k) {
        if ((target[k] == 0x48 || target[k] == 0x49) && target[k + 1] >= 0xB8 && target[k + 1] <= 0xBF) {   // mov r64, imm64
          uint64_t id = 0;
          std::memcpy(&id, target + k + 2, 8);
          return id;
        }
      }
      return 0;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  return 0;
}

// The locks a native can hold when it faults, the one taken last first (plugin/game_lock.h).
constexpr game_lock::Lock kLocks[] = {game_lock::Lock::Looks, game_lock::Lock::Dressing, game_lock::Lock::Tasks, game_lock::Lock::Natives};

uint32_t Invoke(uintptr_t handler, Context* context) {
  __try {
    reinterpret_cast<Handler>(handler)(context);
    return 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return GetExceptionCode();
  }
}

// Where the game takes one of its store of references (plugin/pools.h): mov rcx, [kReferences], and the end it makes when none is left.
// The store: +0x0C how many there is room for, +0x10 how many are in use.
constexpr uint32_t kTakesAReference = 0xD3BB32, kReferences = 0x98F84A0;
constexpr uint8_t kTakesAReferenceSo[] = {0x48, 0x8B, 0x0D, 0x67, 0xC9, 0xBB, 0x08, 0x49, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
                                          0x48, 0x8B, 0x41, 0x20, 0x3D, 0xFE, 0xFF, 0xFF, 0x00, 0x0F, 0x84, 0x9D, 0x00, 0x00, 0x00};
ReferenceStore ReadReferences() {
  ReferenceStore is;
  const uintptr_t base = game_image::Get().base;
  if (!base) return is;
  __try {
    if (std::memcmp(reinterpret_cast<const void*>(base + kTakesAReference), kTakesAReferenceSo, sizeof kTakesAReferenceSo) != 0) return is;
    const uintptr_t store = *reinterpret_cast<const volatile uintptr_t*>(base + kReferences);
    if (!store) return is;
    const uint32_t room = *reinterpret_cast<const volatile uint32_t*>(store + 0x0C), used = *reinterpret_cast<const volatile uint32_t*>(store + 0x10);
    if (room != 0 && room <= 1u << 24 && used <= room) is = {used, room};
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  return is;
}

ReferenceRoom g_room;           // the script thread's: no other calls the natives it is asked for
uint32_t g_left_uncalled = 0;   // since it shut
std::atomic<uint32_t> g_made{0};   // references, for what the plugin asked
// Whether what needs a new reference may be asked of the game now. Where their store is not known it is, as ever.
bool RoomFor(RoomStep step) {
  if (step == RoomStep::Always) return true;
  const ReferenceStore is = ReadReferences();
  if (is.room == 0) return true;
  if (g_room.Look(is.room - is.used)) {
    if (g_room.shut() > 0) {
      log::Line("natives: %u of the game's %u references are in use: what needs a new one is not asked for (%zu of %zu)", is.used, is.room,
                g_room.shut(), std::size(kLeftAt));
    } else {
      log::Line("natives: %u of the game's %u references are in use: all is asked for again, %u were left out", is.used, is.room,
                std::exchange(g_left_uncalled, 0));
    }
  }
  return g_room.Allows(step);
}

}  // namespace

namespace {

// Documents\GTA6 Director\natives-<timestamp>-<size>.txt for this image; empty when there is no such folder.
std::string CachePath(const game_image::Image& image) {
  const std::string home = ui::HomeFolder();
  return home.empty() ? std::string() : home + "\\" + NativeCacheName(image.timestamp, image.size);
}

// The handlers the cache names, each checked on its own function. False when the cache is not this image's or one of
// them is not what it says.
bool FromCache(const game_image::Image& image, const std::string& path, std::unordered_map<uint64_t, uintptr_t>* out) {
  std::string text, error;
  NativeCache cache;
  if (path.empty() || !ui::FileExists(path) || !ui::ReadText(path, &text, &error) || !ReadNativeCache(text, &cache)) return false;
  if (cache.timestamp != image.timestamp || cache.size != image.size) return false;
  const uint32_t text0 = static_cast<uint32_t>(image.text_begin - image.base);
  const uint32_t text1 = static_cast<uint32_t>(image.text_end - image.base);
  std::unordered_map<uint64_t, uintptr_t> found;
  found.reserve(cache.natives.size());
  for (const CachedNative& one : cache.natives) {
    if (one.begin < text0 || one.end > text1 || one.end - one.begin < 0x10 || IdOf(image, one.begin, one.end) != one.id) {
      log::Line("natives: the cache names 0x%016llX at +0x%X, which is not its handler: the image is scanned again",
                static_cast<unsigned long long>(one.id), one.begin);
      return false;
    }
    found[one.id] = image.base + one.begin;
  }
  if (found.size() != cache.natives.size()) return false;
  *out = std::move(found);
  return true;
}

}  // namespace

size_t Scan() {
  const auto started = std::chrono::steady_clock::now();
  const auto took_ms = [&started] {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
  };
  const game_image::Image& image = game_image::Get();
  if (!image.base) return 0;
  const RUNTIME_FUNCTION* table = nullptr;
  size_t count = 0;
  if (!FunctionTable(image, &table, &count)) return 0;
  const std::string path = CachePath(image);
  std::unordered_map<uint64_t, uintptr_t> found;
  if (FromCache(image, path, &found)) {
    log::Line("natives: %zu handlers from the cache, each checked, in %.0f ms", found.size(), took_ms());
    std::lock_guard<std::mutex> lock(g_mutex);
    g_handlers = std::move(found);
    return g_handlers.size();
  }
  const uint32_t text0 = static_cast<uint32_t>(image.text_begin - image.base);
  const uint32_t text1 = static_cast<uint32_t>(image.text_end - image.base);
  std::unordered_map<uint64_t, CachedNative> where;
  std::unordered_map<uint64_t, int> seen;
  for (size_t i = 0; i < count; ++i) {
    const uint32_t begin = table[i].BeginAddress, end = table[i].EndAddress;
    if (begin < text0 || end > text1 || end <= begin || end - begin < 0x10) continue;
    const uint64_t id = IdOf(image, begin, end);
    if (!id) continue;
    if (++seen[id] == 1) where[id] = CachedNative{id, begin, end};
    else where.erase(id);   // two handlers with one id: never bound
  }
  NativeCache cache;
  cache.timestamp = image.timestamp;
  cache.size = image.size;
  for (const auto& [id, one] : where) {
    found[id] = image.base + one.begin;
    cache.natives.push_back(one);
  }
  log::Line("natives: the image scanned in %.0f ms", took_ms());
  // A program that runs the game may put functions of its own in place of some handlers: what it leaves is not the list
  // for all the others, where the one that is kept holds more.
  std::string kept, error;
  const size_t before = !path.empty() && ui::FileExists(path) && ui::ReadText(path, &kept, &error) ? CachedCount(kept, image.timestamp, image.size) : 0;
  error.clear();
  if (before > cache.natives.size()) {
    log::Line("natives: %zu handlers here, and %zu in the list that is kept, which stays", cache.natives.size(), before);
  } else if (!path.empty() && !cache.natives.empty() && !ui::WriteText(path, NativeCacheText(cache), &error)) {
    log::Line("natives: the handlers found could not be kept for the next plugin: %s", error.c_str());
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_handlers = std::move(found);
  return g_handlers.size();
}

size_t Count() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_handlers.size();
}

uintptr_t HandlerOf(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_handlers.find(id);
  return it == g_handlers.end() ? 0 : it->second;
}

std::vector<std::pair<uint64_t, uintptr_t>> Near(uint64_t id, size_t most) {
  std::vector<std::pair<uint64_t, uintptr_t>> all;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    all.assign(g_handlers.begin(), g_handlers.end());
  }
  std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
  const auto at = std::find_if(all.begin(), all.end(), [id](const auto& one) { return one.first == id; });
  if (at == all.end()) return {};
  const size_t index = static_cast<size_t>(at - all.begin());
  return {all.begin() + static_cast<std::ptrdiff_t>(index - std::min(index, most)),
          all.begin() + static_cast<std::ptrdiff_t>(std::min(all.size(), index + most + 1))};
}

void Rebind(uint64_t id, uintptr_t handler) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_handlers[id] = handler;
}

uint32_t Faults() { return g_faults.load(); }
uint64_t LastFaulted() { return g_last_faulted.load(); }

ReferenceStore References() { return ReadReferences(); }
bool FewReferences() { return g_room.shut() > 0; }
bool RoomToMake() { return RoomFor(RoomStep::Single); }
uint32_t ReferencesMade() { return g_made.load(); }
void CountMade(uint32_t references) { g_made.fetch_add(references); }

InScriptCall::InScriptCall() { g_in_script_call.store(ThisWindowsThread(), std::memory_order_relaxed); }
InScriptCall::~InScriptCall() { g_in_script_call.store(0, std::memory_order_relaxed); }

Result Call(uint64_t id, const Args& args) {
  // Every call of the plugin's comes through here: two numbers are read and compared, no more.
  if (ThisWindowsThread() != g_in_script_call.load(std::memory_order_relaxed) && !g_said_outside.exchange(true)) {
    log::Line("native 0x%016llX was called on a thread that is not the game's script thread (said once)", static_cast<unsigned long long>(id));
  }
  return CallFromOutside(id, args);
}

Result CallFromOutside(uint64_t id, const Args& args) {
  Result result;
  const uintptr_t handler = HandlerOf(id);
  if (!handler) return result;
  const RoomStep step = StepOf(id);
  result.left_out = !RoomFor(step);
  if (result.left_out) {
    ++g_left_uncalled;
    return result;
  }
  const uint32_t references = step == RoomStep::Always ? 0 : ReadReferences().used;
  Args copy = args;   // a native may write into its own argument cells
  Context context{copy.cells(), result.cells, copy.count(), 4};
  LockSeen before[std::size(kLocks)];
  for (size_t i = 0; i < std::size(kLocks); ++i) before[i] = game_lock::Look(kLocks[i]);
  const uint32_t fault = Invoke(handler, &context);
  if (step != RoomStep::Always) CountMade(std::max(ReadReferences().used, references) - references);
  if (fault) {
    // Cut off in the middle, it kept what it had taken, and the whole game waits for that.
    for (size_t i = 0; i < std::size(kLocks); ++i) game_lock::GiveBack(before[i], kLocks[i]);
    std::memset(result.cells, 0, sizeof(result.cells));
    result.fault = fault;
    g_last_faulted.store(id);
    if (g_faults.fetch_add(1) < 32) {
      log::Line("native 0x%016llX faulted (0x%08X)", static_cast<unsigned long long>(id), fault);
    }
    return result;
  }
  result.ok = true;
  return result;
}

}  // namespace gta6d::natives
