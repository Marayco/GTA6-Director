#include "plugin/vegetation.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

#include <kinhook/core/memory.hpp>

#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/pools.h"
#include "plugin/poser.h"

namespace gta6d::vegetation {
namespace {

// Verified GTA VI Xbox Series 1.0.2.1 fragment natives (same as door_breaks.cpp / scenery.cpp).
constexpr uint64_t kFixObjectFragment = 0xB83742EA063E97ECull;    // (object)
constexpr uint64_t kSetDisableBreaking = 0x9DF182A4A313E57Bull;   // (object, on)
constexpr uint64_t kSetDisableFragDamage = 0xDE3E9304FE45C512ull; // (object, on)
constexpr uint64_t kDamagePiece = 0x406466F555530CC3ull;          // (object, piece)
constexpr uint64_t kActivatePhysics = 0x0F1DF8CF8EFCEE52ull;      // (object)

constexpr size_t kSlotBytes = 48;

std::mutex g_rec_mutex;
bool g_recording = false;
VegetationLog g_rec_log;

std::atomic<bool> g_write_faulted{false};
std::atomic<size_t> g_live_applied{0};
std::atomic<uint64_t> g_restores{0};
std::atomic<uint64_t> g_damages{0};
std::atomic<uint64_t> g_poses_written{0};

// Cached intact rest state of a plant's crSkeleton local slots during playback.
struct HeldPlant {
  uint32_t number = 0;
  uintptr_t skeleton = 0;
  int32_t bones = 0;
  int32_t slots = 0;
  std::vector<float> rest_local;  // slots * 12 floats
  bool we_bent = false;
  bool applied_broken = false;
  uint64_t applied_mask = 0;
  double last_frame = -1e9;
  uint64_t last_branches_hash = 0;
};
struct PlantSlotCache {
  uint32_t number = 0;
  uint64_t last_miss_tick = 0;
};
std::map<uint32_t, HeldPlant> g_held;
std::map<uint64_t, PlantSlotCache> g_slot_cache;
uint64_t g_veg_keep_tick = 0;

uint64_t PlantKeyOf(const WorldVegetation& veg) {
  uint64_t h = veg.id ? veg.id : veg.model;
  int32_t qx = static_cast<int32_t>(std::llround(veg.at[0] * 4.0f));
  int32_t qy = static_cast<int32_t>(std::llround(veg.at[1] * 4.0f));
  int32_t qz = static_cast<int32_t>(std::llround(veg.at[2] * 4.0f));
  h ^= (static_cast<uint64_t>(static_cast<uint32_t>(qx)) << 32) ^ static_cast<uint32_t>(qy);
  h = (h ^ static_cast<uint32_t>(qz)) * 1099511628211ull;
  return h;
}

uint64_t HashBranches(const std::vector<VegBranchDelta>& branches) {
  uint64_t h = 1469598103934665603ull ^ branches.size();
  for (const VegBranchDelta& d : branches) {
    h = (h ^ d.bone ^ (d.broken ? 0x10000ull : 0ull)) * 1099511628211ull;
    uint32_t bits = 0;
    for (float v : d.turn) {
      std::memcpy(&bits, &v, sizeof bits);
      h = (h ^ bits) * 1099511628211ull;
    }
    for (float v : d.shift) {
      std::memcpy(&bits, &v, sizeof bits);
      h = (h ^ bits) * 1099511628211ull;
    }
  }
  return h;
}

bool PlausiblePtr(uintptr_t p) { return p >= 0x10000ull && p < 0x0000800000000000ull; }

// Resolves a CObject's crSkeleton from fragInst (+0x38) as verified on 1.0.2.1:
//   fragCache = *(uintptr_t*)(fragInst + 0x170)
//   skel = fragCache ? *(uintptr_t*)(*(uintptr_t*)(fragCache + 0x100) + 0x1A0) : 0
//   fallback: *(uintptr_t*)(fragInst + 0x1A0)
uintptr_t SkeletonFromFrag(uintptr_t frag) {
  if (!PlausiblePtr(frag)) return 0;
  uintptr_t fc = 0;
  if (kinhook::memory::ReadSafe(frag + 0x170, &fc, sizeof fc) && PlausiblePtr(fc)) {
    uintptr_t sub = 0;
    if (kinhook::memory::ReadSafe(fc + 0x100, &sub, sizeof sub) && PlausiblePtr(sub)) {
      uintptr_t skel = 0;
      if (kinhook::memory::ReadSafe(sub + 0x1A0, &skel, sizeof skel) && PlausiblePtr(skel)) return skel;
    }
  }
  uintptr_t fallback = 0;
  if (kinhook::memory::ReadSafe(frag + 0x1A0, &fallback, sizeof fallback) && PlausiblePtr(fallback)) return fallback;
  return 0;
}

bool CacheRestSkeleton(HeldPlant* held, uintptr_t skel) {
  if (!PlausiblePtr(skel)) return false;
  uintptr_t buf = 0;
  int32_t bones = 0, slots = 0;
  if (!kinhook::memory::ReadSafe(skel, &buf, sizeof buf) || !PlausiblePtr(buf)) return false;
  if (!kinhook::memory::ReadSafe(skel + 0x1D4, &bones, sizeof bones) || bones <= 0 || bones > 256) return false;
  if (!kinhook::memory::ReadSafe(skel + 0x1D8, &slots, sizeof slots) || slots <= 0 || slots > 256) return false;
  if (held->skeleton == skel && held->bones == bones && held->slots == slots &&
      held->rest_local.size() == static_cast<size_t>(slots) * 12) {
    return true;
  }
  held->rest_local.resize(static_cast<size_t>(slots) * 12);
  if (!kinhook::memory::ReadSafe(buf, held->rest_local.data(), held->rest_local.size() * sizeof(float))) {
    held->rest_local.clear();
    return false;
  }
  held->skeleton = skel;
  held->bones = bones;
  held->slots = slots;
  return true;
}

void MulQuat(const float a[4], const float b[4], float out[4]) {
  const float x = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
  const float y = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
  const float z = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
  const float w = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
  const float n = std::sqrt(x * x + y * y + z * z + w * w);
  if (n > 1e-6f && std::isfinite(n)) {
    out[0] = x / n;
    out[1] = y / n;
    out[2] = z / n;
    out[3] = w / n;
  } else {
    out[0] = out[1] = out[2] = 0.0f;
    out[3] = 1.0f;
  }
}

bool WriteBodyJointsGuarded(uintptr_t ptr, uint32_t count, const float* mats) {
  if (!PlausiblePtr(ptr) || count == 0 || count > kMaxVegJoints || !mats) return false;
  __try {
    std::memcpy(reinterpret_cast<void*>(ptr), mats, static_cast<size_t>(count) * 12 * sizeof(float));
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_write_faulted.store(true, std::memory_order_relaxed);
    return false;
  }
}

bool ApplySkeletonDeltasGuarded(uintptr_t skel, const HeldPlant& held, const std::vector<VegBranchDelta>& deltas) {
  if (!PlausiblePtr(skel) || held.rest_local.empty()) return false;
  __try {
    const uintptr_t buf = *reinterpret_cast<const uintptr_t*>(skel);
    const int32_t bones = *reinterpret_cast<const int32_t*>(skel + 0x1D4);
    const int32_t slots = *reinterpret_cast<const int32_t*>(skel + 0x1D8);
    if (!PlausiblePtr(buf) || bones != held.bones || slots != held.slots || slots <= 0 || slots > 256) return false;
    // Start from cached rest local slots so bones returning to rest reset cleanly.
    std::memcpy(reinterpret_cast<void*>(buf), held.rest_local.data(), static_cast<size_t>(slots) * kSlotBytes);
    const int16_t* table = reinterpret_cast<const int16_t*>(buf + static_cast<size_t>(2 * slots + 1) * kSlotBytes);
    for (const VegBranchDelta& d : deltas) {
      if (d.bone >= static_cast<uint16_t>(bones)) continue;
      const int16_t slot = table[d.bone];
      if (slot < 0 || slot >= slots) continue;
      float* dst = reinterpret_cast<float*>(buf + static_cast<size_t>(slot) * kSlotBytes);
      const float* rest = &held.rest_local[static_cast<size_t>(slot) * 12];
      if (d.broken) {
        // Collapse detached branch scale to 0 if fragment piece didn't already vanish it.
        dst[8] = dst[9] = dst[10] = 0.0f;
        continue;
      }
      float q[4];
      MulQuat(rest, d.turn, q);
      dst[0] = q[0];
      dst[1] = q[1];
      dst[2] = q[2];
      dst[3] = q[3];
      dst[4] = rest[4] + d.shift[0];
      dst[5] = rest[5] + d.shift[1];
      dst[6] = rest[6] + d.shift[2];
    }
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_write_faulted.store(true, std::memory_order_relaxed);
    return false;
  }
}

bool ApplyPoseToLive(const pools::VegObject& live, const std::vector<VegBranchDelta>& branches, HeldPlant* held) {
  if (g_write_faulted.load(std::memory_order_relaxed)) return false;
  bool applied = false;
  // 1. Write composed 3x4 delta transforms into body->joints (+0x1B0 / +0x1C0).
  if (live.body && live.joints_ptr && live.joint_count >= 2 && live.joint_count <= kMaxVegJoints) {
    float mats[kMaxVegJoints * 12];
    for (uint32_t i = 0; i < live.joint_count; ++i) {
      float* m = mats + i * 12;
      std::memset(m, 0, 12 * sizeof(float));
      m[0] = m[5] = m[10] = 1.0f;
    }
    for (const VegBranchDelta& d : branches) {
      if (d.bone < live.joint_count) ComposeVegJoint(d, mats + d.bone * 12);
    }
    if (WriteBodyJointsGuarded(live.joints_ptr, live.joint_count, mats)) applied = true;
    if (live.joints_prev && live.joints_prev != live.joints_ptr) {
      WriteBodyJointsGuarded(live.joints_prev, live.joint_count, mats);
    }
  }
  // 2. Apply deltas to crSkeleton local slots and rebuild model-space matrices.
  const uintptr_t skel = SkeletonFromFrag(live.frag);
  if (skel && CacheRestSkeleton(held, skel)) {
    if (ApplySkeletonDeltasGuarded(skel, *held, branches)) {
      poser::RebuildSkeleton(skel);
      applied = true;
    }
  }
  return applied;
}

uint64_t ReadLiveBrokenMask(const pools::VegObject& live) {
  if (!live.body || !live.joints_ptr || live.joint_count == 0 || live.joint_count > kMaxVegJoints) return 0;
  float mats[kMaxVegJoints * 12];
  if (!kinhook::memory::ReadSafe(live.joints_ptr, mats, static_cast<size_t>(live.joint_count) * 12 * sizeof(float))) return 0;
  uint64_t mask = 0;
  for (uint32_t i = 0; i < live.joint_count; ++i) {
    const float* m = mats + i * 12;
    float size = 0.0f;
    for (int k = 0; k < 12; ++k) {
      if (k % 4 == 3) continue;
      size += std::fabs(m[k]);
    }
    if (size < 0.5f) mask |= (1ull << i);
  }
  return mask;
}

}  // namespace

void BeginRecording() {
  std::lock_guard<std::mutex> lock(g_rec_mutex);
  g_rec_log.Clear();
  g_recording = true;
}

void TickRecording(double seconds, const float* passers_xyz, size_t passer_count) {
  if (!passers_xyz || passer_count == 0) return;
  {
    std::lock_guard<std::mutex> lock(g_rec_mutex);
    if (!g_recording) return;
  }
  static std::vector<pools::VegObject> active;
  if (!pools::ActiveVegetationNear(passers_xyz, passer_count, kVegInteractRadius, &active) || active.empty()) return;

  float mats[kMaxVegJoints * 12];
  std::lock_guard<std::mutex> lock(g_rec_mutex);
  if (!g_recording) return;
  for (const pools::VegObject& obj : active) {
    if (!obj.joints_ptr || obj.joint_count < 2 || obj.joint_count > kMaxVegJoints) continue;
    if (!kinhook::memory::ReadSafe(obj.joints_ptr, mats, static_cast<size_t>(obj.joint_count) * 12 * sizeof(float))) continue;
    VegLiveFrame frame;
    frame.id = obj.id;
    frame.model = obj.model;
    std::memcpy(frame.at, obj.at, sizeof frame.at);
    frame.broken = (obj.state & pools::kBroken) != 0;
    frame.joint_count = obj.joint_count;
    frame.joints_3x4 = mats;
    g_rec_log.Look(seconds, frame);
  }
}

void PruneBefore(double cutoff_s) {
  std::lock_guard<std::mutex> lock(g_rec_mutex);
  if (!g_recording) return;
  g_rec_log.PruneBefore(cutoff_s);
}

std::vector<RecordedVegetation> SnapshotRecording(double from_s) {
  std::lock_guard<std::mutex> lock(g_rec_mutex);
  if (!g_recording) return {};
  VegetationLog copy = g_rec_log;
  copy.PruneBefore(from_s);
  return copy.Kept();
}

std::vector<RecordedVegetation> EndRecording() {
  std::lock_guard<std::mutex> lock(g_rec_mutex);
  g_recording = false;
  std::vector<RecordedVegetation> kept = g_rec_log.Kept();
  if (!kept.empty()) {
    log::Line("vegetation: captured %zu interacted plant(s) (%zu candidate(s) tracked)", kept.size(), g_rec_log.tracked());
  }
  g_rec_log.Clear();
  return kept;
}

void Keep(const Shot& shot, double frame) {
  if (shot.vegetation.empty()) {
    if (!g_held.empty()) GiveBack();
    g_live_applied.store(0, std::memory_order_relaxed);
    return;
  }

  ++g_veg_keep_tick;
  size_t applied_now = 0;
  for (const WorldVegetation& veg : shot.vegetation) {
    if (!HasVegetation(shot, veg)) continue;
    const VegPoseNow want = VegetationAt(veg, frame);

    // O(1) direct pool-slot lookup first (OPT-02), falling back to full Store 4 scan at most 2 Hz on miss.
    pools::VegObject live;
    bool found_live = false;
    PlantSlotCache& slot = g_slot_cache[PlantKeyOf(veg)];
    if (slot.number != 0 && pools::ReadVegetationByNumber(slot.number, &live) &&
        live.model == veg.model && (veg.id == 0 || live.id == veg.id)) {
      const float dx = live.at[0] - veg.at[0], dy = live.at[1] - veg.at[1], dz = live.at[2] - veg.at[2];
      if (dx * dx + dy * dy + dz * dz <= kVegMatchRadius * kVegMatchRadius) {
        found_live = true;
      }
    }
    if (!found_live) {
      slot.number = 0;
      if (slot.last_miss_tick != 0 && g_veg_keep_tick - slot.last_miss_tick < 30u) continue;
      if (!pools::FindVegetation(veg.id, veg.model, veg.at, kVegMatchRadius, &live)) {
        slot.last_miss_tick = g_veg_keep_tick;
        continue;
      }
      slot.number = live.number;
      slot.last_miss_tick = 0;
    }

    HeldPlant& held = g_held[live.number];
    held.number = live.number;

    const uint64_t branch_hash = want.active ? HashBranches(want.branches) : 0ull;
    const bool live_broken = (live.state & pools::kBroken) != 0 || held.applied_broken;
    const bool damage_clean = (live_broken == want.broken) && (held.applied_mask == want.broken_mask);
    if (damage_clean && held.skeleton != 0 &&
        ((want.active && held.we_bent && held.last_branches_hash == branch_hash) || (!want.active && !held.we_bent))) {
      if (held.we_bent) ++applied_now;
      continue;
    }

    const uint64_t live_mask = ReadLiveBrokenMask(live) | held.applied_mask;
    const VegDamageAction action = PlanVegetationDamage(live_broken, live_mask, want.broken, want.broken_mask);

    if (action == VegDamageAction::RestoreIntact) {
      const natives::Entity obj = live.entity.valid() ? live.entity : pools::ReferenceTo(live.number);
      if (obj.valid() && game::Exists(obj)) {
        natives::Call(kFixObjectFragment, natives::Args().E(obj));
        held.skeleton = 0;
        held.rest_local.clear();
        held.applied_broken = false;
        held.applied_mask = 0;
        held.last_branches_hash = 0;
        g_restores.fetch_add(1, std::memory_order_relaxed);
        // Re-read after restoring intact.
        pools::ReadVegetationByNumber(live.number, &live);
      }
    } else if (action == VegDamageAction::ApplyDamage) {
      const natives::Entity obj = live.entity.valid() ? live.entity : pools::ReferenceTo(live.number);
      if (obj.valid() && game::Exists(obj)) {
        natives::Call(kSetDisableBreaking, natives::Args().E(obj).B(false));
        natives::Call(kSetDisableFragDamage, natives::Args().E(obj).B(false));
        natives::Call(kActivatePhysics, natives::Args().E(obj));
        const uint64_t missing = want.broken_mask & ~live_mask;
        if (missing != 0) {
          for (int b = 0; b < static_cast<int>(kMaxVegJoints); ++b) {
            if (((missing >> b) & 1ull) != 0) natives::Call(kDamagePiece, natives::Args().E(obj).I(b));
          }
        } else if (want.broken && !live_broken) {
          natives::Call(kDamagePiece, natives::Args().E(obj).I(0));
        }
        held.applied_broken = want.broken;
        held.applied_mask = want.broken_mask;
        held.last_branches_hash = 0;
        g_damages.fetch_add(1, std::memory_order_relaxed);
        pools::ReadVegetationByNumber(live.number, &live);
      }
    }

    if (want.active) {
      // Wake up dormant plant physics/skeleton so branch transforms apply visibly.
      if (!live.body) {
        const natives::Entity obj = live.entity.valid() ? live.entity : pools::ReferenceTo(live.number);
        if (obj.valid() && game::Exists(obj)) {
          natives::Call(kActivatePhysics, natives::Args().E(obj));
          pools::ReadVegetationByNumber(live.number, &live);
        }
      }
      if (ApplyPoseToLive(live, want.branches, &held)) {
        held.we_bent = true;
        held.last_frame = frame;
        held.last_branches_hash = branch_hash;
        ++applied_now;
        g_poses_written.fetch_add(1, std::memory_order_relaxed);
      }
    } else if (held.we_bent) {
      // Plant returned to intact rest pose: restore identity joints + cached rest skeleton slots.
      ApplyPoseToLive(live, {}, &held);
      held.we_bent = false;
      held.last_branches_hash = 0;
    }
  }
  g_live_applied.store(applied_now, std::memory_order_relaxed);
}

void GiveBack() {
  for (auto& [number, held] : g_held) {
    pools::VegObject live;
    if (!pools::ReadVegetationByNumber(number, &live)) continue;
    if (held.applied_broken || held.applied_mask != 0) {
      const natives::Entity obj = live.entity.valid() ? live.entity : pools::ReferenceTo(number);
      if (obj.valid() && game::Exists(obj)) natives::Call(kFixObjectFragment, natives::Args().E(obj));
    } else if (held.we_bent) {
      ApplyPoseToLive(live, {}, &held);
    }
  }
  g_held.clear();
  g_slot_cache.clear();
  g_live_applied.store(0, std::memory_order_relaxed);
}

bool TestBend(uint32_t number, float angle_deg, std::string* info) {
  pools::VegObject live;
  if (!pools::ReadVegetationByNumber(number, &live)) {
    if (info) *info = "object not found in Store 4";
    return false;
  }
  if (!live.body) {
    const natives::Entity obj = live.entity.valid() ? live.entity : pools::ReferenceTo(number);
    if (obj.valid() && game::Exists(obj)) {
      natives::Call(kActivatePhysics, natives::Args().E(obj));
      pools::ReadVegetationByNumber(number, &live);
    }
  }
  HeldPlant& held = g_held[live.number];
  held.number = live.number;
  const float rad = angle_deg * 3.1415926535f / 180.0f;
  const float s = std::sin(rad * 0.5f), c = std::cos(rad * 0.5f);
  std::vector<VegBranchDelta> deltas;
  const uint32_t cnt = live.joint_count > 0 ? std::min<uint32_t>(live.joint_count, kMaxVegJoints) : 16u;
  for (uint32_t i = 1; i < cnt; ++i) {
    VegBranchDelta d;
    d.bone = static_cast<uint16_t>(i);
    d.turn[0] = s;
    d.turn[1] = 0.0f;
    d.turn[2] = 0.0f;
    d.turn[3] = c;
    deltas.push_back(d);
  }
  const bool ok = ApplyPoseToLive(live, deltas, &held);
  if (ok) held.we_bent = true;
  if (info) {
    char buf[256];
    std::snprintf(buf, sizeof buf, "num=%u body=0x%llX frag=0x%llX joints=%u skel=0x%llX applied=%s",
                  live.number, static_cast<unsigned long long>(live.body), static_cast<unsigned long long>(live.frag),
                  live.joint_count, static_cast<unsigned long long>(SkeletonFromFrag(live.frag)), ok ? "true" : "false");
    *info = buf;
  }
  return ok;
}

bool TestFix(uint32_t number, std::string* info) {
  const natives::Entity obj = pools::ReferenceTo(number);
  if (!obj.valid() || !game::Exists(obj)) {
    if (info) *info = "object reference unavailable";
    return false;
  }
  natives::Call(kFixObjectFragment, natives::Args().E(obj));
  g_held.erase(number);
  if (info) *info = "FIX_OBJECT_FRAGMENT called";
  return true;
}

State Get() {
  State s;
  {
    std::lock_guard<std::mutex> lock(g_rec_mutex);
    s.recording = g_recording;
    s.rec_tracked = g_rec_log.tracked();
    s.rec_active = g_rec_log.active();
  }
  s.live_applied = g_live_applied.load(std::memory_order_relaxed);
  s.restores = g_restores.load(std::memory_order_relaxed);
  s.damages = g_damages.load(std::memory_order_relaxed);
  s.poses_written = g_poses_written.load(std::memory_order_relaxed);
  return s;
}

}  // namespace gta6d::vegetation
