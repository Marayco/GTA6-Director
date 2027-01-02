#include "plugin/wind.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

#include <kinhook/core/memory.hpp>

#include "plugin/game_clock.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/routines.h"

namespace gta6d::wind {
namespace {

// GTA VI Xbox Series 1.0.2.1 verified offsets:
//   game+0x09E44F08 -> rage::phWind* singleton pointer
//   game+0x00B0D940 -> rage::phWind::UpdateGrid(phWind* this, float dt)
//                      called at the end of phWind::Update (game+0x00B0CF90) right after
//                      UpdateBaseVelocity, UpdateGust, UpdateTurbulence, UpdateFieldPos,
//                      UpdateSmoothedVelocity, and UpdateDisturbances.
constexpr uint32_t kPhWindPtrRva = 0x09E44F08u;

constexpr routines::Routine kUpdateGrid{
    "wind update grid",
    0x00B0D940u,
    {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x40, 0x01,
     0x00, 0x00, 0xC5, 0x78, 0x29, 0xBC, 0x24, 0x30, 0x01, 0x00, 0x00, 0xC5, 0x78, 0x29, 0xB4, 0x24}};

// Verified offsets inside rage::phWind:
constexpr size_t kOffTime = 0x008;        // float m_time
constexpr size_t kOffTimeVec = 0x010;     // float[4] m_timeVec (broadcast of m_time)
constexpr size_t kOffBaseDir = 0x080;     // float[3] m_baseDirection (unit vec)
constexpr size_t kOffStrength = 0x0A0;    // float[4] m_globalStrength (broadcast)
constexpr size_t kOffBaseSpeed = 0x0B0;   // float m_baseSpeed (m/s)
constexpr size_t kOffAirBase = 0x170;     // float[3] m_airBaseVelocity
constexpr size_t kOffAirGust = 0x180;     // float[3] m_airGustVelocity
constexpr size_t kOffAirSmooth = 0x190;   // float[3] m_airSmoothedVelocity
constexpr size_t kOffAirField = 0x1A0;    // float[3] m_airFieldPos (wrapped mod 12600.0f)
constexpr size_t kOffGustWave = 0x1F0;    // float[4] gust wave timer / strength / phase / envelope

using UpdateGridFn = void (*)(uintptr_t ph_wind, float dt);

void OnUpdateGrid(uintptr_t ph_wind, float dt);
routines::Site g_site(kUpdateGrid, reinterpret_cast<void*>(&OnUpdateGrid), &game_clock::WorldSeconds);

std::atomic<uintptr_t> g_game_base{0};
std::atomic<bool> g_faulted{false};
std::atomic<uint64_t> g_writes{0};

// Lock-free double-buffered state read by OnUpdateGrid without blocking game threads.
std::mutex g_mutex;
std::atomic<bool> g_override_on{false};
std::atomic<bool> g_restore_pending{false};
std::atomic<uint32_t> g_seq{0};
WindNow g_wanted{};
WindNow g_original{};
bool g_has_original = false;

bool PlausiblePtr(uintptr_t p) { return p >= 0x10000ull && p < 0x0000800000000000ull && (p & 0xFu) == 0; }

bool ReadPhWindPtrGuarded(uintptr_t base, uintptr_t* out) {
  __try {
    const uintptr_t ptr = *reinterpret_cast<const uintptr_t*>(base + kPhWindPtrRva);
    if (!PlausiblePtr(ptr)) return false;
    *out = ptr;
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

bool ReadFieldsGuarded(uintptr_t pw, WindNow* out) {
  __try {
    WindNow w;
    w.time = *reinterpret_cast<const float*>(pw + kOffTime);
    w.speed = *reinterpret_cast<const float*>(pw + kOffBaseSpeed);
    w.strength = *reinterpret_cast<const float*>(pw + kOffStrength);
    std::memcpy(w.base_dir, reinterpret_cast<const void*>(pw + kOffBaseDir), 12);
    std::memcpy(w.base_vel, reinterpret_cast<const void*>(pw + kOffAirBase), 12);
    std::memcpy(w.gust_vel, reinterpret_cast<const void*>(pw + kOffAirGust), 12);
    std::memcpy(w.smooth_vel, reinterpret_cast<const void*>(pw + kOffAirSmooth), 12);
    std::memcpy(w.field_pos, reinterpret_cast<const void*>(pw + kOffAirField), 12);
    std::memcpy(w.gust_wave, reinterpret_cast<const void*>(pw + kOffGustWave), 16);
    if (!std::isfinite(w.time) || !std::isfinite(w.speed) || !std::isfinite(w.strength)) return false;
    for (int i = 0; i < 3; ++i) {
      if (!std::isfinite(w.base_dir[i]) || !std::isfinite(w.base_vel[i]) || !std::isfinite(w.gust_vel[i]) ||
          !std::isfinite(w.smooth_vel[i]) || !std::isfinite(w.field_pos[i])) {
        return false;
      }
    }
    for (int i = 0; i < 4; ++i) {
      if (!std::isfinite(w.gust_wave[i])) return false;
    }
    w.valid = true;
    *out = w;
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

bool WriteFieldsGuarded(uintptr_t pw, const WindNow& w) {
  __try {
    *reinterpret_cast<float*>(pw + kOffTime) = w.time;
    const float tvec[4] = {w.time, w.time, w.time, w.time};
    std::memcpy(reinterpret_cast<void*>(pw + kOffTimeVec), tvec, 16);
    const float dir4[4] = {w.base_dir[0], w.base_dir[1], w.base_dir[2], w.base_dir[0]};
    std::memcpy(reinterpret_cast<void*>(pw + kOffBaseDir), dir4, 16);
    const float str4[4] = {w.strength, w.strength, w.strength, w.strength};
    std::memcpy(reinterpret_cast<void*>(pw + kOffStrength), str4, 16);
    *reinterpret_cast<float*>(pw + kOffBaseSpeed) = w.speed;
    const float base4[4] = {w.base_vel[0], w.base_vel[1], w.base_vel[2], w.base_vel[0]};
    std::memcpy(reinterpret_cast<void*>(pw + kOffAirBase), base4, 16);
    const float gust4[4] = {w.gust_vel[0], w.gust_vel[1], w.gust_vel[2], 0.0f};
    std::memcpy(reinterpret_cast<void*>(pw + kOffAirGust), gust4, 16);
    const float sm4[4] = {w.smooth_vel[0], w.smooth_vel[1], w.smooth_vel[2], w.base_vel[0]};
    std::memcpy(reinterpret_cast<void*>(pw + kOffAirSmooth), sm4, 16);
    // Preserve w component of field_pos (fourth float) while writing exact xyz moving gust field position.
    std::memcpy(reinterpret_cast<void*>(pw + kOffAirField), w.field_pos, 12);
    std::memcpy(reinterpret_cast<void*>(pw + kOffGustWave), w.gust_wave, 16);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

bool LoadWantedLockFree(WindNow* out) {
  for (int tries = 0; tries < 4; ++tries) {
    const uint32_t s0 = g_seq.load(std::memory_order_acquire);
    if (s0 & 1u) continue;
    const WindNow copy = g_wanted;
    std::atomic_thread_fence(std::memory_order_acquire);
    if (g_seq.load(std::memory_order_relaxed) == s0) {
      *out = copy;
      return copy.valid;
    }
  }
  return false;
}

void OnUpdateGrid(uintptr_t ph_wind, float dt) {
  routines::Passing<UpdateGridFn> pass(&g_site);
  if (!pass.admitted()) {
    pass.AtItsAddress()(ph_wind, dt);
    return;
  }
  if (!g_faulted.load(std::memory_order_relaxed) && PlausiblePtr(ph_wind)) {
    if (g_override_on.load(std::memory_order_acquire)) {
      WindNow w;
      if (LoadWantedLockFree(&w)) {
        if (WriteFieldsGuarded(ph_wind, w)) {
          g_writes.fetch_add(1, std::memory_order_relaxed);
        } else {
          g_faulted.store(true, std::memory_order_relaxed);
        }
      }
    } else if (g_restore_pending.exchange(false, std::memory_order_acq_rel)) {
      WindNow orig;
      {
        std::lock_guard<std::mutex> lock(g_mutex);
        orig = g_original;
      }
      if (orig.valid && !WriteFieldsGuarded(ph_wind, orig)) {
        g_faulted.store(true, std::memory_order_relaxed);
      }
    }
  }
  pass.Original()(ph_wind, dt);
}

uintptr_t LivePhWind() {
  uintptr_t base = g_game_base.load(std::memory_order_acquire);
  if (base == 0) {
    game_image::Image image;
    if (!game_image::Find(&image)) return 0;
    base = image.base;
    g_game_base.store(base, std::memory_order_release);
  }
  uintptr_t pw = 0;
  return ReadPhWindPtrGuarded(base, &pw) ? pw : 0;
}

}  // namespace

bool Install() {
  game_image::Image image;
  if (!game_image::Find(&image)) return false;
  g_game_base.store(image.base, std::memory_order_release);
  g_faulted.store(false, std::memory_order_relaxed);
  std::string err;
  if (!routines::PutIn(&g_site, &err)) {
    log::Line("wind: phWind::UpdateGrid hook not installed (%s); read-only wind capture remains active", err.c_str());
    return false;
  }
  WindNow live;
  const bool ok = ReadNow(&live);
  log::Line("wind: hooked phWind::UpdateGrid; live world wind: %s", ok ? WindText(live).c_str() : "unreadable");
  return true;
}

bool Remove() {
  Restore();
  return routines::TakeOut(&g_site);
}

bool ReadNow(WindNow* out) {
  if (!out) return false;
  *out = {};
  if (g_faulted.load(std::memory_order_relaxed)) return false;
  const uintptr_t pw = LivePhWind();
  if (!pw) return false;
  return ReadFieldsGuarded(pw, out);
}

bool Apply(const WindNow& wanted) {
  if (!wanted.valid || g_faulted.load(std::memory_order_relaxed)) return false;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_has_original) {
      WindNow live;
      if (ReadNow(&live)) {
        g_original = live;
        g_has_original = true;
      }
    }
    const uint32_t s = g_seq.load(std::memory_order_relaxed);
    g_seq.store(s + 1, std::memory_order_release);
    g_wanted = wanted;
    g_seq.store(s + 2, std::memory_order_release);
    g_restore_pending.store(false, std::memory_order_release);
    g_override_on.store(true, std::memory_order_release);
  }
  // Write immediately so paused, scrubbed, or export sub-frames see the exact wind without waiting for next tick.
  if (const uintptr_t pw = LivePhWind()) {
    if (WriteFieldsGuarded(pw, wanted)) {
      g_writes.fetch_add(1, std::memory_order_relaxed);
      return true;
    }
    g_faulted.store(true, std::memory_order_relaxed);
    return false;
  }
  return true;
}

void Restore() {
  WindNow orig;
  bool had = false;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_override_on.store(false, std::memory_order_release);
    if (g_has_original) {
      orig = g_original;
      had = true;
      g_has_original = false;
      g_restore_pending.store(true, std::memory_order_release);
    }
  }
  if (had && orig.valid && !g_faulted.load(std::memory_order_relaxed)) {
    if (const uintptr_t pw = LivePhWind()) {
      WriteFieldsGuarded(pw, orig);
      g_restore_pending.store(false, std::memory_order_release);
    }
  }
}

State Get() {
  State s;
  s.hooked = routines::In(g_site);
  s.active = g_override_on.load(std::memory_order_acquire);
  s.writes = g_writes.load(std::memory_order_relaxed);
  ReadNow(&s.live);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    s.has_original = g_has_original;
    s.applied = g_wanted;
    s.original = g_original;
  }
  return s;
}

}  // namespace gta6d::wind
