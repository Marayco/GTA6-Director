#include "plugin/wheel_fx.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

#include <kinhook/core/memory.hpp>

#include "core/model_key.h"
#include "plugin/damage.h"
#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/wardrobe.h"

namespace gta6d::wheel_fx {
namespace {

using natives::Args;
using natives::Call;

// Verified GTA VI Xbox Series 1.0.2.1 natives:
constexpr uint32_t kCoreAsset = 0xC27BFEA1u;
constexpr uint64_t kHasPtfxLoaded = 0x6EC70A299A448D0Dull;
constexpr uint64_t kRequestPtfx = 0x43F2B1700D4DCAC4ull;
constexpr uint64_t kUsePtfxAsset = 0x3DCB22ED5EF24F80ull;
constexpr uint64_t kStartPtfxLoopedAtCoord = 0x98DF1D7AC33CD18Cull;
constexpr uint64_t kSetPtfxLoopedOffsets = 0x36B017C42C5B56A0ull;
constexpr uint64_t kStopPtfxLooped = 0xF774ECC4DD68F0C5ull;
constexpr uint64_t kSetPtfxLoopedColour = 0x9E39EF33DC678603ull;     // (handle, r, g, b)
constexpr uint64_t kSetPtfxLoopedAlpha = 0xDCB08FAB77879189ull;      // (handle, alpha)
constexpr uint64_t kSetPtfxLoopedEvolution = 0x4F05327FC98B0C76ull;  // (handle, hash, amount)

constexpr uint64_t kStartSyncLosProbe = 0x5CE1AA79C886F927ull;
constexpr uint64_t kGetShapeTestResultMaterial = 0xCB8BC0376085ADD5ull;  // (handle, int* hit, Vec3* end, Vec3* norm, u32* mat, Entity* ent)

constexpr uint64_t kRemoveDecal = 0x10487757FAA18802ull;               // (int decal)
constexpr uint64_t kRemoveDecalsInRange = 0xFD6FD4BF7921A605ull;       // (Vec3 pos, float radius)
constexpr uint64_t kClearPedBloodDamage = 0x5A5BA7E8701DD98Aull;       // (ped) -> clears all zones 0x7FFF
constexpr uint64_t kClearPedEnvDirt = 0xFDF5C2281251A7ECull;           // (ped, zone)
constexpr uint64_t kClearPedMud = 0x778EAF02CB3EEEEBull;               // (ped, zone)
constexpr uint64_t kClearPedWetness = 0xEBD9415696ACCF5Cull;           // (ped) -> clears wetness component +0x374
constexpr uint64_t kSetPedWetnessHeight = 0xF035151831499B64ull;       // (ped, float height) -> writes +0x3A8
constexpr uint64_t kGetPedWetnessRatio = 0xE9FD50E9639E69CCull;        // (ped) -> float
constexpr uint64_t kSetPedSweat = 0x2DA8E55FBB349BB8ull;               // (ped, float sweat) -> Ped Wetness/Sweat ECS #0x22
constexpr uint64_t kSetVehicleDirtLevel = 0x116EA2F58A73CB9Full;       // (veh, float 0..1) -> exact dirt level on forward/backward scrub

// Verified build 1.0.2.1 Ped Wetness/Sweat ECS component #0x22 getter (0x4E726B0).
constexpr uint32_t kPedWetCompRva = 0x04E726B0u;
constexpr uint8_t kPedWetCompSig[12] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00};

std::mutex g_rec_mutex;
bool g_recording = false;
WheelFxLog g_wheel_log;
PedStainLog g_ped_log;
VehicleDirtLog g_dirt_log;
std::map<int, float> g_rec_vehicle_dirt;  // accumulated dirt/mud estimate during recording

struct EmitterKey {
  int item_id = 0;
  uint8_t wheel = 0;
  bool operator<(const EmitterKey& o) const { return item_id != o.item_id ? item_id < o.item_id : wheel < o.wheel; }
};
struct LiveEmitter {
  int handle = 0;
  uint32_t fx_hash = 0;
  float last_slip = -1.0f;
  float last_speed = -1.0f;
  uint8_t last_color[3] = {0, 0, 0};
  bool color_set = false;
  bool touched = false;
};
struct CachedSurfaceProbe {
  float pos[3] = {};
  WheelSurface surface = WheelSurface::Asphalt;
  bool water_wet = false;
  uint64_t tick = 0;
};
std::map<EmitterKey, LiveEmitter> g_emitters;
std::map<int, CachedSurfaceProbe> g_surface_cache;
uint64_t g_wheel_fx_tick = 0;
std::vector<int> g_test_handles;
DecalRewindTracker g_decal_tracker;
std::map<int, PedStainKey> g_last_ped_stains;
std::map<int, VehicleDirtKey> g_last_veh_dirt;

std::atomic<uint64_t> g_decal_rewinds{0};
std::atomic<uint64_t> g_ped_clears{0};
std::atomic<uint64_t> g_legacy_fallbacks{0};
std::atomic<bool> g_ped_comp_faulted{false};

bool PtfxReady() {
  static bool g_core_loaded = false;
  if (g_core_loaded) return true;
  if (Call(kHasPtfxLoaded, Args().U(kCoreAsset)).Bool()) {
    g_core_loaded = true;
    return true;
  }
  Call(kRequestPtfx, Args().U(kCoreAsset));
  return false;
}

void StopHandle(int& handle) {
  if (handle > 0) Call(kStopPtfxLooped, Args().I(handle).B(false));
  handle = 0;
}

void ApplyWheelEvolutions(int handle, float slip, float speed_norm) {
  if (handle <= 0) return;
  static const uint32_t kSpeedHash = Joaat("speed");
  static const uint32_t kEvos[] = {
      Joaat("speed"), Joaat("slip"), Joaat("burnout"), Joaat("friction"), Joaat("intensity"), Joaat("skid"), Joaat("spin"),
  };
  for (uint32_t h : kEvos) {
    Call(kSetPtfxLoopedEvolution, Args().I(handle).U(h).F(h == kSpeedHash ? speed_norm : slip));
  }
}

void DriveEmitter(EmitterKey key, const WheelFxEvent& ev) {
  if (!PtfxReady()) return;
  const char* fx_name = WheelPtfxForSurface(ev.surface, ev.burnout, ev.wet);
  const uint32_t fx_hash = Joaat(fx_name);
  LiveEmitter& em = g_emitters[key];
  if (em.handle > 0 && em.fx_hash != fx_hash) {
    StopHandle(em.handle);
    em.color_set = false;
    em.last_slip = -1.0f;
  }
  const natives::Vec3 game_at = game::ToGame(ev.at);
  const natives::Vec3 rot{0.0f, 0.0f, ev.heading * 57.2957795f};
  if (em.handle <= 0) {
    Call(kUsePtfxAsset, Args().U(kCoreAsset));
    em.handle = std::max(
        0, Call(kStartPtfxLoopedAtCoord, Args().U(fx_hash).V(game_at).V(rot).F(std::clamp(ev.scale, 0.3f, 2.2f))
                                             .I(0).I(0).I(0).I(0).I(0))
               .Int());
    em.fx_hash = fx_hash;
    em.color_set = false;
    em.last_slip = -1.0f;
  } else {
    Call(kSetPtfxLoopedOffsets, Args().I(em.handle).V(game_at).V(rot));
  }
  if (em.handle > 0) {
    if (!em.color_set || em.last_color[0] != ev.color[0] || em.last_color[1] != ev.color[1] || em.last_color[2] != ev.color[2]) {
      Call(kSetPtfxLoopedColour,
           Args().I(em.handle).F(ev.color[0] / 255.0f).F(ev.color[1] / 255.0f).F(ev.color[2] / 255.0f));
      std::memcpy(em.last_color, ev.color, 3);
      em.color_set = true;
    }
    const float speed_norm = std::clamp(ev.scale, 0.2f, 1.5f);
    if (std::fabs(ev.slip - em.last_slip) >= 0.02f || std::fabs(speed_norm - em.last_speed) >= 0.02f) {
      Call(kSetPtfxLoopedAlpha, Args().I(em.handle).F(std::clamp(0.45f + 0.55f * ev.slip, 0.2f, 1.0f)));
      ApplyWheelEvolutions(em.handle, ev.slip, speed_norm);
      em.last_slip = ev.slip;
      em.last_speed = speed_norm;
    }
  }
  em.touched = true;
}

uintptr_t PedWetComponentGuarded(uintptr_t fn, uint32_t ecs) {
  __try {
    return reinterpret_cast<uintptr_t (*)(uint32_t)>(fn)(ecs);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_ped_comp_faulted.store(true, std::memory_order_relaxed);
    return 0;
  }
}

uintptr_t PedWetComponentOf(const natives::Entity& ped) {
  if (g_ped_comp_faulted.load(std::memory_order_relaxed)) return 0;
  const uintptr_t base = game_image::Get().base;
  if (!base) return 0;
  static int sig_ok = 0;
  if (sig_ok == 0) {
    uint8_t probe[12] = {};
    sig_ok = (kinhook::memory::ReadSafe(base + kPedWetCompRva, probe, sizeof probe) &&
              std::memcmp(probe, kPedWetCompSig, sizeof kPedWetCompSig) == 0)
                 ? 1
                 : -1;
  }
  if (sig_ok < 0) return 0;
  const uintptr_t obj = static_cast<uintptr_t>(wardrobe::ObjectOf(ped));
  uint32_t ecs = 0;
  if (!obj || !kinhook::memory::ReadSafe(obj + 0x9C, &ecs, sizeof ecs) || ecs == 0) return 0;
  return PedWetComponentGuarded(base + kPedWetCompRva, ecs);
}

bool WriteWetFieldsGuarded(uintptr_t comp, float wetness, float wet_height) {
  if (comp < 0x10000ull || g_ped_comp_faulted.load(std::memory_order_relaxed)) return false;
  __try {
    *reinterpret_cast<float*>(comp + 0x374) = wetness;
    *reinterpret_cast<float*>(comp + 0x3A8) = wet_height;
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_ped_comp_faulted.store(true, std::memory_order_relaxed);
    return false;
  }
}

void WheelContactEstimate(const float car_pos[3], float heading, uint8_t wheel_idx, float out[3]) {
  // Approximate wheel offset in local vehicle space (FL=0, FR=1, RL=2, RR=3) when bone lookup isn't needed.
  const float side = (wheel_idx % 2 == 0) ? -0.85f : 0.85f;
  const float fore = (wheel_idx < 2) ? 1.35f : -1.35f;
  const float fwd_x = -std::sin(heading);
  const float fwd_z = std::cos(heading);
  const float right_x = std::cos(heading);
  const float right_z = std::sin(heading);
  out[0] = car_pos[0] + right_x * side + fwd_x * fore;
  out[1] = car_pos[1] - 0.15f;
  out[2] = car_pos[2] + right_z * side + fwd_z * fore;
}

}  // namespace

WheelSurface ProbeSurface(const float director_at[3], bool* out_wet, uint32_t* out_hash) {
  if (out_wet) *out_wet = false;
  if (out_hash) *out_hash = 0;
  if (!director_at) return WheelSurface::Asphalt;

  float water_y = 0.0f;
  const bool in_water = game::Water(director_at, director_at[1] + 0.5f, &water_y) && water_y >= director_at[1] - 0.25f;

  const float from_d[3] = {director_at[0], director_at[1] + 0.9f, director_at[2]};
  const float to_d[3] = {director_at[0], director_at[1] - 2.5f, director_at[2]};
  const natives::Vec3 from = game::ToGame(from_d);
  const natives::Vec3 to = game::ToGame(to_d);
  const natives::Result probe = Call(kStartSyncLosProbe, Args().V(from).V(to).I(1).E(natives::Entity{}).I(7));
  uint32_t mat = 0;
  if (probe.ok && probe.Int() > 0) {
    alignas(16) uint64_t hit[2] = {}, end[2] = {}, normal[2] = {}, mat_out[2] = {}, ent[2] = {};
    const natives::Result res = Call(kGetShapeTestResultMaterial, Args()
                                                                      .I(probe.Int())
                                                                      .U(reinterpret_cast<uint64_t>(hit))
                                                                      .U(reinterpret_cast<uint64_t>(end))
                                                                      .U(reinterpret_cast<uint64_t>(normal))
                                                                      .U(reinterpret_cast<uint64_t>(mat_out))
                                                                      .U(reinterpret_cast<uint64_t>(ent)));
    if (res.ok && res.Int() == 2 && (hit[0] & 0xFF) != 0) {
      mat = static_cast<uint32_t>(mat_out[0] & 0xFFFFFFFFu);
    }
  }
  if (out_hash) *out_hash = mat;
  if (out_wet) *out_wet = in_water;
  return ClassifySurfaceMaterial(mat, false, in_water);
}

bool ReadPedStains(const natives::Entity& ped, RecordedPedStainSample* out) {
  if (!out || !ped.valid() || !game::Exists(ped)) return false;
  *out = RecordedPedStainSample{};
  const natives::Result ratio = Call(kGetPedWetnessRatio, Args().E(ped));
  if (ratio.ok && std::isfinite(ratio.Float())) out->sweat = std::clamp(ratio.Float(), 0.0f, 1.0f);
  const uintptr_t comp = PedWetComponentOf(ped);
  if (comp >= 0x10000ull) {
    float w = 0.0f, wh = 0.0f;
    if (kinhook::memory::ReadSafe(comp + 0x374, &w, sizeof w) && std::isfinite(w)) out->wetness = std::clamp(w, 0.0f, 1.0f);
    if (kinhook::memory::ReadSafe(comp + 0x3A8, &wh, sizeof wh) && std::isfinite(wh)) out->wet_height = std::clamp(wh, -1.0f, 2.5f);
  }
  return true;
}

void ApplyPedStains(int item_id, const natives::Entity& ped, const PedStainKey& want) {
  if (!ped.valid() || !game::Exists(ped)) return;
  auto it = g_last_ped_stains.find(item_id);
  const bool needs_clear = it != g_last_ped_stains.end() && PedStainsNeedClear(it->second, want);
  if (!needs_clear && it != g_last_ped_stains.end() &&
      std::fabs(it->second.wetness - want.wetness) < 0.005f &&
      std::fabs(it->second.wet_height - want.wet_height) < 0.005f &&
      std::fabs(it->second.sweat - want.sweat) < 0.005f &&
      std::fabs(it->second.blood - want.blood) < 0.005f &&
      std::fabs(it->second.dirt - want.dirt) < 0.005f &&
      it->second.zone_mask == want.zone_mask) {
    return;
  }
  if (needs_clear) {
    Call(kClearPedBloodDamage, Args().E(ped));
    for (int z = 0; z < 6; ++z) {
      Call(kClearPedEnvDirt, Args().E(ped).I(z));
      Call(kClearPedMud, Args().E(ped).I(z));
    }
    Call(kClearPedWetness, Args().E(ped));
    g_ped_clears.fetch_add(1, std::memory_order_relaxed);
  }
  if (want.wet_height > 0.01f || want.wetness > 0.01f) {
    Call(kSetPedWetnessHeight, Args().E(ped).F(want.wet_height));
    if (const uintptr_t comp = PedWetComponentOf(ped)) {
      WriteWetFieldsGuarded(comp, want.wetness, want.wet_height);
    }
  } else if (it != g_last_ped_stains.end() && (it->second.wetness > 0.01f || it->second.wet_height > 0.01f)) {
    Call(kClearPedWetness, Args().E(ped));
  }
  if (it == g_last_ped_stains.end() || std::fabs(it->second.sweat - want.sweat) >= 0.005f || needs_clear) {
    Call(kSetPedSweat, Args().E(ped).F(std::clamp(want.sweat, 0.0f, 1.0f)));
  }
  g_last_ped_stains[item_id] = want;
}

WheelSurface CachedProbeSurface(int item_id, const float pos[3], bool* water_wet) {
  auto& c = g_surface_cache[item_id];
  const float dx = pos[0] - c.pos[0], dy = pos[1] - c.pos[1], dz = pos[2] - c.pos[2];
  if (c.tick != 0 && g_wheel_fx_tick - c.tick < 6u && dx * dx + dy * dy + dz * dz < 4.0f) {
    if (water_wet) *water_wet = c.water_wet;
    return c.surface;
  }
  bool ww = false;
  c.surface = ProbeSurface(pos, &ww, nullptr);
  c.water_wet = ww;
  std::memcpy(c.pos, pos, sizeof c.pos);
  c.tick = g_wheel_fx_tick;
  if (water_wet) *water_wet = ww;
  return c.surface;
}

void BeginRecording() {
  std::lock_guard<std::mutex> lock(g_rec_mutex);
  g_wheel_log.Clear();
  g_ped_log.Clear();
  g_dirt_log.Clear();
  g_rec_vehicle_dirt.clear();
  g_recording = true;
}

void TickVehicleRecording(double seconds, int vehicle_key, const natives::Entity& car, const float place[3],
                          const float heading_rad, const WheelSample& wheels, bool burnout, float world_wetness) {
  if (!car.valid() || !place) return;
  {
    std::lock_guard<std::mutex> lock(g_rec_mutex);
    if (!g_recording) return;
  }
  float vel[3] = {};
  game::Velocity(car, vel);
  bool water_wet = false;
  WheelSurface surface = ProbeSurface(place, &water_wet, nullptr);
  const bool wet = water_wet || world_wetness > 0.25f;
  if (wet && surface == WheelSurface::Asphalt) surface = WheelSurface::Wet;

  // Estimate off-road dirt/mud accumulation for the vehicle dirt track.
  const float speed = std::hypot(vel[0], vel[2]);
  if (speed > 1.5f && (surface == WheelSurface::Dirt || surface == WheelSurface::Sand || surface == WheelSurface::Grass)) {
    std::lock_guard<std::mutex> lock(g_rec_mutex);
    if (g_recording) {
      float& d = g_rec_vehicle_dirt[vehicle_key];
      d = std::min(15.0f, d + 0.04f * std::min(speed, 20.0f) * (wet ? 1.8f : 1.0f));
      g_dirt_log.Look(vehicle_key, {seconds, d, wet ? std::min(1.0f, d / 10.0f) : 0.0f, 0.0f});
    }
  }

  for (uint8_t w = 0; w < 4; ++w) {
    const float omega = wheels.valid ? wheels.omega[w] : (burnout && w >= 2 ? 42.0f : speed / 0.35f);
    const DerivedWheelSlip slip = DeriveWheelSlip(vel, heading_rad, 0.35f, omega, burnout && w >= 2, surface, wet);
    if (!slip.active) continue;
    RecordedWheelFxEvent ev;
    ev.seconds = seconds;
    ev.wheel = w;
    ev.surface = surface;
    WheelContactEstimate(place, heading_rad, w, ev.at);
    ev.heading = heading_rad;
    ev.slip = slip.combined_slip;
    ev.scale = slip.ptfx_scale;
    ev.skid_width = 0.28f;
    ev.skid_alpha = slip.skid_alpha;
    DefaultWheelColor(surface, wet, ev.color);
    ev.burnout = slip.burnout;
    ev.wet = wet;
    std::lock_guard<std::mutex> lock(g_rec_mutex);
    if (g_recording) g_wheel_log.Add(vehicle_key, ev);
  }
}

void TickPedRecording(double seconds, int ped_key, const natives::Entity& ped) {
  {
    std::lock_guard<std::mutex> lock(g_rec_mutex);
    if (!g_recording) return;
  }
  RecordedPedStainSample s;
  if (!ReadPedStains(ped, &s)) return;
  s.seconds = seconds;
  std::lock_guard<std::mutex> lock(g_rec_mutex);
  if (g_recording) g_ped_log.Look(ped_key, s);
}

void PruneBefore(double cutoff_s) {
  std::lock_guard<std::mutex> lock(g_rec_mutex);
  if (!g_recording) return;
  g_wheel_log.PruneBefore(cutoff_s);
  g_ped_log.PruneBefore(cutoff_s);
  g_dirt_log.PruneBefore(cutoff_s);
}

void SnapshotRecording(double from_s, std::vector<RecordedWheelFx>* fx_out, std::vector<RecordedPedStains>* ped_out,
                       std::vector<RecordedVehicleDirt>* dirt_out) {
  std::lock_guard<std::mutex> lock(g_rec_mutex);
  if (!g_recording) return;
  if (fx_out) {
    WheelFxLog copy = g_wheel_log;
    copy.PruneBefore(from_s);
    *fx_out = copy.Kept();
  }
  if (ped_out) {
    PedStainLog copy = g_ped_log;
    copy.PruneBefore(from_s);
    *ped_out = copy.Kept();
  }
  if (dirt_out) {
    VehicleDirtLog copy = g_dirt_log;
    copy.PruneBefore(from_s);
    *dirt_out = copy.Kept();
  }
}

void EndRecording(std::vector<RecordedWheelFx>* fx_out, std::vector<RecordedPedStains>* ped_out,
                  std::vector<RecordedVehicleDirt>* dirt_out) {
  std::lock_guard<std::mutex> lock(g_rec_mutex);
  g_recording = false;
  if (fx_out) *fx_out = g_wheel_log.Kept();
  if (ped_out) *ped_out = g_ped_log.Kept();
  if (dirt_out) *dirt_out = g_dirt_log.Kept();
  if (g_wheel_log.count() > 0) {
    log::Line("wheel_fx: captured %zu wheel particle/skid events", g_wheel_log.count());
  }
  g_wheel_log.Clear();
  g_ped_log.Clear();
  g_dirt_log.Clear();
  g_rec_vehicle_dirt.clear();
}

void Keep(const Shot& shot, double frame, float world_wetness, const std::vector<LiveVehicleRef>& live_vehicles,
          const std::vector<LiveActorRef>& live_actors) {
  // 1. Backward-scrub decal removal: clean stale decals placed after the new playhead.
  std::vector<int> rm_handles;
  std::vector<ClearZone> zones;
  if (g_decal_tracker.Step(frame, &rm_handles, &zones)) {
    for (int h : rm_handles) Call(kRemoveDecal, Args().I(h));
    for (const ClearZone& z : zones) Call(kRemoveDecalsInRange, Args().V(game::ToGame(z.at)).F(z.radius));
    g_decal_rewinds.fetch_add(1, std::memory_order_relaxed);
  }

  for (auto& [k, em] : g_emitters) em.touched = false;

  // 2. Replay recorded wheel FX events (and track skid-mark zones for rewind cleanup).
  std::vector<int> covered_vehicles;
  for (const WorldWheelFx& track : shot.wheel_fx) {
    if (!HasWheelFx(shot, track)) continue;
    covered_vehicles.push_back(track.item);
    const std::vector<WheelFxEvent> active = WheelFxActiveAt(track, frame, 4.0);
    for (const WheelFxEvent& ev : active) {
      DriveEmitter({track.item, ev.wheel}, ev);
      if (ev.skid_alpha > 0.15f) {
        const uint64_t stamp_key = (static_cast<uint64_t>(track.item) << 32) | (static_cast<uint64_t>(ev.wheel) << 24) |
                                   static_cast<uint64_t>(ev.frame & 0xFFFFFF);
        DecalStamp stamp;
        stamp.frame = static_cast<double>(ev.frame);
        stamp.key = stamp_key;
        std::memcpy(stamp.at, ev.at, sizeof stamp.at);
        stamp.radius = std::max(1.2f, ev.skid_width * 4.0f);
        g_decal_tracker.RecordStamp(stamp);
      }
    }
  }

  // 3. Backward-compatible fallback for older recordings without explicit wheel_fx:
  //    Check wheel slip BEFORE issuing synchronous world raycasts, and cache surface probes (OPT-03).
  ++g_wheel_fx_tick;
  for (const LiveVehicleRef& lv : live_vehicles) {
    if (std::find(covered_vehicles.begin(), covered_vehicles.end(), lv.item_id) != covered_vehicles.end()) continue;
    if (!lv.entity.valid() || !game::Exists(lv.entity)) continue;
    const float speed = std::hypot(lv.vel[0], lv.vel[2]);
    if (!lv.burnout && speed < 4.5f && !lv.wheels.valid) continue;
    // Fast pre-check on dry asphalt to see if any rear wheel has slip or if weather is wet before raycasting.
    bool maybe_active = lv.burnout || world_wetness > 0.25f;
    if (!maybe_active) {
      for (uint8_t w = 2; w < 4; ++w) {
        const float omega = lv.wheels.valid ? lv.wheels.omega[w] : speed / 0.35f;
        if (DeriveWheelSlip(lv.vel, lv.heading, 0.35f, omega, false, WheelSurface::Dirt, false).active) {
          maybe_active = true;
          break;
        }
      }
    }
    if (!maybe_active) continue;
    bool water_wet = false;
    WheelSurface surface = CachedProbeSurface(lv.item_id, lv.pos, &water_wet);
    const bool wet = water_wet || world_wetness > 0.25f;
    if (wet && surface == WheelSurface::Asphalt) surface = WheelSurface::Wet;
    // On dry asphalt at stock settings, let GTA VI's native burnout smoke handle plain burnouts
    // unless off-road (dirt/sand/grass/wet) or drifting!
    for (uint8_t w = 2; w < 4; ++w) {
      const float omega = lv.wheels.valid ? lv.wheels.omega[w] : (lv.burnout ? 42.0f : speed / 0.35f);
      const DerivedWheelSlip slip = DeriveWheelSlip(lv.vel, lv.heading, 0.35f, omega, lv.burnout, surface, wet);
      if (!slip.active) continue;
      if (surface == WheelSurface::Asphalt && !wet && lv.burnout && slip.lateral_slip < 0.25f) continue;
      WheelFxEvent ev;
      ev.frame = static_cast<int>(std::llround(frame));
      ev.wheel = w;
      ev.surface = surface;
      WheelContactEstimate(lv.pos, lv.heading, w, ev.at);
      ev.heading = lv.heading;
      ev.slip = slip.combined_slip;
      ev.scale = slip.ptfx_scale;
      ev.skid_alpha = slip.skid_alpha;
      DefaultWheelColor(surface, wet, ev.color);
      ev.burnout = slip.burnout;
      ev.wet = wet;
      DriveEmitter({lv.item_id, w}, ev);
      g_legacy_fallbacks.fetch_add(1, std::memory_order_relaxed);
    }
  }

  for (auto it = g_emitters.begin(); it != g_emitters.end();) {
    if (!it->second.touched) {
      StopHandle(it->second.handle);
      it = g_emitters.erase(it);
    } else {
      ++it;
    }
  }

  // 4. Replay recorded ped stains (wetness, wet height, sweat, blood, mud/dirt) with rewind clearing.
  for (const WorldPedStains& track : shot.ped_stains) {
    if (!HasPedStains(shot, track)) continue;
    const PedStainKey want = PedStainsAt(track, frame);
    for (const LiveActorRef& a : live_actors) {
      if (a.item_id == track.item || (track.item == 0 && a.item_id == track.by)) {
        ApplyPedStains(a.item_id, a.ped, want);
        break;
      }
    }
  }

  // 5. Replay recorded vehicle dirt/blood state (restoring exact dirt level on forward/backward scrub and washing decals on rewind).
  for (const WorldVehicleDirt& track : shot.vehicle_dirt) {
    if (!HasVehicleDirt(shot, track)) continue;
    const VehicleDirtKey want = VehicleDirtAt(track, frame);
    for (const LiveVehicleRef& v : live_vehicles) {
      if (v.item_id != track.item) continue;
      if (!v.entity.valid() || !game::Exists(v.entity)) break;
      auto it = g_last_veh_dirt.find(v.item_id);
      const bool washed = it != g_last_veh_dirt.end() && VehicleDirtNeedsWash(it->second, want);
      if (washed) damage::Wash(v.entity);
      if (it == g_last_veh_dirt.end() || washed || std::fabs(it->second.dirt - want.dirt) >= 0.05f) {
        Call(kSetVehicleDirtLevel, Args().E(v.entity).F(std::clamp(want.dirt / 15.0f, 0.0f, 1.0f)));
      }
      g_last_veh_dirt[v.item_id] = want;
      break;
    }
  }
}

void GiveBack() {
  for (auto& [k, em] : g_emitters) StopHandle(em.handle);
  g_emitters.clear();
  ClearTestEffects();
  g_decal_tracker.Clear();
  g_last_ped_stains.clear();
  g_last_veh_dirt.clear();
}

bool TestSurfaceEffect(WheelSurface surface, const float director_at[3], bool wet, std::string* info) {
  if (!director_at) return false;
  if (!PtfxReady()) {
    if (info) *info = "core PTFX loading, retry";
    return false;
  }
  const char* fx_name = WheelPtfxForSurface(surface, surface == WheelSurface::Asphalt && !wet, wet);
  uint8_t rgb[3] = {};
  DefaultWheelColor(surface, wet, rgb);
  Call(kUsePtfxAsset, Args().U(kCoreAsset));
  const int handle = std::max(
      0, Call(kStartPtfxLoopedAtCoord, Args().U(Joaat(fx_name)).V(game::ToGame(director_at)).V({}).F(1.15f)
                                           .I(0).I(0).I(0).I(0).I(0))
             .Int());
  if (handle > 0) {
    Call(kSetPtfxLoopedColour, Args().I(handle).F(rgb[0] / 255.0f).F(rgb[1] / 255.0f).F(rgb[2] / 255.0f));
    ApplyWheelEvolutions(handle, 1.0f, 1.0f);
    g_test_handles.push_back(handle);
  }
  if (info) {
    char buf[160];
    std::snprintf(buf, sizeof buf, "surface=%s fx=%s handle=%d rgb=(%u,%u,%u)", WheelSurfaceName(surface), fx_name,
                  handle, rgb[0], rgb[1], rgb[2]);
    *info = buf;
  }
  return handle > 0;
}

void ClearTestEffects() {
  for (int h : g_test_handles) StopHandle(h);
  g_test_handles.clear();
}

State Get() {
  State s;
  {
    std::lock_guard<std::mutex> lock(g_rec_mutex);
    s.recording = g_recording;
    s.rec_wheel_events = g_wheel_log.count();
  }
  s.active_emitters = g_emitters.size() + g_test_handles.size();
  s.active_decals = g_decal_tracker.active_count();
  s.decal_rewinds = g_decal_rewinds.load(std::memory_order_relaxed);
  s.ped_clears = g_ped_clears.load(std::memory_order_relaxed);
  s.legacy_fallbacks = g_legacy_fallbacks.load(std::memory_order_relaxed);
  return s;
}

}  // namespace gta6d::wheel_fx
