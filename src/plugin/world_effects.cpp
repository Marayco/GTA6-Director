#include "plugin/world_effects.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/model_key.h"
#include "plugin/bones.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/natives.h"

namespace gta6d::world_effects {
namespace {

using natives::Args;
using natives::Call;

// --- Verified GTA VI Xbox Series 1.0.2.1 PTFX, Fire, Explosion & Lightning Natives ---
constexpr uint32_t kCoreAsset = 0xC27BFEA1u;  // Joaat("core") - covers all 11 always-resident core dicts

// PTFX asset streaming & single-use latch
constexpr uint64_t kRequestNamedPtfxAsset = 0x43F2B1700D4DCAC4ull;     // (u32 assetHash)
constexpr uint64_t kHasNamedPtfxAssetLoaded = 0x6EC70A299A448D0Dull;   // (u32 assetHash) -> bool
constexpr uint64_t kRemoveNamedPtfxAsset = 0x61E37E5D0DF7997Dull;      // (u32 assetHash)
constexpr uint64_t kUsePtfxAsset = 0x3DCB22ED5EF24F80ull;              // (u32 assetHash) - cleared after every START!

// PTFX looped starters (11 / 13 / 14 cells; ON_ENTITY_BONE puts boneIndex at cell 3 BEFORE offset & rot!)
constexpr uint64_t kStartPtfxLoopedAtCoord = 0x98DF1D7AC33CD18Cull;       // (u32 fx, Vec3 pos, Vec3 rot, f scale, b x, b y, b z, i 0, u32 flags) -> int
constexpr uint64_t kStartPtfxLoopedOnEntity = 0x5841BD5608DDAE5Full;      // (u32 fx, Ent, Vec3 off, Vec3 rot, f scale, b x, b y, b z, i 0, u32 flags) -> int
constexpr uint64_t kStartPtfxLoopedOnEntityBone = 0x4F8D9BFB6F7973B3ull;  // (u32 fx, Ent, i bone, Vec3 off, Vec3 rot, f scale, b x, b y, b z, i 0, u32 flags) -> int

// PTFX non-looped (one-shot) starters (11 / 13 / 14 cells; return cell is ALWAYS 0 in 1.0.2.1 - ignore!)
constexpr uint64_t kStartPtfxNonLoopedAtCoord = 0xAEF262DAD70A4BA1ull;       // (u32 fx, Vec3 pos, Vec3 rot, f scale, b x, b y, b z, i 0, u32 flags)
constexpr uint64_t kStartPtfxNonLoopedOnEntity = 0xECCBF9DEA3198DF7ull;      // (u32 fx, Ent, Vec3 off, Vec3 rot, f scale, b x, b y, b z, i 0, u32 flags)
constexpr uint64_t kStartPtfxNonLoopedOnEntityBone = 0x57CE79C1E5D77DA6ull;  // (u32 fx, Ent, i bone, Vec3 off, Vec3 rot, f scale, b x, b y, b z, i 0, u32 flags)

// PTFX non-looped overrides (consumed & cleared by the next START_PARTICLE_FX_NON_LOOPED_*)
constexpr uint64_t kSetPtfxNonLoopedAlpha = 0x58FD9315175CA6C7ull;      // (f alpha)
constexpr uint64_t kSetPtfxNonLoopedColour = 0x9A885CA49F47A412ull;     // (f r, f g, f b)
constexpr uint64_t kSetPtfxNonLoopedEvolution = 0x0AD4C346F4CD486Bull;  // (u32 evoHash, f amount)

// PTFX looped updaters
constexpr uint64_t kSetPtfxLoopedAlpha = 0xDCB08FAB77879189ull;       // (i h, f alpha)
constexpr uint64_t kSetPtfxLoopedColour = 0x9E39EF33DC678603ull;      // (i h, f r, f g, f b) - 4 cells ONLY
constexpr uint64_t kSetPtfxLoopedEvolution = 0x4F05327FC98B0C76ull;   // (i h, u32 evoHash, f amount) - 3 cells ONLY
constexpr uint64_t kSetPtfxLoopedFarClipDist = 0x25F5285564FB2B8Eull; // (i h, f dist)
constexpr uint64_t kSetPtfxLoopedOffsets = 0x36B017C42C5B56A0ull;     // (i h, Vec3 posOrOff, Vec3 rot)
constexpr uint64_t kSetPtfxLoopedScale = 0x672F6C48E561E3F2ull;       // (i h, f scale)

// PTFX lifecycle
constexpr uint64_t kDoesPtfxLoopedExist = 0x9E1770D5622A500Aull;      // (i h) -> bool
constexpr uint64_t kStopPtfxLooped = 0xF774ECC4DD68F0C5ull;           // (i h) - graceful fade-out
constexpr uint64_t kRemovePtfx = 0x863676D6BA6A670Aull;               // (i h) - immediate hard kill (for scrub/rewind!)
constexpr uint64_t kRemovePtfxInRange = 0x359DC497784A6FA1ull;        // (Vec3 pos, f radius)

// Fire (START_SCRIPT_FIRE cell 3 MUST BE 0 nullptr! No standalone REMOVE_SCRIPT_FIRE -> use STOP_FIRE_IN_RANGE!)
constexpr uint64_t kStartScriptFire = 0xFBAFC777947C9E81ull;          // (Vec3 pos, f radius, u64 scrStr=0, f p3=0, i flags=0) -> int
constexpr uint64_t kStartEntityFire = 0x5BB297DD3B238BE7ull;          // (Ent, f scale, i bone=-1, i flags=0)
constexpr uint64_t kStopEntityFire = 0x3BF3E1677C6F8AE2ull;           // (Ent, b instant, b p2)
constexpr uint64_t kStopFireInRange = 0x42BDE8F724C70DB8ull;          // (Vec3 pos, f radius)
constexpr uint64_t kGetNumberOfFiresInRange = 0x0519E1F7069E8439ull;  // (Vec3 pos, f radius) -> int

// Explosions & Lightning
constexpr uint64_t kAddExplosion = 0x6256DACF8290A709ull;             // (Vec3 pos, i tag, f dmg, b audible, b invisible, f shake) - 7 cells ONLY
constexpr uint64_t kForceLightningFlash = 0xAEF05F7FC9624A4Dull;      // ()
constexpr uint64_t kForceLightningAt = 0x2E86A683986BCAC8ull;         // (Vec3 pos)

// Entity bone lookup (verified in vehicles.cpp:1306)
constexpr uint64_t kGetEntityBoneIndexByHash = 0x3893EDB145357016ull;  // (Ent, u32 boneHash) -> int

constexpr int kFireworkExplosionTag = 21;  // EXP_TAG_FIREWORK (verified .rdata 0x061FCA28)
constexpr float kDefaultFarClipDist = 450.0f;
constexpr ULONGLONG kFireRefreshMs = 2000;

struct LiveLooped {
  int handle = 0;
  std::string preset_id;
  natives::Entity entity;
  int bone_index = -1;
  float pos[3] = {};
  float rot[3] = {};
  float scale = -1.0f;
  float intensity = -1.0f;
  bool tint = false;
  uint8_t color[3] = {};
  bool touched = false;
};

struct LiveScriptFire {
  float game_pos[3] = {};
  float radius = 2.5f;
  ULONGLONG last_check_ms = 0;
  bool touched = false;
};

struct LiveEntityFire {
  natives::Entity entity;
  float scale = 1.0f;
  bool touched = false;
};

struct BurstZone {
  float game_pos[3] = {};
  float radius = 16.0f;
  bool burns = false;
};

std::map<int, LiveLooped> g_looped;           // by WorldEffect::id
std::map<int, LiveScriptFire> g_script_fires; // by WorldEffect::id
std::map<int, LiveEntityFire> g_entity_fires; // by WorldEffect::id
std::vector<BurstZone> g_burst_zones;         // recent one-shot / explosion locations for scrub cleanup
std::set<uint32_t> g_requested_assets;        // on-demand .ypt hashes we requested

struct PreviewState {
  bool pending = false;
  WorldEffect fx;
  ULONGLONG pending_until_ms = 0;
  int looped_handle = 0;
  bool has_script_fire = false;
  float fire_pos[3] = {};
  float fire_radius = 2.5f;
  ULONGLONG active_until_ms = 0;
  int burst_counter = 0;
};
PreviewState g_preview;

uint64_t g_film_serial = 0;
int g_shot_index = -1;
double g_prev_frame = -1.0;
bool g_has_prev = false;

std::atomic<size_t> g_stat_looped{0};
std::atomic<size_t> g_stat_fires{0};
std::atomic<size_t> g_stat_assets{0};
std::atomic<uint64_t> g_stat_bursts{0};

bool AssetReady(const EffectPreset& preset, uint32_t* out_hash) {
  const uint32_t hash = preset.resident ? kCoreAsset : Joaat(preset.asset);
  *out_hash = hash;
  if (preset.resident) {
    static bool s_core_ready = false;
    if (s_core_ready) return true;
    if (Call(kHasNamedPtfxAssetLoaded, Args().U(kCoreAsset)).Bool()) {
      s_core_ready = true;
      return true;
    }
    Call(kRequestNamedPtfxAsset, Args().U(kCoreAsset));
    return false;
  }
  if (Call(kHasNamedPtfxAssetLoaded, Args().U(hash)).Bool()) return true;
  if (g_requested_assets.insert(hash).second) {
    Call(kRequestNamedPtfxAsset, Args().U(hash));
    g_stat_assets.store(g_requested_assets.size(), std::memory_order_relaxed);
  }
  return false;
}

int LookupBone(const AttachTarget& target, EffectAttachBone bone, natives::Vec3* fallback_offset) {
  if (bone == EffectAttachBone::Root || !target.entity.valid()) return -1;
  if (target.is_actor) {
    const char* primary = nullptr;
    const char* alt = nullptr;
    switch (bone) {
      case EffectAttachBone::Head: primary = "skel_head"; alt = "skel_neck_1"; break;
      case EffectAttachBone::ChestOrRoof: primary = "skel_spine3"; alt = "skel_spine2"; break;
      case EffectAttachBone::LeftHandOrFront: primary = "skel_l_hand"; alt = "skel_l_forearm"; break;
      case EffectAttachBone::RightHandOrExhaust: primary = "skel_r_hand"; alt = "skel_r_forearm"; break;
      default: break;
    }
    if (primary) {
      int idx = bones::IndexOf(target.entity, primary, nullptr);
      if (idx < 0 && alt) idx = bones::IndexOf(target.entity, alt, nullptr);
      if (idx < 0) idx = Call(kGetEntityBoneIndexByHash, Args().E(target.entity).U(Joaat(primary))).Int();
      if (idx >= 0) return idx;
    }
    return -1;
  }
  if (target.is_vehicle) {
    const uint32_t* hashes = nullptr;
    size_t count = 0;
    static const uint32_t kRoof[] = {Joaat("roof"), Joaat("chassis")};
    static const uint32_t kFront[] = {Joaat("bonnet"), Joaat("engine"), Joaat("bumper_f")};
    static const uint32_t kExhaust[] = {0x80116e55u, Joaat("exhaust"), Joaat("boot"), Joaat("bumper_r")};
    switch (bone) {
      case EffectAttachBone::Head:
      case EffectAttachBone::ChestOrRoof:
        hashes = kRoof;
        count = 2;
        if (fallback_offset) fallback_offset->z += 1.35f;
        break;
      case EffectAttachBone::LeftHandOrFront:
        hashes = kFront;
        count = 3;
        if (fallback_offset) {
          fallback_offset->y += 1.9f;
          fallback_offset->z += 0.45f;
        }
        break;
      case EffectAttachBone::RightHandOrExhaust:
        hashes = kExhaust;
        count = 4;
        if (fallback_offset) {
          fallback_offset->y -= 2.1f;
          fallback_offset->z -= 0.15f;
        }
        break;
      default: break;
    }
    for (size_t i = 0; i < count; ++i) {
      const int idx = Call(kGetEntityBoneIndexByHash, Args().E(target.entity).U(hashes[i])).Int();
      if (idx > 0) {
        if (fallback_offset) {
          // Real bone found; restore clean user offset without fallback shift.
          *fallback_offset = natives::Vec3{};
        }
        return idx;
      }
    }
  }
  return -1;
}

// Converts Director local offset (X right, Y up, Z south) to game entity offset (X right, Y forward, Z up).
natives::Vec3 LocalOffsetToGame(const float off[3]) {
  return natives::Vec3{off[0], -off[2], off[1]};
}

natives::Vec3 RotationDeg(const float rot[3]) {
  return natives::Vec3{rot[0], rot[1], rot[2]};
}

void KillLoopedHandle(int& handle, bool hard) {
  if (handle <= 0) return;
  Call(hard ? kRemovePtfx : kStopPtfxLooped, Args().I(handle));
  handle = 0;
}

void ClearBurstZones() {
  for (const BurstZone& zone : g_burst_zones) {
    const natives::Vec3 pos{zone.game_pos[0], zone.game_pos[1], zone.game_pos[2]};
    Call(kRemovePtfxInRange, Args().V(pos).F(zone.radius));
    if (zone.burns) Call(kStopFireInRange, Args().V(pos).F(zone.radius));
  }
  g_burst_zones.clear();
}

void RecordBurstZone(const natives::Vec3& game_pos, float radius, bool burns) {
  if (g_burst_zones.size() >= 64) g_burst_zones.erase(g_burst_zones.begin());
  g_burst_zones.push_back({{game_pos.x, game_pos.y, game_pos.z}, radius, burns});
}

void ClearPreview(bool hard) {
  g_preview.pending = false;
  KillLoopedHandle(g_preview.looped_handle, hard);
  if (g_preview.has_script_fire) {
    const natives::Vec3 pos{g_preview.fire_pos[0], g_preview.fire_pos[1], g_preview.fire_pos[2]};
    Call(kStopFireInRange, Args().V(pos).F(std::max(2.5f, g_preview.fire_radius)));
    g_preview.has_script_fire = false;
  }
  g_preview.active_until_ms = 0;
}

void StopAll(bool hard) {
  ClearPreview(hard);
  for (auto& [id, live] : g_looped) {
    (void)id;
    KillLoopedHandle(live.handle, hard);
  }
  g_looped.clear();
  for (auto& [id, fire] : g_script_fires) {
    (void)id;
    const natives::Vec3 pos{fire.game_pos[0], fire.game_pos[1], fire.game_pos[2]};
    Call(kStopFireInRange, Args().V(pos).F(std::max(2.5f, fire.radius)));
  }
  g_script_fires.clear();
  for (auto& [id, efire] : g_entity_fires) {
    (void)id;
    if (efire.entity.valid() && game::Exists(efire.entity)) {
      Call(kStopEntityFire, Args().E(efire.entity).B(true).B(true));
    }
  }
  g_entity_fires.clear();
  ClearBurstZones();
  g_stat_looped.store(0, std::memory_order_relaxed);
  g_stat_fires.store(0, std::memory_order_relaxed);
}

// Deterministic sky fan offset for multi-burst firework volleys/finales so successive shells
// paint a real show across the sky instead of stacking on a single point.
void FireworkBurstSpread(int effect_id, int burst_idx, float scale, natives::Vec3* game_pos) {
  if (burst_idx <= 0) return;
  uint32_t seed = static_cast<uint32_t>(effect_id * 2654435761u) ^ static_cast<uint32_t>(burst_idx * 2246822519u);
  const auto next_f = [&seed]() {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return static_cast<float>(seed & 0xFFFFu) / 32767.5f - 1.0f;  // [-1, 1]
  };
  const float spread_xy = std::clamp(3.5f * scale, 1.5f, 18.0f);
  const float spread_z = std::clamp(2.0f * scale, 0.8f, 10.0f);
  game_pos->x += next_f() * spread_xy;
  game_pos->y += next_f() * spread_xy;
  game_pos->z += next_f() * spread_z;
}

void StepLooped(const WorldEffect& fx, const EffectPreset& preset, const ResolveFn& resolve, bool jumped) {
  uint32_t asset_hash = 0;
  if (!AssetReady(preset, &asset_hash)) return;

  AttachTarget target;
  const bool want_attach = fx.attach_item != 0 && static_cast<bool>(resolve);
  if (want_attach) {
    target = resolve(fx.attach_item);
    if (!target.entity.valid() || !game::Exists(target.entity)) return;
  }

  natives::Vec3 fallback_shift{};
  const int bone = want_attach ? LookupBone(target, fx.attach_bone, &fallback_shift) : -1;
  natives::Vec3 game_pos = want_attach ? LocalOffsetToGame(fx.at) : game::ToGame(fx.at);
  if (want_attach && bone < 0) {
    game_pos.x += fallback_shift.x;
    game_pos.y += fallback_shift.y;
    game_pos.z += fallback_shift.z;
  }
  const natives::Vec3 rot = RotationDeg(fx.rotation);
  const float scale = std::clamp(fx.scale, kLeastEffectScale, kMostEffectScale);
  const float intensity = std::clamp(fx.intensity, kLeastEffectIntensity, kMostEffectIntensity);

  LiveLooped& live = g_looped[fx.id];
  const bool target_changed =
      live.handle > 0 &&
      (live.preset_id != fx.preset || live.entity.a != target.entity.a || live.entity.b != target.entity.b ||
       live.bone_index != bone || !Call(kDoesPtfxLoopedExist, Args().I(live.handle)).Bool());
  if (target_changed) {
    KillLoopedHandle(live.handle, true);
  }

  if (live.handle <= 0) {
    const uint32_t rule_hash = Joaat(preset.rule);
    Call(kUsePtfxAsset, Args().U(asset_hash));  // single-use latch: MUST precede every START!
    int h = 0;
    if (want_attach && bone >= 0) {
      // Verified 1.0.2.1: boneIndex at cell 3 BEFORE offset and rot!
      h = Call(kStartPtfxLoopedOnEntityBone,
               Args().U(rule_hash).E(target.entity).I(bone).V(game_pos).V(rot).F(scale).B(false).B(false).B(false).I(0).I(0))
              .Int();
    } else if (want_attach) {
      h = Call(kStartPtfxLoopedOnEntity,
               Args().U(rule_hash).E(target.entity).V(game_pos).V(rot).F(scale).B(false).B(false).B(false).I(0).I(0))
              .Int();
    } else {
      h = Call(kStartPtfxLoopedAtCoord,
               Args().U(rule_hash).V(game_pos).V(rot).F(scale).B(false).B(false).B(false).I(0).I(0))
              .Int();
    }
    if (h <= 0) return;
    live.handle = h;
    live.preset_id = fx.preset;
    live.entity = target.entity;
    live.bone_index = bone;
    live.pos[0] = game_pos.x;
    live.pos[1] = game_pos.y;
    live.pos[2] = game_pos.z;
    live.rot[0] = rot.x;
    live.rot[1] = rot.y;
    live.rot[2] = rot.z;
    live.scale = scale;
    live.intensity = -1.0f;
    live.tint = !fx.tint;  // force initial color/alpha/evo write
    Call(kSetPtfxLoopedFarClipDist, Args().I(live.handle).F(kDefaultFarClipDist));
  } else {
    const bool moved = std::fabs(game_pos.x - live.pos[0]) > 1e-3f || std::fabs(game_pos.y - live.pos[1]) > 1e-3f ||
                       std::fabs(game_pos.z - live.pos[2]) > 1e-3f || std::fabs(rot.x - live.rot[0]) > 0.05f ||
                       std::fabs(rot.y - live.rot[1]) > 0.05f || std::fabs(rot.z - live.rot[2]) > 0.05f;
    if (moved || jumped) {
      Call(kSetPtfxLoopedOffsets, Args().I(live.handle).V(game_pos).V(rot));
      live.pos[0] = game_pos.x;
      live.pos[1] = game_pos.y;
      live.pos[2] = game_pos.z;
      live.rot[0] = rot.x;
      live.rot[1] = rot.y;
      live.rot[2] = rot.z;
    }
    if (std::fabs(scale - live.scale) > 1e-3f) {
      Call(kSetPtfxLoopedScale, Args().I(live.handle).F(scale));
      live.scale = scale;
    }
  }

  const bool color_changed = live.tint != fx.tint ||
                             (fx.tint && (live.color[0] != fx.color[0] || live.color[1] != fx.color[1] || live.color[2] != fx.color[2]));
  if (color_changed) {
    if (fx.tint) {
      Call(kSetPtfxLoopedColour,
           Args().I(live.handle).F(fx.color[0] / 255.0f).F(fx.color[1] / 255.0f).F(fx.color[2] / 255.0f));
      std::memcpy(live.color, fx.color, 3);
    } else if (live.tint) {
      Call(kSetPtfxLoopedColour, Args().I(live.handle).F(1.0f).F(1.0f).F(1.0f));
    }
    live.tint = fx.tint;
  }

  if (std::fabs(intensity - live.intensity) > 0.01f) {
    const float alpha = std::clamp(0.45f + 0.55f * intensity, 0.05f, 1.0f);
    Call(kSetPtfxLoopedAlpha, Args().I(live.handle).F(alpha));
    if (preset.intensity_evo && preset.intensity_evo[0] != '\0') {
      const float evo_val = std::clamp(intensity * 0.5f, 0.0f, 1.0f);
      Call(kSetPtfxLoopedEvolution, Args().I(live.handle).U(Joaat(preset.intensity_evo)).F(evo_val));
    }
    live.intensity = intensity;
  }
  live.touched = true;
}

void FireOneShotPtfx(const WorldEffect& fx, const EffectPreset& preset, int burst_idx, const ResolveFn& resolve) {
  uint32_t asset_hash = 0;
  if (!AssetReady(preset, &asset_hash)) return;

  AttachTarget target;
  const bool want_attach = fx.attach_item != 0 && static_cast<bool>(resolve);
  if (want_attach) {
    target = resolve(fx.attach_item);
    if (!target.entity.valid() || !game::Exists(target.entity)) return;
  }

  natives::Vec3 fallback_shift{};
  const int bone = want_attach ? LookupBone(target, fx.attach_bone, &fallback_shift) : -1;
  natives::Vec3 game_pos = want_attach ? LocalOffsetToGame(fx.at) : game::ToGame(fx.at);
  if (want_attach && bone < 0) {
    game_pos.x += fallback_shift.x;
    game_pos.y += fallback_shift.y;
    game_pos.z += fallback_shift.z;
  }
  if (!want_attach && preset.category == EffectCategory::Fireworks && fx.duration > 0) {
    FireworkBurstSpread(fx.id, burst_idx, fx.scale, &game_pos);
  }
  const natives::Vec3 rot = RotationDeg(fx.rotation);
  const float scale = std::clamp(fx.scale, kLeastEffectScale, kMostEffectScale);
  const float intensity = std::clamp(fx.intensity, kLeastEffectIntensity, kMostEffectIntensity);

  // Apply non-looped color / alpha / evolution immediately before the single-use asset latch + start.
  if (fx.tint) {
    Call(kSetPtfxNonLoopedColour,
         Args().F(fx.color[0] / 255.0f).F(fx.color[1] / 255.0f).F(fx.color[2] / 255.0f));
  } else if (preset.cycle_colors) {
    float rgb[3] = {1.0f, 1.0f, 1.0f};
    FireworkCycleColor(burst_idx + fx.id, rgb);
    Call(kSetPtfxNonLoopedColour, Args().F(rgb[0]).F(rgb[1]).F(rgb[2]));
  }
  Call(kSetPtfxNonLoopedAlpha, Args().F(std::clamp(0.45f + 0.55f * intensity, 0.05f, 1.0f)));
  if (preset.intensity_evo && preset.intensity_evo[0] != '\0') {
    Call(kSetPtfxNonLoopedEvolution, Args().U(Joaat(preset.intensity_evo)).F(std::clamp(intensity * 0.5f, 0.0f, 1.0f)));
  }

  const uint32_t rule_hash = Joaat(preset.rule);
  Call(kUsePtfxAsset, Args().U(asset_hash));  // single-use latch: MUST precede every START!
  // Return cell of START_PARTICLE_FX_NON_LOOPED_* is ALWAYS 0 in 1.0.2.1; do NOT test .Bool().
  if (want_attach && bone >= 0) {
    Call(kStartPtfxNonLoopedOnEntityBone,
         Args().U(rule_hash).E(target.entity).I(bone).V(game_pos).V(rot).F(scale).B(false).B(false).B(false).I(0).I(0));
  } else if (want_attach) {
    Call(kStartPtfxNonLoopedOnEntity,
         Args().U(rule_hash).E(target.entity).V(game_pos).V(rot).F(scale).B(false).B(false).B(false).I(0).I(0));
  } else {
    Call(kStartPtfxNonLoopedAtCoord,
         Args().U(rule_hash).V(game_pos).V(rot).F(scale).B(false).B(false).B(false).I(0).I(0));
  }

  // Pair firework bursts with authentic GTA VI sky-boom audio (EXP_TAG_FIREWORK = 21, invisible, zero damage).
  if (preset.firework_audio && fx.audible && !want_attach) {
    const float shake = std::clamp(fx.shake, 0.0f, 2.0f);
    Call(kAddExplosion, Args().V(game_pos).I(kFireworkExplosionTag).F(0.0f).B(true).B(true).F(shake));
  }

  if (!want_attach) {
    RecordBurstZone(game_pos, std::clamp(12.0f * scale, 8.0f, 36.0f), false);
  }
  g_stat_bursts.fetch_add(1, std::memory_order_relaxed);
}

void StepScriptFire(const WorldEffect& fx, const ResolveFn& resolve, ULONGLONG now_ms) {
  const float scale = std::clamp(fx.scale, kLeastEffectScale, kMostEffectScale);
  if (fx.attach_item != 0 && static_cast<bool>(resolve)) {
    const AttachTarget target = resolve(fx.attach_item);
    if (!target.entity.valid() || !game::Exists(target.entity)) return;
    LiveEntityFire& live = g_entity_fires[fx.id];
    if (live.entity.a != target.entity.a || live.entity.b != target.entity.b) {
      if (live.entity.valid() && game::Exists(live.entity)) {
        Call(kStopEntityFire, Args().E(live.entity).B(true).B(true));
      }
      Call(kStartEntityFire, Args().E(target.entity).F(scale).I(-1).I(0));
      live.entity = target.entity;
      live.scale = scale;
    }
    live.touched = true;
    return;
  }

  const natives::Vec3 game_pos = game::ToGame(fx.at);
  const float radius = std::clamp(2.5f * scale, 1.5f, 12.0f);
  auto it = g_script_fires.find(fx.id);
  bool need_start = false;
  if (it == g_script_fires.end()) {
    need_start = true;
  } else {
    LiveScriptFire& live = it->second;
    const bool moved = std::fabs(game_pos.x - live.game_pos[0]) > 0.25f ||
                       std::fabs(game_pos.y - live.game_pos[1]) > 0.25f ||
                       std::fabs(game_pos.z - live.game_pos[2]) > 0.25f;
    if (moved) {
      const natives::Vec3 old_pos{live.game_pos[0], live.game_pos[1], live.game_pos[2]};
      Call(kStopFireInRange, Args().V(old_pos).F(std::max(2.5f, live.radius)));
      need_start = true;
    } else if (now_ms - live.last_check_ms >= kFireRefreshMs) {
      // START_SCRIPT_FIRE uses finite surface burn time; re-light if it burned out during a long clip.
      live.last_check_ms = now_ms;
      const int count = Call(kGetNumberOfFiresInRange, Args().V(game_pos).F(std::max(1.5f, radius * 0.6f))).Int();
      if (count <= 0) need_start = true;
    }
    live.touched = true;
  }

  if (need_start) {
    // Verified 1.0.2.1: cell 3 is a GTA VI scrString* pointer — ALWAYS pass 0!
    Call(kStartScriptFire, Args().V(game_pos).F(scale).U(0).F(0.0f).I(0));
    LiveScriptFire& live = g_script_fires[fx.id];
    live.game_pos[0] = game_pos.x;
    live.game_pos[1] = game_pos.y;
    live.game_pos[2] = game_pos.z;
    live.radius = radius;
    live.last_check_ms = now_ms;
    live.touched = true;
  }
}

void FireNativeExplosion(const WorldEffect& fx, const EffectPreset& preset, const ResolveFn& resolve) {
  natives::Vec3 game_pos = game::ToGame(fx.at);
  if (fx.attach_item != 0 && static_cast<bool>(resolve)) {
    const AttachTarget target = resolve(fx.attach_item);
    float ent_at[3] = {};
    if (target.entity.valid() && game::Exists(target.entity) && game::Origin(target.entity, ent_at)) {
      const float combined[3] = {ent_at[0] + fx.at[0], ent_at[1] + fx.at[1], ent_at[2] + fx.at[2]};
      game_pos = game::ToGame(combined);
    }
  }
  const int tag = std::clamp(preset.explosion_tag, 0, 67);
  const float scale = std::clamp(fx.scale, kLeastEffectScale, kMostEffectScale);
  const float shake = std::clamp(fx.shake, 0.0f, 2.0f);
  // Verified 1.0.2.1: ADD_EXPLOSION takes 7 cells ONLY (no 8th noDamage arg).
  Call(kAddExplosion, Args().V(game_pos).I(tag).F(scale).B(fx.audible).B(false).F(shake));
  RecordBurstZone(game_pos, std::clamp(14.0f * scale, 10.0f, 36.0f), true);
  g_stat_bursts.fetch_add(1, std::memory_order_relaxed);
}

void FireLightning(const WorldEffect& fx, const EffectPreset& preset) {
  if (std::strcmp(preset.id, "lightning_flash") == 0) {
    Call(kForceLightningFlash);
  } else {
    Call(kForceLightningAt, Args().V(game::ToGame(fx.at)));
  }
  g_stat_bursts.fetch_add(1, std::memory_order_relaxed);
}

bool DispatchPreview(const WorldEffect& fx, const ResolveFn& resolve, ULONGLONG now_ms) {
  const EffectPreset* preset = FindEffectPreset(fx.preset);
  if (!preset) return true;
  if (preset->kind == EffectKind::PtfxOnce) {
    uint32_t asset_hash = 0;
    if (!AssetReady(*preset, &asset_hash)) return false;
    FireOneShotPtfx(fx, *preset, g_preview.burst_counter++, resolve);
    return true;
  }
  if (preset->kind == EffectKind::Explosion) {
    FireNativeExplosion(fx, *preset, resolve);
    return true;
  }
  if (preset->kind == EffectKind::Lightning) {
    FireLightning(fx, *preset);
    return true;
  }
  if (preset->kind == EffectKind::PtfxLooped) {
    uint32_t asset_hash = 0;
    if (!AssetReady(*preset, &asset_hash)) return false;
    KillLoopedHandle(g_preview.looped_handle, true);
    AttachTarget target;
    const bool want_attach = fx.attach_item != 0 && static_cast<bool>(resolve);
    if (want_attach) {
      target = resolve(fx.attach_item);
      if (!target.entity.valid() || !game::Exists(target.entity)) return true;
    }
    natives::Vec3 fallback_shift{};
    const int bone = want_attach ? LookupBone(target, fx.attach_bone, &fallback_shift) : -1;
    natives::Vec3 game_pos = want_attach ? LocalOffsetToGame(fx.at) : game::ToGame(fx.at);
    if (want_attach && bone < 0) {
      game_pos.x += fallback_shift.x;
      game_pos.y += fallback_shift.y;
      game_pos.z += fallback_shift.z;
    }
    const natives::Vec3 rot = RotationDeg(fx.rotation);
    const float scale = std::clamp(fx.scale, kLeastEffectScale, kMostEffectScale);
    const float intensity = std::clamp(fx.intensity, kLeastEffectIntensity, kMostEffectIntensity);
    const uint32_t rule_hash = Joaat(preset->rule);
    Call(kUsePtfxAsset, Args().U(asset_hash));
    int h = 0;
    if (want_attach && bone >= 0) {
      h = Call(kStartPtfxLoopedOnEntityBone,
               Args().U(rule_hash).E(target.entity).I(bone).V(game_pos).V(rot).F(scale).B(false).B(false).B(false).I(0).I(0))
              .Int();
    } else if (want_attach) {
      h = Call(kStartPtfxLoopedOnEntity,
               Args().U(rule_hash).E(target.entity).V(game_pos).V(rot).F(scale).B(false).B(false).B(false).I(0).I(0))
              .Int();
    } else {
      h = Call(kStartPtfxLoopedAtCoord,
               Args().U(rule_hash).V(game_pos).V(rot).F(scale).B(false).B(false).B(false).I(0).I(0))
              .Int();
    }
    if (h > 0) {
      g_preview.looped_handle = h;
      Call(kSetPtfxLoopedFarClipDist, Args().I(h).F(kDefaultFarClipDist));
      if (fx.tint) {
        Call(kSetPtfxLoopedColour, Args().I(h).F(fx.color[0] / 255.0f).F(fx.color[1] / 255.0f).F(fx.color[2] / 255.0f));
      }
      Call(kSetPtfxLoopedAlpha, Args().I(h).F(std::clamp(0.45f + 0.55f * intensity, 0.05f, 1.0f)));
      if (preset->intensity_evo && preset->intensity_evo[0] != '\0') {
        Call(kSetPtfxLoopedEvolution, Args().I(h).U(Joaat(preset->intensity_evo)).F(std::clamp(intensity * 0.5f, 0.0f, 1.0f)));
      }
      g_preview.active_until_ms = now_ms + 2500;
    }
    return true;
  }
  if (preset->kind == EffectKind::ScriptFire) {
    const natives::Vec3 game_pos = game::ToGame(fx.at);
    const float scale = std::clamp(fx.scale, kLeastEffectScale, kMostEffectScale);
    if (g_preview.has_script_fire) {
      const natives::Vec3 prev{g_preview.fire_pos[0], g_preview.fire_pos[1], g_preview.fire_pos[2]};
      Call(kStopFireInRange, Args().V(prev).F(std::max(2.5f, g_preview.fire_radius)));
    }
    Call(kStartScriptFire, Args().V(game_pos).F(scale).U(0).F(0.0f).I(0));
    g_preview.has_script_fire = true;
    g_preview.fire_pos[0] = game_pos.x;
    g_preview.fire_pos[1] = game_pos.y;
    g_preview.fire_pos[2] = game_pos.z;
    g_preview.fire_radius = std::clamp(2.5f * scale, 1.5f, 12.0f);
    g_preview.active_until_ms = now_ms + 2500;
    return true;
  }
  return true;
}

}  // namespace

void TriggerPreview(const WorldEffect& fx, const ResolveFn& resolve) {
  const ULONGLONG now_ms = GetTickCount64();
  if (DispatchPreview(fx, resolve, now_ms)) {
    g_preview.pending = false;
  } else {
    g_preview.pending = true;
    g_preview.fx = fx;
    g_preview.pending_until_ms = now_ms + 2500;
  }
}

void Keep(const Shot& shot, uint64_t film_serial, int shot_index, double frame, int fps, bool playing, bool world_runs,
          bool went_round, const ResolveFn& resolve) {
  const ULONGLONG preview_now_ms = GetTickCount64();
  if (g_preview.pending) {
    if (DispatchPreview(g_preview.fx, resolve, preview_now_ms) || preview_now_ms >= g_preview.pending_until_ms) {
      g_preview.pending = false;
    }
  }
  if (g_preview.active_until_ms > 0 && preview_now_ms >= g_preview.active_until_ms) {
    ClearPreview(false);
  }

  if (shot.effects.empty() && g_looped.empty() && g_script_fires.empty() && g_entity_fires.empty() && g_burst_zones.empty()) {
    g_film_serial = film_serial;
    g_shot_index = shot_index;
    g_prev_frame = frame;
    g_has_prev = true;
    return;
  }

  const bool switched = g_film_serial != film_serial || g_shot_index != shot_index;
  const double step_back_eps = 0.05;
  const bool rewound = g_has_prev && (went_round || frame < g_prev_frame - step_back_eps);
  const bool big_jump = g_has_prev && std::fabs(frame - g_prev_frame) > std::max(8.0, static_cast<double>(fps) * 0.5);
  const bool hard_scrub = switched || rewound || big_jump;

  if (switched) {
    StopAll(true);
    g_film_serial = film_serial;
    g_shot_index = shot_index;
    g_prev_frame = frame;
    g_has_prev = false;
  } else if (rewound || big_jump) {
    // Scrubbing backward or jumping cuts clears lingering burst clouds/fires immediately.
    ClearBurstZones();
  }

  // Pre-request any on-demand .ypt assets referenced by this shot so they are resident before playhead arrival.
  for (const WorldEffect& fx : shot.effects) {
    const EffectPreset* preset = FindEffectPreset(fx.preset);
    if (!preset || preset->resident || !preset->asset || preset->asset[0] == '\0') continue;
    if (preset->kind != EffectKind::PtfxLooped && preset->kind != EffectKind::PtfxOnce) continue;
    const uint32_t hash = Joaat(preset->asset);
    if (g_requested_assets.insert(hash).second) {
      Call(kRequestNamedPtfxAsset, Args().U(hash));
      g_stat_assets.store(g_requested_assets.size(), std::memory_order_relaxed);
    }
  }

  for (auto& [id, live] : g_looped) {
    (void)id;
    live.touched = false;
  }
  for (auto& [id, fire] : g_script_fires) {
    (void)id;
    fire.touched = false;
  }
  for (auto& [id, efire] : g_entity_fires) {
    (void)id;
    efire.touched = false;
  }

  const ULONGLONG now_ms = GetTickCount64();
  const double before = g_has_prev ? (went_round ? std::max(0.0, frame - 1.0) : g_prev_frame) : frame - 1.0;

  for (const WorldEffect& fx : shot.effects) {
    const EffectPreset* preset = FindEffectPreset(fx.preset);
    if (!preset) continue;
    const double span_end = static_cast<double>(fx.frame) + static_cast<double>(std::max(1, fx.duration));
    const bool in_span = frame >= static_cast<double>(fx.frame) && frame <= span_end;

    switch (preset->kind) {
      case EffectKind::PtfxLooped:
        if (in_span) StepLooped(fx, *preset, resolve, hard_scrub);
        break;
      case EffectKind::ScriptFire:
        if (in_span) StepScriptFire(fx, resolve, now_ms);
        break;
      case EffectKind::PtfxOnce:
        if (playing && world_runs) {
          int burst_idx = 0;
          if (EffectBurstTriggered(fx, before, frame, fps, &burst_idx)) {
            FireOneShotPtfx(fx, *preset, burst_idx, resolve);
          }
        }
        break;
      case EffectKind::Explosion:
        if (playing && world_runs && EffectBurstTriggered(fx, before, frame, fps, nullptr)) {
          FireNativeExplosion(fx, *preset, resolve);
        }
        break;
      case EffectKind::Lightning:
        if (playing && world_runs && EffectBurstTriggered(fx, before, frame, fps, nullptr)) {
          FireLightning(fx, *preset);
        }
        break;
    }
  }

  // Stop any looped PTFX or fire that is no longer inside its [frame, frame + duration] span.
  // Hard-kill via REMOVE_PARTICLE_FX on scrub/rewind; graceful fade-out via STOP_PARTICLE_FX_LOOPED during playback.
  for (auto it = g_looped.begin(); it != g_looped.end();) {
    if (!it->second.touched) {
      KillLoopedHandle(it->second.handle, hard_scrub || !playing);
      it = g_looped.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = g_script_fires.begin(); it != g_script_fires.end();) {
    if (!it->second.touched) {
      const natives::Vec3 pos{it->second.game_pos[0], it->second.game_pos[1], it->second.game_pos[2]};
      Call(kStopFireInRange, Args().V(pos).F(std::max(2.5f, it->second.radius)));
      it = g_script_fires.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = g_entity_fires.begin(); it != g_entity_fires.end();) {
    if (!it->second.touched) {
      if (it->second.entity.valid() && game::Exists(it->second.entity)) {
        Call(kStopEntityFire, Args().E(it->second.entity).B(true).B(true));
      }
      it = g_entity_fires.erase(it);
    } else {
      ++it;
    }
  }

  g_prev_frame = frame;
  g_has_prev = true;
  g_stat_looped.store(g_looped.size(), std::memory_order_relaxed);
  g_stat_fires.store(g_script_fires.size() + g_entity_fires.size(), std::memory_order_relaxed);
}

void GiveBack() {
  StopAll(true);
  for (const uint32_t asset : g_requested_assets) {
    Call(kRemoveNamedPtfxAsset, Args().U(asset));
  }
  g_requested_assets.clear();
  g_stat_assets.store(0, std::memory_order_relaxed);
  g_film_serial = 0;
  g_shot_index = -1;
  g_prev_frame = -1.0;
  g_has_prev = false;
}

State Get() {
  State s;
  s.active_looped = g_stat_looped.load(std::memory_order_relaxed);
  s.active_fires = g_stat_fires.load(std::memory_order_relaxed);
  s.streamed_assets = g_stat_assets.load(std::memory_order_relaxed);
  s.bursts_fired = g_stat_bursts.load(std::memory_order_relaxed);
  return s;
}

}  // namespace gta6d::world_effects
