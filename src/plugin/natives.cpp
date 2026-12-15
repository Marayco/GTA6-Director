#include "plugin/natives.h"

#include <windows.h>

#include <atomic>
#include <mutex>
#include <unordered_map>

#include "plugin/game_image.h"
#include "plugin/log.h"

namespace gta6d::natives {
namespace {

std::mutex g_mutex;
std::unordered_map<uint64_t, uintptr_t> g_handlers;
std::atomic<uint32_t> g_faults{0};
std::atomic<uint64_t> g_last_faulted{0};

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

uint32_t Invoke(uintptr_t handler, Context* context) {
  __try {
    reinterpret_cast<Handler>(handler)(context);
    return 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return GetExceptionCode();
  }
}

}  // namespace

size_t Scan() {
  const game_image::Image& image = game_image::Get();
  if (!image.base) return 0;
  const RUNTIME_FUNCTION* table = nullptr;
  size_t count = 0;
  if (!FunctionTable(image, &table, &count)) return 0;
  const uint32_t text0 = static_cast<uint32_t>(image.text_begin - image.base);
  const uint32_t text1 = static_cast<uint32_t>(image.text_end - image.base);
  std::unordered_map<uint64_t, uintptr_t> found;
  std::unordered_map<uint64_t, int> seen;
  for (size_t i = 0; i < count; ++i) {
    const uint32_t begin = table[i].BeginAddress, end = table[i].EndAddress;
    if (begin < text0 || end > text1 || end <= begin || end - begin < 0x10) continue;
    const uint64_t id = IdOf(image, begin, end);
    if (!id) continue;
    if (++seen[id] == 1) found[id] = image.base + begin;
    else found.erase(id);   // two handlers with one id: never bound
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

void Rebind(uint64_t id, uintptr_t handler) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_handlers[id] = handler;
}

uint32_t Faults() { return g_faults.load(); }
uint64_t LastFaulted() { return g_last_faulted.load(); }

Result Call(uint64_t id, const Args& args) {
  Result result;
  const uintptr_t handler = HandlerOf(id);
  if (!handler) return result;
  Args copy = args;   // a native may write into its own argument cells
  Context context{copy.cells(), result.cells, copy.count(), 4};
  const uint32_t fault = Invoke(handler, &context);
  if (fault) {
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
