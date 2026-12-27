#include "plugin/reshade.h"

#include <windows.h>

#include <unknwn.h>

#include <atomic>
#include <mutex>

#include "core/reshade_module.h"

namespace gta6d::reshade {
namespace {

std::mutex g_mutex;   // g_name
std::string g_name;
std::atomic<uintptr_t> g_base{0};

}  // namespace

void Look() {
  const ReShadeModule found = FindReShade();
  std::lock_guard<std::mutex> lock(g_mutex);
  g_name = "ReShade " + (found.version.empty() ? std::string("of an unknown version") : found.version) + " (" + found.file + ")";
  g_base.store(found.base, std::memory_order_release);
}

bool Loaded() { return g_base.load(std::memory_order_acquire) != 0; }

std::string Name() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_name;
}

bool Inside(uintptr_t address) { return InsideModule(g_base.load(std::memory_order_acquire), address); }

IUnknown* Behind(IUnknown* object, const GUID& kind) { return BehindReShade(g_base.load(std::memory_order_acquire), object, kind); }

}  // namespace gta6d::reshade
