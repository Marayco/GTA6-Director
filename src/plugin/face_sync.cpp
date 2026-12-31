#include "plugin/face_sync.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

#include "core/health.h"
#include "plugin/game_clock.h"
#include "plugin/log.h"
#include "plugin/routines.h"

namespace gta6d::face_sync {
namespace {

enum Stage : int { kCloth = 0, kPose = 1, kShape = 2, kStages = 3 };

// Build 1.0.2.1 facial expression channel kinds inside crFrameData track table.
constexpr uint32_t kFacialKindPrimary = 0x364D3BDBu;
constexpr uint32_t kFacialKindSecondary = 0x833288FBu;
constexpr uint16_t kUnmapped = 0xFFFFu;

// Pose job: +0x28 frame, +0x30 skeleton/pose state, +0x40 component+0xB0.
constexpr routines::Routine kPoseJob{
    "face pose job", 0x048AB3F0,
    {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48,
     0x8B, 0x41, 0x40, 0x48, 0x8B, 0x71, 0x28, 0x48, 0x8B, 0x59, 0x30, 0x48}};
// Close-up facial shaping pass right before draw: arg2=thing (+0x80->+0x40 = skeleton), arg3=frame {floats*, layout*}.
constexpr routines::Routine kFaceShape{
    "face shape", 0x0001C990,
    {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53,
     0x48, 0x81, 0xEC, 0xE8, 0x00, 0x00, 0x00, 0x48, 0x8D, 0xAC, 0x24, 0x80}};

using PoseJobFn = uint64_t (*)(uint8_t* job);
using FaceShapeFn = uint64_t (*)(uint64_t, const uint8_t*, const uint8_t*, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

uint64_t OnPoseJob(uint8_t* job);
uint64_t OnFaceShape(uint64_t a, const uint8_t* thing, const uint8_t* frame_obj, uint64_t d, uint64_t e, uint64_t f,
                     uint64_t g, uint64_t h);

routines::Site g_pose_site(kPoseJob, reinterpret_cast<void*>(&OnPoseJob), &game_clock::WorldSeconds);
routines::Site g_shape_site(kFaceShape, reinterpret_cast<void*>(&OnFaceShape), &game_clock::WorldSeconds);

struct LayoutTrack {
  uint32_t id = 0;
  uint16_t offset = 0;
  uint8_t floats = 0;
  uint8_t second = 0;
};

struct Slot {
  std::atomic<uintptr_t> skeleton{0};
  std::atomic_flag busy = ATOMIC_FLAG_INIT;
  bool drive = false;
  int close_ttl = 0;   // capture: prefer Shape stage while close-up face shaping is active

  uint64_t layout_sig[kStages] = {};
  bool layout_ready[kStages] = {};
  size_t layout_count[kStages] = {};
  LayoutTrack layout_tracks[kStages][kFaceMaxChannels] = {};
  uint16_t map_from[kStages][kFaceMaxChannels] = {};   // playback: offset into `values` or kUnmapped

  size_t id_count = 0;
  size_t val_count = 0;
  FaceChannelId ids[kFaceMaxChannels] = {};
  uint16_t values[kFaceMaxFloats] = {};
  uint32_t serial = 0;
};

Slot g_slots[kMaxSlots];
std::atomic<int> g_bound_total{0};
std::atomic<bool> g_fault[kStages]{};
std::atomic<uint64_t> g_read[kStages]{};
std::atomic<uint64_t> g_written[kStages]{};
std::atomic<uint64_t> g_busy{0};

bool TryLock(Slot& s) {
  if (!s.busy.test_and_set(std::memory_order_acquire)) return true;
  g_busy.fetch_add(1, std::memory_order_relaxed);
  return false;
}
void LockSpin(Slot& s) {
  while (s.busy.test_and_set(std::memory_order_acquire)) SwitchToThread();
}
void Unlock(Slot& s) { s.busy.clear(std::memory_order_release); }

template <class T>
T ReadMem(const uint8_t* p, size_t off) {
  T v;
  std::memcpy(&v, p + off, sizeof(T));
  return v;
}

size_t ScanFacialLayout(const uint8_t* layout, LayoutTrack* out) {
  const uint8_t* table = ReadMem<const uint8_t*>(layout, 0x00);
  const uint32_t count = ReadMem<uint32_t>(layout, 0x30);
  const uint32_t floats = ReadMem<uint32_t>(layout, 0x34) / 4u;
  if (!table || count == 0 || count > 65536u || floats == 0 || floats > 65536u) return 0;
  size_t found = 0;
  for (uint32_t i = 0; i < count && found < kFaceMaxChannels; ++i) {
    const uint8_t* entry = table + static_cast<size_t>(i) * 12u;
    const uint64_t key = ReadMem<uint64_t>(entry, 0);
    const uint32_t kind = static_cast<uint32_t>(key >> 32);
    if (kind != kFacialKindPrimary && kind != kFacialKindSecondary) continue;
    const uint8_t type = entry[8];
    const uint8_t width = type == 4 ? 1u : type == 3 ? 2u : 0u;
    const uint16_t offset = ReadMem<uint16_t>(entry, 10);
    if (width == 0 || static_cast<uint32_t>(offset) + width > floats) continue;
    out[found++] = {static_cast<uint32_t>(key), offset, width, static_cast<uint8_t>(kind == kFacialKindSecondary)};
  }
  return found;
}

void RebuildMap(Slot& s, int stage) {
  const size_t n = s.layout_count[stage];
  for (size_t i = 0; i < n; ++i) {
    s.map_from[stage][i] = kUnmapped;
    const LayoutTrack& tr = s.layout_tracks[stage][i];
    size_t val_off = 0;
    for (size_t j = 0; j < s.id_count; ++j) {
      const FaceChannelId& rec = s.ids[j];
      if (rec.id == tr.id && rec.second == tr.second && rec.floats == tr.floats) {
        if (val_off + tr.floats <= kFaceMaxFloats) s.map_from[stage][i] = static_cast<uint16_t>(val_off);
        break;
      }
      val_off += rec.floats;
    }
  }
}

void ProcessFrameGuarded(Slot& s, float* frame, const uint8_t* layout, int stage) {
  __try {
    const uint64_t sig = ReadMem<uint64_t>(layout, 0x28);
    if (!s.layout_ready[stage] || s.layout_sig[stage] != sig) {
      s.layout_sig[stage] = sig;
      s.layout_count[stage] = ScanFacialLayout(layout, s.layout_tracks[stage]);
      s.layout_ready[stage] = true;
      if (s.drive) RebuildMap(s, stage);
    }
    const size_t n = s.layout_count[stage];
    if (n == 0) return;

    if (!s.drive) {
      // Capture mode: Shape stage has highest priority (close-up rig), then Pose, then Cloth.
      if (stage == kCloth && routines::In(g_pose_site)) return;
      if (stage == kShape) {
        s.close_ttl = 8;
      } else if (s.close_ttl > 0) {
        --s.close_ttl;
        return;
      }
      size_t at = 0;
      size_t written_ids = 0;
      for (size_t i = 0; i < n; ++i) {
        const LayoutTrack& tr = s.layout_tracks[stage][i];
        if (at + tr.floats > kFaceMaxFloats) break;
        s.ids[written_ids++] = {tr.id, tr.floats, tr.second};
        for (uint8_t f = 0; f < tr.floats; ++f) s.values[at++] = FacePackFloat(frame[tr.offset + f]);
      }
      s.id_count = written_ids;
      s.val_count = at;
      ++s.serial;
      g_read[stage].fetch_add(1, std::memory_order_relaxed);
      return;
    }

    // Playback mode: apply mapped facial channels into the animation frame buffer.
    if (s.id_count == 0 || s.val_count == 0) return;
    for (size_t i = 0; i < n; ++i) {
      const uint16_t src = s.map_from[stage][i];
      if (src == kUnmapped) continue;
      const LayoutTrack& tr = s.layout_tracks[stage][i];
      if (static_cast<size_t>(src) + tr.floats > s.val_count) continue;
      for (uint8_t f = 0; f < tr.floats; ++f) {
        const uint16_t packed = s.values[src + f];
        if (packed == kFaceUnset) continue;
        const float v = FaceUnpackFloat(packed);
        std::memcpy(frame + tr.offset + f, &v, sizeof(float));
      }
    }
    g_written[stage].fetch_add(1, std::memory_order_relaxed);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_fault[stage].store(true, std::memory_order_relaxed);
  }
}

void DispatchToSkeleton(uintptr_t skeleton, float* frame, const uint8_t* layout, int stage) {
  for (Slot& s : g_slots) {
    if (s.skeleton.load(std::memory_order_acquire) != skeleton) continue;
    if (!TryLock(s)) return;
    if (s.skeleton.load(std::memory_order_acquire) == skeleton) ProcessFrameGuarded(s, frame, layout, stage);
    Unlock(s);
    return;
  }
}

struct FrameHit {
  uintptr_t skeleton = 0;
  float* frame = nullptr;
  const uint8_t* layout = nullptr;
};

bool HasSkeletonBound(uintptr_t skeleton) {
  if (!skeleton) return false;
  for (const Slot& s : g_slots) {
    if (s.skeleton.load(std::memory_order_relaxed) == skeleton) return true;
  }
  return false;
}

bool ExtractClothGuarded(const uint8_t* job, FrameHit* out) {
  __try {
    out->frame = ReadMem<float*>(job, 0x28);
    out->layout = ReadMem<const uint8_t*>(job, 0x30);
    const uint8_t* comp = ReadMem<const uint8_t*>(job, 0x38);
    const uint8_t* body = comp ? ReadMem<const uint8_t*>(comp, 0x98) : nullptr;
    const uint8_t* pose = body ? ReadMem<const uint8_t*>(body, 0x80) : nullptr;
    out->skeleton = pose ? ReadMem<uintptr_t>(pose, 0x40) : 0;
    return out->frame && out->layout && out->skeleton && HasSkeletonBound(out->skeleton);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_fault[kCloth].store(true, std::memory_order_relaxed);
    return false;
  }
}

bool ExtractPoseGuarded(const uint8_t* job, FrameHit* out) {
  __try {
    out->frame = ReadMem<float*>(job, 0x28);
    out->skeleton = ReadMem<uintptr_t>(job, 0x30);
    const uint8_t* inside = ReadMem<const uint8_t*>(job, 0x40);
    if (!out->frame || !out->skeleton || !inside || !HasSkeletonBound(out->skeleton)) return false;
    const uint8_t* comp = inside - 0xB0;
    const uint8_t* body = ReadMem<const uint8_t*>(comp, 0x98);
    const uint8_t* pose = body ? ReadMem<const uint8_t*>(body, 0x80) : nullptr;
    if (!pose || ReadMem<uintptr_t>(pose, 0x40) != out->skeleton) return false;
    out->layout = comp + 8;
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_fault[kPose].store(true, std::memory_order_relaxed);
    return false;
  }
}

bool ExtractShapeGuarded(const uint8_t* thing, const uint8_t* frame_obj, FrameHit* out) {
  __try {
    const uint8_t* pose = thing ? ReadMem<const uint8_t*>(thing, 0x80) : nullptr;
    out->skeleton = pose ? ReadMem<uintptr_t>(pose, 0x40) : 0;
    if (!out->skeleton || !frame_obj || !HasSkeletonBound(out->skeleton)) return false;
    out->frame = ReadMem<float*>(frame_obj, 0x00);
    out->layout = ReadMem<const uint8_t*>(frame_obj, 0x08);
    return out->frame && out->layout;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_fault[kShape].store(true, std::memory_order_relaxed);
    return false;
  }
}

uint64_t OnPoseJob(uint8_t* job) {
  const routines::Passing<PoseJobFn> pass(&g_pose_site);
  if (!pass.admitted()) return pass.AtItsAddress()(job);
  if (job && g_bound_total.load(std::memory_order_acquire) > 0 && !g_fault[kPose].load(std::memory_order_relaxed)) {
    FrameHit hit;
    if (ExtractPoseGuarded(job, &hit)) DispatchToSkeleton(hit.skeleton, hit.frame, hit.layout, kPose);
  }
  return pass.Original()(job);
}

uint64_t OnFaceShape(uint64_t a, const uint8_t* thing, const uint8_t* frame_obj, uint64_t d, uint64_t e, uint64_t f,
                     uint64_t g, uint64_t h) {
  const routines::Passing<FaceShapeFn> pass(&g_shape_site);
  if (!pass.admitted()) return pass.AtItsAddress()(a, thing, frame_obj, d, e, f, g, h);
  if (g_bound_total.load(std::memory_order_acquire) > 0 && !g_fault[kShape].load(std::memory_order_relaxed)) {
    FrameHit hit;
    if (ExtractShapeGuarded(thing, frame_obj, &hit)) DispatchToSkeleton(hit.skeleton, hit.frame, hit.layout, kShape);
  }
  return pass.Original()(a, thing, frame_obj, d, e, f, g, h);
}

}  // namespace

bool HookIn(std::string* why) {
  std::string pose_why, shape_why;
  const bool pose_was = routines::In(g_pose_site);
  const bool shape_was = routines::In(g_shape_site);
  const bool pose_ok = routines::PutIn(&g_pose_site, &pose_why);
  const bool shape_ok = routines::PutIn(&g_shape_site, &shape_why);
  if ((pose_ok && !pose_was) || (shape_ok && !shape_was)) {
    log::Line("face sync: hooks active (pose=%s, shape=%s)", pose_ok ? "ok" : pose_why.c_str(),
              shape_ok ? "ok" : shape_why.c_str());
  }
  if (!pose_ok && !shape_ok) {
    if (why) *why = !pose_why.empty() ? pose_why : shape_why;
    return false;
  }
  return true;
}

bool Remove() {
  UnbindAll(false);
  const bool a = routines::TakeOut(&g_pose_site);
  const bool b = routines::TakeOut(&g_shape_site);
  return a && b;
}

bool Active() { return g_bound_total.load(std::memory_order_acquire) > 0; }

void OnClothJob(uintptr_t job) {
  if (!job || g_bound_total.load(std::memory_order_acquire) <= 0 || g_fault[kCloth].load(std::memory_order_relaxed)) return;
  FrameHit hit;
  if (ExtractClothGuarded(reinterpret_cast<const uint8_t*>(job), &hit)) {
    DispatchToSkeleton(hit.skeleton, hit.frame, hit.layout, kCloth);
  }
}

int Bind(uintptr_t skeleton, bool drive) {
  if (!skeleton) return -1;
  // Reuse an existing slot if this skeleton is already bound in the same direction.
  for (int i = 0; i < kMaxSlots; ++i) {
    Slot& s = g_slots[i];
    if (s.skeleton.load(std::memory_order_relaxed) == skeleton && s.drive == drive) return i;
  }
  for (int i = 0; i < kMaxSlots; ++i) {
    Slot& s = g_slots[i];
    if (s.skeleton.load(std::memory_order_relaxed) != 0) continue;
    LockSpin(s);
    if (s.skeleton.load(std::memory_order_relaxed) != 0) {
      Unlock(s);
      continue;
    }
    s.drive = drive;
    s.close_ttl = 0;
    for (int st = 0; st < kStages; ++st) {
      s.layout_ready[st] = false;
      s.layout_count[st] = 0;
      s.layout_sig[st] = 0;
    }
    s.id_count = 0;
    s.val_count = 0;
    s.serial = 0;
    s.skeleton.store(skeleton, std::memory_order_release);
    g_bound_total.fetch_add(1, std::memory_order_acq_rel);
    Unlock(s);
    return i;
  }
  return -1;
}

void Unbind(int slot) {
  if (slot < 0 || slot >= kMaxSlots) return;
  Slot& s = g_slots[slot];
  LockSpin(s);
  if (s.skeleton.exchange(0, std::memory_order_acq_rel) != 0) {
    g_bound_total.fetch_sub(1, std::memory_order_acq_rel);
  }
  s.id_count = 0;
  s.val_count = 0;
  Unlock(s);
}

void UnbindAll(bool drive_only) {
  for (int i = 0; i < kMaxSlots; ++i) {
    Slot& s = g_slots[i];
    if (s.skeleton.load(std::memory_order_relaxed) == 0) continue;
    LockSpin(s);
    if (s.skeleton.load(std::memory_order_relaxed) != 0 && (!drive_only || s.drive)) {
      s.skeleton.store(0, std::memory_order_release);
      s.id_count = 0;
      s.val_count = 0;
      g_bound_total.fetch_sub(1, std::memory_order_acq_rel);
    }
    Unlock(s);
  }
}

bool ReadCaptured(int slot, FaceChannelId* ids_out, size_t* id_count_out, uint16_t* vals_out, size_t* val_count_out,
                  uint32_t* serial_io) {
  if (slot < 0 || slot >= kMaxSlots || !ids_out || !id_count_out || !vals_out || !val_count_out || !serial_io) return false;
  Slot& s = g_slots[slot];
  if (s.skeleton.load(std::memory_order_acquire) == 0 || s.drive) return false;
  if (!TryLock(s)) return false;
  bool updated = false;
  if (s.skeleton.load(std::memory_order_relaxed) != 0 && !s.drive && s.serial != *serial_io && s.id_count > 0 &&
      s.val_count > 0) {
    *serial_io = s.serial;
    *id_count_out = s.id_count;
    *val_count_out = s.val_count;
    std::memcpy(ids_out, s.ids, s.id_count * sizeof(FaceChannelId));
    std::memcpy(vals_out, s.values, s.val_count * sizeof(uint16_t));
    updated = true;
  }
  Unlock(s);
  return updated;
}

void WritePlayback(int slot, const FaceChannelId* ids, size_t id_count, const uint16_t* vals, size_t val_count) {
  if (slot < 0 || slot >= kMaxSlots || !ids || !vals || id_count == 0 || val_count == 0) return;
  const size_t n_ids = std::min(id_count, kFaceMaxChannels);
  const size_t n_vals = std::min(val_count, kFaceMaxFloats);
  Slot& s = g_slots[slot];
  if (s.skeleton.load(std::memory_order_acquire) == 0 || !s.drive) return;
  LockSpin(s);
  if (s.skeleton.load(std::memory_order_relaxed) != 0 && s.drive) {
    const bool same_ids = s.id_count == n_ids && std::memcmp(s.ids, ids, n_ids * sizeof(FaceChannelId)) == 0;
    std::memcpy(s.values, vals, n_vals * sizeof(uint16_t));
    s.val_count = n_vals;
    if (!same_ids) {
      std::memcpy(s.ids, ids, n_ids * sizeof(FaceChannelId));
      s.id_count = n_ids;
      for (int st = 0; st < kStages; ++st) {
        if (s.layout_ready[st]) RebuildMap(s, st);
      }
    }
  }
  Unlock(s);
}

State Get() {
  State out;
  out.pose_hooked = routines::In(g_pose_site);
  out.shape_hooked = routines::In(g_shape_site);
  for (int st = 0; st < kStages; ++st) {
    out.faulted[st] = g_fault[st].load(std::memory_order_relaxed);
    out.read[st] = g_read[st].load(std::memory_order_relaxed);
    out.written[st] = g_written[st].load(std::memory_order_relaxed);
  }
  out.busy = g_busy.load(std::memory_order_relaxed);
  for (const Slot& s : g_slots) {
    if (s.skeleton.load(std::memory_order_relaxed) != 0) {
      if (s.drive) ++out.bound_playback;
      else ++out.bound_capture;
    }
  }
  return out;
}

}  // namespace gta6d::face_sync
