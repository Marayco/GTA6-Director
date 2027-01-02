#include "plugin/gunshot_audio.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <string>

#include "plugin/game_clock.h"
#include "plugin/log.h"
#include "plugin/routines.h"

namespace gta6d::gunshot_audio {
namespace {

// Verified GTA VI Xbox Series 1.0.2.1 RVA and 48-byte prologue of audWeapon_FillEventFlags:
//   uint64_t __fastcall audWeapon_FillEventFlags(uint8_t* evt, void* a2, void* a3, void* a4)
// Uses rcx, rdx, r8 only (zero stack args). Fills 32-bit event flags at evt + 0xA0.
constexpr routines::Routine kFillEventFlags{
    "weapon audio event flags",
    0x010AAC60u,
    {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x50, 0x48, 0x89, 0xD7, 0x48, 0x89, 0xCE,
     0xC7, 0x81, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x4D, 0x85, 0xC0, 0x0F, 0x84, 0xFC,
     0x01, 0x00, 0x00, 0x4C, 0x89, 0xC1, 0x4C, 0x89, 0xC3, 0xE8, 0x42, 0xD1, 0x9C, 0xFF, 0x84, 0xC0}};

// Within 35 m of the Director camera, promote non-suppressed real-weapon shots to hero close acoustics.
// Shots beyond 35 m retain natural distant NPC acoustics and low-pass rolloff.
constexpr float kCloseGunshotRadiusSq = 35.0f * 35.0f;

using FillEventFlagsFn = uint64_t (*)(uint8_t* evt, void* a2, void* a3, void* a4);

uint64_t OnFillEventFlags(uint8_t* evt, void* a2, void* a3, void* a4);
routines::Site g_site(kFillEventFlags, reinterpret_cast<void*>(&OnFillEventFlags), &game_clock::WorldSeconds);

std::atomic<bool> g_cam_active{false};
std::atomic<float> g_cam_x{0.0f};
std::atomic<float> g_cam_y{0.0f};
std::atomic<float> g_cam_z{0.0f};
std::atomic<bool> g_faulted{false};
std::atomic<uint64_t> g_promoted{0};

void PromoteIfCloseGuarded(uint8_t* evt) {
  __try {
    const uint32_t flags = *reinterpret_cast<const uint32_t*>(evt + 0xA0);
    const uint32_t weap_handle = *reinterpret_cast<const uint32_t*>(evt + 0x30);
    const uint8_t temp_flag = evt[0xEB];
    // CRITICAL SAFETY GUARD:
    // Only set bit 0 on real-weapon non-suppressed events! BuildGunshotSoundInit (0x140C4D0)
    // dereferences weapon audio entity state via evt+0x30 when (flags & 1) != 0, which would
    // NULL-deref on detached/single-bullet temp events (temp_flag != 0 || weap_handle == 0x1FFFF).
    // Leave suppressed (0x20) untouched (already sounds crisp) and keep bit 7 (0x80) clear so
    // 3D spatialization stays positioned on the weapon in world space.
    if ((flags & 0x20u) != 0 || (flags & 0x80u) != 0 || (flags & 1u) != 0) return;
    if (temp_flag != 0 || weap_handle == 0 || weap_handle == 0x1FFFFu) return;

    float shot[3];
    std::memcpy(shot, evt, sizeof shot);
    if (!std::isfinite(shot[0]) || !std::isfinite(shot[1]) || !std::isfinite(shot[2])) return;

    const float dx = shot[0] - g_cam_x.load(std::memory_order_relaxed);
    const float dy = shot[1] - g_cam_y.load(std::memory_order_relaxed);
    const float dz = shot[2] - g_cam_z.load(std::memory_order_relaxed);
    if (dx * dx + dy * dy + dz * dz <= kCloseGunshotRadiusSq) {
      *reinterpret_cast<uint32_t*>(evt + 0xA0) = flags | 1u;
      g_promoted.fetch_add(1, std::memory_order_relaxed);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_faulted.store(true, std::memory_order_release);
  }
}

uint64_t OnFillEventFlags(uint8_t* evt, void* a2, void* a3, void* a4) {
  routines::Passing<FillEventFlagsFn> pass(&g_site);
  if (!pass.admitted()) {
    const FillEventFlagsFn fallback = pass.AtItsAddress();
    return fallback ? fallback(evt, a2, a3, a4) : 0;
  }
  const uint64_t ret = pass.Original()(evt, a2, a3, a4);
  if (evt && g_cam_active.load(std::memory_order_acquire) && !g_faulted.load(std::memory_order_relaxed)) {
    PromoteIfCloseGuarded(evt);
  }
  return ret;
}

}  // namespace

bool Install() {
  std::string why;
  if (!routines::PutIn(&g_site, &why)) {
    log::Line("gunshot audio: hook not installed: %s", why.c_str());
    return false;
  }
  log::Line("gunshot audio: hooked audWeapon_FillEventFlags (0x10AAC60) for close non-suppressed Director acoustics");
  return true;
}

bool Remove() {
  g_cam_active.store(false, std::memory_order_release);
  return routines::TakeOut(&g_site);
}

void SetCamera(bool active, float game_x, float game_y, float game_z) {
  if (active && std::isfinite(game_x) && std::isfinite(game_y) && std::isfinite(game_z)) {
    g_cam_x.store(game_x, std::memory_order_relaxed);
    g_cam_y.store(game_y, std::memory_order_relaxed);
    g_cam_z.store(game_z, std::memory_order_relaxed);
    g_cam_active.store(true, std::memory_order_release);
  } else {
    g_cam_active.store(false, std::memory_order_release);
  }
}

uint64_t PromotedCount() { return g_promoted.load(std::memory_order_relaxed); }

}  // namespace gta6d::gunshot_audio
