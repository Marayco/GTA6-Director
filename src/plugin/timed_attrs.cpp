#include "plugin/timed_attrs.h"

#include <windows.h>

#include <atomic>
#include <cstring>
#include <string>

#include <kinhook/core/memory.hpp>

#include "core/timed_attrs.h"
#include "plugin/game_clock.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/routines.h"

namespace gta6d::timed_attrs {
namespace {

// Of build 1.0.2.1: updates one entity's timed attribute component in pool_99AB2A8.
constexpr routines::Routine kUpdate{"timed attributes", 0x051D7140,
                                    {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x88,
                                     0x00, 0x00, 0x00, 0xC5, 0x78, 0x29, 0x44, 0x24, 0x70, 0xC5, 0xF8, 0x29, 0x7C, 0x24, 0x60, 0xC5,
                                     0xF8, 0x29, 0x74, 0x24, 0x50, 0x48, 0x89, 0xCE, 0x0F, 0xB6, 0x89, 0xF8, 0x00, 0x00, 0x00, 0xE8}};
// At +0x3E inside kUpdate: vmovss xmm0, [rsi+0xF4]; vaddss xmm0, xmm0, [rip+0x59E7DBE] (sm_fTimeStep @ 0xABBEF4C); vmovss [rsi+0xF4], xmm0.
constexpr uint32_t kStepAddRva = 0x051D717E;
constexpr uint8_t kStepAddBytes[] = {0xC5, 0xFA, 0x10, 0x86, 0xF4, 0x00, 0x00, 0x00, 0xC5, 0xFA, 0x58, 0x05,
                                     0xBE, 0x7D, 0x9E, 0x05, 0xC5, 0xFA, 0x11, 0x86, 0xF4, 0x00, 0x00, 0x00};
constexpr uint32_t kTimeStepRva = 0x0ABBEF4C;
constexpr uint32_t kMaxPlausibleCap = 1u << 20;

using UpdateFn = uint8_t (*)(uintptr_t comp);

uint8_t OnUpdate(uintptr_t comp);
routines::Site g_site(kUpdate, reinterpret_cast<void*>(&OnUpdate), &game_clock::WorldSeconds);
const float* g_time_step = nullptr;
std::atomic<bool> g_faulted{false};
std::atomic<uint64_t> g_ticks{0}, g_compacted{0}, g_dropped{0};

struct PreState {
  bool active = false;
  float before_dt = 0.0f;
  float step_dt = 0.0f;
  uint32_t dropped = 0;
};

// Returns 1 on success, -1 on an access violation.
int PrepareGuarded(uintptr_t comp, const float* time_step, PreState* out) {
  __try {
    const uint8_t flags_f8 = *reinterpret_cast<const uint8_t*>(comp + 0xF8);
    if ((flags_f8 & 1u) == 0) return 1;
    out->active = true;
    out->before_dt = *reinterpret_cast<const float*>(comp + 0xF4);
    out->step_dt = time_step ? *time_step : 0.0f;
    const uint32_t cap = *reinterpret_cast<const uint32_t*>(comp + 0x68);
    const uint32_t count = *reinterpret_cast<const uint32_t*>(comp + 0x6C);
    const uintptr_t data = *reinterpret_cast<const uintptr_t*>(comp + 0x70);
    if (count > 1 && count <= cap && cap <= kMaxPlausibleCap && data >= 0x10000) {
      const uint32_t kept = CompactTimedAttrs(reinterpret_cast<TimedAttrEntry*>(data), count);
      if (kept < count) {
        *reinterpret_cast<uint32_t*>(comp + 0x6C) = kept;
        out->dropped = count - kept;
      }
    }
    return 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}

int FinishGuarded(uintptr_t comp, const PreState& pre) {
  __try {
    if (!pre.active) return 1;
    const float after_dt = *reinterpret_cast<const float*>(comp + 0xF4);
    // The game zeroes [comp+0xF4] at 0x51D721D only after running the millisecond tick; preserve sub-ms remainder so
    // consecutive sub-millisecond export steps still advance timers accurately.
    if (after_dt == 0.0f && pre.step_dt > 0.0f) {
      const float rem = SubMillisecondRemainder(pre.before_dt, pre.step_dt);
      if (rem > 0.0f) *reinterpret_cast<float*>(comp + 0xF4) = rem;
    }
    return 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}

uint8_t OnUpdate(uintptr_t comp) {
  const routines::Passing<UpdateFn> pass(&g_site);
  if (!pass.admitted()) return pass.AtItsAddress()(comp);
  if (!comp || g_faulted.load(std::memory_order_relaxed)) return pass.Original()(comp);
  g_ticks.fetch_add(1, std::memory_order_relaxed);
  PreState pre;
  if (PrepareGuarded(comp, g_time_step, &pre) < 0) {
    g_faulted.store(true, std::memory_order_relaxed);
    return pass.Original()(comp);
  }
  if (pre.dropped > 0) {
    g_compacted.fetch_add(1, std::memory_order_relaxed);
    g_dropped.fetch_add(pre.dropped, std::memory_order_relaxed);
  }
  const uint8_t result = pass.Original()(comp);
  if (FinishGuarded(comp, pre) < 0) g_faulted.store(true, std::memory_order_relaxed);
  return result;
}

bool CheckStepInstruction(uintptr_t base) {
  uint8_t bytes[sizeof kStepAddBytes] = {};
  return base != 0 && kinhook::memory::ReadSafe(base + kStepAddRva, bytes, sizeof bytes) &&
         std::memcmp(bytes, kStepAddBytes, sizeof bytes) == 0;
}

}  // namespace

bool Install() {
  if (g_faulted.load(std::memory_order_relaxed)) return false;
  const uintptr_t base = game_image::Get().base;
  if (!base) return false;
  g_time_step = CheckStepInstruction(base) ? reinterpret_cast<const float*>(base + kTimeStepRva) : nullptr;
  std::string why;
  const int puts = g_site.puts;
  if (!routines::PutIn(&g_site, &why)) {
    log::Line("timed_attrs: hook not installed (%s)", why.c_str());
    return false;
  }
  if (g_site.puts != puts) log::Line("timed_attrs: guarding per-entity timed attributes at game+0x%X", kUpdate.rva);
  return true;
}

bool Remove() { return routines::TakeOut(&g_site); }

Stats Get() {
  Stats s;
  s.in = routines::In(g_site);
  s.faulted = g_faulted.load(std::memory_order_relaxed);
  s.ticks = g_ticks.load(std::memory_order_relaxed);
  s.compacted = g_compacted.load(std::memory_order_relaxed);
  s.dropped = g_dropped.load(std::memory_order_relaxed);
  return s;
}

}  // namespace gta6d::timed_attrs
