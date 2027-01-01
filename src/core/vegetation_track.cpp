#include "core/vegetation_track.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

#include "core/scenery_watch.h"

namespace gta6d {
namespace {

void NormalizeQuat(float q[4]) {
  const float n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
  if (n > 1e-6f && std::isfinite(n)) {
    const float inv = 1.0f / n;
    for (int i = 0; i < 4; ++i) q[i] *= inv;
  } else {
    q[0] = q[1] = q[2] = 0.0f;
    q[3] = 1.0f;
  }
  if (q[3] < 0.0f) {
    for (int i = 0; i < 4; ++i) q[i] = -q[i];
  }
}

float QuatAngle(const float a[4], const float b[4]) {
  float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
  dot = std::clamp(std::fabs(dot), 0.0f, 1.0f);
  return 2.0f * std::acos(dot);
}

void SlerpQuat(const float a[4], const float b[4], float t, float out[4]) {
  float bx = b[0], by = b[1], bz = b[2], bw = b[3];
  float dot = a[0] * bx + a[1] * by + a[2] * bz + a[3] * bw;
  if (dot < 0.0f) {
    dot = -dot;
    bx = -bx;
    by = -by;
    bz = -bz;
    bw = -bw;
  }
  if (dot > 0.9995f) {
    out[0] = a[0] + (bx - a[0]) * t;
    out[1] = a[1] + (by - a[1]) * t;
    out[2] = a[2] + (bz - a[2]) * t;
    out[3] = a[3] + (bw - a[3]) * t;
    NormalizeQuat(out);
    return;
  }
  const float theta = std::acos(std::clamp(dot, -1.0f, 1.0f));
  const float sin_theta = std::sin(theta);
  const float wa = std::sin((1.0f - t) * theta) / sin_theta;
  const float wb = std::sin(t * theta) / sin_theta;
  out[0] = a[0] * wa + bx * wb;
  out[1] = a[1] * wa + by * wb;
  out[2] = a[2] * wa + bz * wb;
  out[3] = a[3] * wa + bw * wb;
  NormalizeQuat(out);
}

bool SameOwner(const Shot& shot, int by) {
  if (by == 0) return false;
  return std::any_of(shot.items.begin(), shot.items.end(), [by](const Item& item) { return item.id == by; });
}

uint64_t PlantHash(uint64_t id, uint64_t model, const float at[3]) {
  if (id != 0) return id;
  // Quantise world position to 0.5 m grid combined with model hash.
  const auto qx = static_cast<uint64_t>(static_cast<int64_t>(std::llround(at[0] * 2.0)));
  const auto qy = static_cast<uint64_t>(static_cast<int64_t>(std::llround(at[1] * 2.0)));
  const auto qz = static_cast<uint64_t>(static_cast<int64_t>(std::llround(at[2] * 2.0)));
  uint64_t h = model ^ 0x9E3779B97F4A7C15ull;
  h ^= qx * 0xBF58476D1CE4E5B9ull;
  h = (h ^ (h >> 30)) * 0x94D049BB133111EBull;
  h ^= qy * 0x9E3779B97F4A7C15ull;
  h = (h ^ (h >> 27)) * 0xBF58476D1CE4E5B9ull;
  h ^= qz * 0x94D049BB133111EBull;
  return h ? h : 1ull;
}

float Dist3(const float a[3], const float b[3]) {
  return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

bool BranchesDiffer(const std::vector<VegBranchDelta>& a, const std::vector<VegBranchDelta>& b) {
  static constexpr float kIdent[4] = {0, 0, 0, 1};
  size_t ia = 0, ib = 0;
  while (ia < a.size() || ib < b.size()) {
    const bool has_a = ia < a.size() && (ib == b.size() || a[ia].bone <= b[ib].bone);
    const bool has_b = ib < b.size() && (ia == a.size() || b[ib].bone <= a[ia].bone);
    const VegBranchDelta* pa = has_a ? &a[ia++] : nullptr;
    const VegBranchDelta* pb = has_b ? &b[ib++] : nullptr;
    const bool ba = pa && pa->broken;
    const bool bb = pb && pb->broken;
    if (ba != bb) return true;
    const float* qa = pa ? pa->turn : kIdent;
    const float* qb = pb ? pb->turn : kIdent;
    if (QuatAngle(qa, qb) > kVegBranchAngleStep) return true;
    const float sa[3] = {pa ? pa->shift[0] : 0.0f, pa ? pa->shift[1] : 0.0f, pa ? pa->shift[2] : 0.0f};
    const float sb[3] = {pb ? pb->shift[0] : 0.0f, pb ? pb->shift[1] : 0.0f, pb ? pb->shift[2] : 0.0f};
    if (Dist3(sa, sb) > kVegBranchShiftStep) return true;
  }
  return false;
}

bool IsBranchRest(const VegBranchDelta& d) {
  if (d.broken) return false;
  static constexpr float kIdent[4] = {0, 0, 0, 1};
  if (QuatAngle(d.turn, kIdent) > kVegBranchAngleMin) return false;
  if (std::hypot(d.shift[0], d.shift[1], d.shift[2]) > kVegBranchShiftMin) return false;
  return true;
}

}  // namespace

bool DecomposeVegJoint(const float m[12], uint16_t bone, VegBranchDelta* out, bool* is_rest) {
  if (!m || !out) return false;
  for (int i = 0; i < 12; ++i) {
    if (!std::isfinite(m[i])) return false;
  }
  *out = VegBranchDelta{};
  out->bone = bone;
  float size = 0.0f;
  for (int i = 0; i < 12; ++i) {
    if (i % 4 == 3) continue;
    size += std::fabs(m[i]);
  }
  if (size < 0.5f) {
    out->broken = true;
    if (is_rest) *is_rest = false;
    return true;
  }
  const float tx = m[3], ty = m[7], tz = m[11];
  const float shifted = std::hypot(tx, ty, tz);
  if (!(size > 2.7f && size < 5.5f && shifted < kSceneryFarthest)) return false;

  // Row-major 3x3 rotation matrix R = [r00 r01 r02; r10 r11 r12; r20 r21 r22].
  const float r00 = m[0], r01 = m[1], r02 = m[2];
  const float r10 = m[4], r11 = m[5], r12 = m[6];
  const float r20 = m[8], r21 = m[9], r22 = m[10];
  const float trace = r00 + r11 + r22;
  float q[4] = {0, 0, 0, 1};
  if (trace > 0.0f) {
    const float s = 2.0f * std::sqrt(std::max(1e-8f, trace + 1.0f));
    q[3] = 0.25f * s;
    q[0] = (r21 - r12) / s;
    q[1] = (r02 - r20) / s;
    q[2] = (r10 - r01) / s;
  } else if (r00 > r11 && r00 > r22) {
    const float s = 2.0f * std::sqrt(std::max(1e-8f, 1.0f + r00 - r11 - r22));
    q[3] = (r21 - r12) / s;
    q[0] = 0.25f * s;
    q[1] = (r01 + r10) / s;
    q[2] = (r02 + r20) / s;
  } else if (r11 > r22) {
    const float s = 2.0f * std::sqrt(std::max(1e-8f, 1.0f + r11 - r00 - r22));
    q[3] = (r02 - r20) / s;
    q[0] = (r01 + r10) / s;
    q[1] = 0.25f * s;
    q[2] = (r12 + r21) / s;
  } else {
    const float s = 2.0f * std::sqrt(std::max(1e-8f, 1.0f + r22 - r00 - r11));
    q[3] = (r10 - r01) / s;
    q[0] = (r02 + r20) / s;
    q[1] = (r12 + r21) / s;
    q[2] = 0.25f * s;
  }
  NormalizeQuat(q);
  std::memcpy(out->turn, q, sizeof out->turn);
  out->shift[0] = tx;
  out->shift[1] = ty;
  out->shift[2] = tz;
  out->broken = false;
  if (is_rest) *is_rest = IsBranchRest(*out);
  return true;
}

void ComposeVegJoint(const VegBranchDelta& d, float out[12]) {
  if (!out) return;
  if (d.broken) {
    std::memset(out, 0, 12 * sizeof(float));
    return;
  }
  float q[4] = {d.turn[0], d.turn[1], d.turn[2], d.turn[3]};
  NormalizeQuat(q);
  const float x = q[0], y = q[1], z = q[2], w = q[3];
  const float xx = x * x, yy = y * y, zz = z * z;
  const float xy = x * y, xz = x * z, yz = y * z;
  const float wx = w * x, wy = w * y, wz = w * z;

  out[0] = 1.0f - 2.0f * (yy + zz);
  out[1] = 2.0f * (xy - wz);
  out[2] = 2.0f * (xz + wy);
  out[3] = d.shift[0];

  out[4] = 2.0f * (xy + wz);
  out[5] = 1.0f - 2.0f * (xx + zz);
  out[6] = 2.0f * (yz - wx);
  out[7] = d.shift[1];

  out[8] = 2.0f * (xz - wy);
  out[9] = 2.0f * (yz + wx);
  out[10] = 1.0f - 2.0f * (xx + yy);
  out[11] = d.shift[2];
}

bool ExtractVegBranches(const float* joints_3x4, uint32_t joint_count, std::vector<VegBranchDelta>* out_branches,
                        uint64_t* out_broken_mask) {
  if (!out_branches || !out_broken_mask) return false;
  out_branches->clear();
  *out_broken_mask = 0;
  if (joint_count == 0 || joint_count > kMaxVegJoints || !joints_3x4) return false;
  uint32_t broken_count = 0;
  for (uint32_t i = 0; i < joint_count; ++i) {
    VegBranchDelta d;
    bool rest = false;
    if (!DecomposeVegJoint(joints_3x4 + i * 12, static_cast<uint16_t>(i), &d, &rest)) {
      out_branches->clear();
      *out_broken_mask = 0;
      return false;
    }
    if (d.broken) {
      *out_broken_mask |= (1ull << i);
      ++broken_count;
      out_branches->push_back(d);
    } else if (!rest) {
      out_branches->push_back(d);
    }
  }
  // Reject completely zeroed / uninitialized joint arrays.
  if (broken_count == joint_count) {
    out_branches->clear();
    *out_broken_mask = 0;
    return false;
  }
  return true;
}

void VegetationLog::Look(double seconds, const VegLiveFrame& live) {
  if (!std::isfinite(seconds) || live.model == 0) return;
  if (live.joint_count == 0 || live.joint_count > kMaxVegJoints || !live.joints_3x4) return;
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(live.at[i])) return;
  }

  std::vector<VegBranchDelta> branches;
  uint64_t broken_mask = 0;
  if (!ExtractVegBranches(live.joints_3x4, live.joint_count, &branches, &broken_mask)) return;

  // Match existing tracked plant by persistent map id or by model + nearby world position.
  Tracked* found = nullptr;
  for (Tracked& t : plants_) {
    if (live.id != 0 && t.rec.id == live.id) {
      found = &t;
      break;
    }
    if (live.id == 0 && t.rec.id == 0 && t.rec.model == live.model && Dist3(t.rec.at, live.at) <= kVegMatchRadius) {
      found = &t;
      break;
    }
  }

  const bool non_rest = !branches.empty() || live.broken || broken_mask != 0;
  if (!found) {
    // Do not allocate a tracking slot until the plant is either bent/damaged or we have room.
    if (plants_.size() >= kMostPlants) return;
    if (!non_rest) {
      // Track untouched nearby active plant only lightly so we capture its clean intact baseline
      // immediately before a branch bends or breaks!
      Tracked t;
      t.key_hash = PlantHash(live.id, live.model, live.at);
      t.rec.id = live.id;
      t.rec.model = live.model;
      std::memcpy(t.rec.at, live.at, sizeof t.rec.at);
      t.rec.joints = static_cast<uint16_t>(live.joint_count);
      t.has_last_dmg = true;
      t.last_broken = false;
      t.last_mask = 0;
      t.has_last_pose = true;
      t.last_key_s = seconds;
      plants_.push_back(std::move(t));
      return;
    }
    Tracked t;
    t.key_hash = PlantHash(live.id, live.model, live.at);
    t.rec.id = live.id;
    t.rec.model = live.model;
    std::memcpy(t.rec.at, live.at, sizeof t.rec.at);
    t.rec.joints = static_cast<uint16_t>(live.joint_count);
    plants_.push_back(std::move(t));
    found = &plants_.back();
  }

  // Keep highest seen joint count and valid persistent id.
  if (found->rec.id == 0 && live.id != 0) found->rec.id = live.id;
  if (live.joint_count > found->rec.joints) found->rec.joints = static_cast<uint16_t>(live.joint_count);

  // Separate damage timeline: emit only on damage state transitions.
  const bool dmg_changed = !found->has_last_dmg || found->last_broken != live.broken || found->last_mask != broken_mask;
  if (dmg_changed) {
    if (live.broken || broken_mask != 0 || !found->rec.damage.empty()) {
      found->rec.damage.push_back({seconds, live.broken, broken_mask});
      found->moved_or_damaged = true;
    }
    found->has_last_dmg = true;
    found->last_broken = live.broken;
    found->last_mask = broken_mask;
  }

  // Sparse branch-bone transform timeline: emit only when branches meaningfully change.
  const bool pose_changed = !found->has_last_pose || BranchesDiffer(found->last_branches, branches);
  if (pose_changed && found->rec.keys.size() < kMostKeysPerPlant) {
    if (non_rest) {
      // If the plant was previously seen at rest and has no keys yet, anchor a clean rest key
      // just before the first bend so playback smoothly ramps from rest rather than snapping.
      if (found->rec.keys.empty() && found->has_last_pose && found->last_branches.empty() && found->last_key_s >= 0.0 &&
          found->last_key_s < seconds) {
        found->rec.keys.push_back({found->last_key_s, {}});
      }
      if (found->rec.keys.empty() || seconds - found->rec.keys.back().seconds >= kMinInterval || dmg_changed) {
        found->rec.keys.push_back({seconds, branches});
        found->moved_or_damaged = true;
        found->last_branches = branches;
        found->has_last_pose = true;
        found->last_key_s = seconds;
      }
    } else if (found->moved_or_damaged) {
      // Settled back to rest: record an explicit empty rest keyframe so interpolation returns cleanly.
      if (found->rec.keys.empty() || !found->rec.keys.back().branches.empty()) {
        found->rec.keys.push_back({seconds, {}});
      }
      found->last_branches.clear();
      found->has_last_pose = true;
      found->last_key_s = seconds;
    } else {
      found->last_key_s = seconds;
    }
  } else if (!non_rest && !found->moved_or_damaged) {
    found->last_key_s = seconds;
  }
}

void VegetationLog::PruneBefore(double cutoff_s) {
  for (Tracked& t : plants_) {
    // Preserve latest damage state at or before cutoff_s.
    if (!t.rec.damage.empty()) {
      int keep_idx = -1;
      for (size_t i = 0; i < t.rec.damage.size(); ++i) {
        if (t.rec.damage[i].seconds <= cutoff_s) keep_idx = static_cast<int>(i);
      }
      std::vector<VegRecordedDamage> kept;
      if (keep_idx >= 0) {
        VegRecordedDamage carry = t.rec.damage[static_cast<size_t>(keep_idx)];
        carry.seconds = cutoff_s;
        kept.push_back(carry);
      }
      for (const VegRecordedDamage& ev : t.rec.damage) {
        if (ev.seconds > cutoff_s) kept.push_back(ev);
      }
      t.rec.damage = std::move(kept);
    }
    // Preserve latest branch pose at or before cutoff_s.
    if (!t.rec.keys.empty()) {
      int keep_idx = -1;
      for (size_t i = 0; i < t.rec.keys.size(); ++i) {
        if (t.rec.keys[i].seconds <= cutoff_s) keep_idx = static_cast<int>(i);
      }
      std::vector<VegRecordedKey> kept;
      if (keep_idx >= 0) {
        VegRecordedKey carry = t.rec.keys[static_cast<size_t>(keep_idx)];
        carry.seconds = cutoff_s;
        kept.push_back(std::move(carry));
      }
      for (VegRecordedKey& k : t.rec.keys) {
        if (k.seconds > cutoff_s) kept.push_back(std::move(k));
      }
      t.rec.keys = std::move(kept);
    }
    t.moved_or_damaged = !t.rec.damage.empty() || std::any_of(t.rec.keys.begin(), t.rec.keys.end(), [](const VegRecordedKey& k) {
                           return !k.branches.empty();
                         });
  }
  plants_.erase(std::remove_if(plants_.begin(), plants_.end(),
                               [cutoff_s](const Tracked& t) { return !t.moved_or_damaged && t.last_key_s < cutoff_s; }),
                plants_.end());
}

std::vector<RecordedVegetation> VegetationLog::Kept() const {
  std::vector<RecordedVegetation> out;
  for (const Tracked& t : plants_) {
    if (!t.moved_or_damaged) continue;
    if (t.rec.empty()) continue;
    out.push_back(t.rec);
  }
  return out;
}

size_t VegetationLog::active() const {
  size_t n = 0;
  for (const Tracked& t : plants_) {
    if (t.moved_or_damaged && !t.rec.empty()) ++n;
  }
  return n;
}

void StartLater(std::vector<RecordedVegetation>* veg, double seconds) {
  if (!veg) return;
  for (RecordedVegetation& v : *veg) {
    for (VegRecordedDamage& d : v.damage) d.seconds += seconds;
    for (VegRecordedKey& k : v.keys) k.seconds += seconds;
  }
}

std::vector<WorldVegetation> VegetationOfTake(const std::vector<RecordedVegetation>& veg, int fps, int by) {
  std::vector<WorldVegetation> out;
  if (veg.empty() || fps <= 0) return out;
  out.reserve(veg.size());
  for (const RecordedVegetation& src : veg) {
    if (src.empty() || src.model == 0) continue;
    WorldVegetation dst;
    dst.id = src.id;
    dst.model = src.model;
    std::memcpy(dst.at, src.at, sizeof dst.at);
    dst.joints = src.joints;
    dst.by = by;
    dst.take = by != 0;

    for (const VegRecordedDamage& ev : src.damage) {
      const int frame = std::max(0, static_cast<int>(std::llround(ev.seconds * static_cast<double>(fps))));
      if (!dst.damage.empty() && dst.damage.back().frame == frame) {
        dst.damage.back().broken = ev.broken;
        dst.damage.back().broken_mask = ev.broken_mask;
      } else {
        dst.damage.push_back({frame, ev.broken, ev.broken_mask});
      }
    }
    for (const VegRecordedKey& k : src.keys) {
      const int frame = std::max(0, static_cast<int>(std::llround(k.seconds * static_cast<double>(fps))));
      if (!dst.keys.empty() && dst.keys.back().frame == frame) {
        dst.keys.back().branches = k.branches;
      } else {
        dst.keys.push_back({frame, k.branches});
      }
    }
    if (!dst.damage.empty() || !dst.keys.empty()) out.push_back(std::move(dst));
  }
  return out;
}

int VegetationBy(const Shot& shot, const WorldVegetation& veg) {
  return SameOwner(shot, veg.by) ? veg.by : 0;
}

bool HasVegetation(const Shot& shot, const WorldVegetation& veg) {
  if (veg.model == 0 || (veg.damage.empty() && veg.keys.empty())) return false;
  if (veg.take && veg.by != 0 && !SameOwner(shot, veg.by)) return false;
  return true;
}

bool VegetationSamePlant(const WorldVegetation& a, const WorldVegetation& b) {
  if (a.id != 0 && b.id != 0) return a.id == b.id;
  return a.model == b.model && Dist3(a.at, b.at) <= kVegMatchRadius;
}

VegPoseNow VegetationAt(const WorldVegetation& veg, double frame) {
  VegPoseNow out;
  // 1. Evaluate separate damage state timeline (step function: intact before first event).
  for (const VegDamageEvent& ev : veg.damage) {
    if (static_cast<double>(ev.frame) <= frame + 1e-6) {
      out.broken = ev.broken;
      out.broken_mask = ev.broken_mask;
    } else {
      break;
    }
  }

  // 2. Evaluate sparse branch-bone transforms with SLERP/LERP interpolation.
  if (!veg.keys.empty()) {
    if (frame < static_cast<double>(veg.keys.front().frame)) {
      // Before first recorded interaction key: plant is intact/at rest.
    } else if (frame >= static_cast<double>(veg.keys.back().frame)) {
      out.branches = veg.keys.back().branches;
    } else {
      auto hi = std::upper_bound(veg.keys.begin(), veg.keys.end(), frame,
                                 [](double f, const VegBranchKey& k) { return f < static_cast<double>(k.frame); });
      if (hi == veg.keys.begin()) {
        out.branches = veg.keys.front().branches;
      } else {
        const VegBranchKey& a = *(hi - 1);
        const VegBranchKey& b = *hi;
        const double span = static_cast<double>(b.frame - a.frame);
        const float t = span > 1e-6 ? static_cast<float>(std::clamp((frame - static_cast<double>(a.frame)) / span, 0.0, 1.0)) : 0.0f;

        static constexpr float kIdent[4] = {0, 0, 0, 1};
        size_t ia = 0, ib = 0;
        while (ia < a.branches.size() || ib < b.branches.size()) {
          const bool has_a = ia < a.branches.size() && (ib == b.branches.size() || a.branches[ia].bone <= b.branches[ib].bone);
          const bool has_b = ib < b.branches.size() && (ia == a.branches.size() || b.branches[ib].bone <= a.branches[ia].bone);
          const VegBranchDelta* pa = has_a ? &a.branches[ia++] : nullptr;
          const VegBranchDelta* pb = has_b ? &b.branches[ib++] : nullptr;
          const uint16_t bone = pa ? pa->bone : pb->bone;

          VegBranchDelta d;
          d.bone = bone;
          const bool bit_broken = bone < 64 && ((out.broken_mask >> bone) & 1ull) != 0;
          if (bit_broken || (pa && pa->broken && pb && pb->broken)) {
            d.broken = true;
            out.branches.push_back(d);
            continue;
          }
          // If branch breaks at B (not yet broken at frame), hold A's pose until B.
          if (pb && pb->broken && !(pa && pa->broken)) {
            if (pa) {
              d = *pa;
              d.broken = false;
              out.branches.push_back(d);
            }
            continue;
          }
          const float* qa = (pa && !pa->broken) ? pa->turn : kIdent;
          const float* qb = (pb && !pb->broken) ? pb->turn : kIdent;
          SlerpQuat(qa, qb, t, d.turn);
          for (int k = 0; k < 3; ++k) {
            const float sa = (pa && !pa->broken) ? pa->shift[k] : 0.0f;
            const float sb = (pb && !pb->broken) ? pb->shift[k] : 0.0f;
            d.shift[k] = sa + (sb - sa) * t;
          }
          if (!IsBranchRest(d)) out.branches.push_back(d);
        }
      }
    }
  }

  // Ensure any branch flagged broken in separate damage timeline is represented in branches.
  if (out.broken_mask != 0) {
    for (uint16_t b = 0; b < kMaxVegJoints; ++b) {
      if (((out.broken_mask >> b) & 1ull) == 0) continue;
      auto it = std::lower_bound(out.branches.begin(), out.branches.end(), b,
                                 [](const VegBranchDelta& d, uint16_t bone) { return d.bone < bone; });
      if (it != out.branches.end() && it->bone == b) {
        it->broken = true;
      } else {
        VegBranchDelta d;
        d.bone = b;
        d.broken = true;
        out.branches.insert(it, d);
      }
    }
  }

  out.active = out.broken || out.broken_mask != 0 || !out.branches.empty();
  return out;
}

VegDamageAction PlanVegetationDamage(bool live_broken, uint64_t live_mask, bool want_broken, uint64_t want_mask) {
  // Seeking backwards from damaged -> intact or fewer broken branches requires restoring intact first.
  if ((live_broken && !want_broken) || (live_mask & ~want_mask) != 0) {
    return VegDamageAction::RestoreIntact;
  }
  // Seeking forwards into recorded damage requires reconstructing the missing damage.
  if ((!live_broken && want_broken) || (want_mask & ~live_mask) != 0) {
    return VegDamageAction::ApplyDamage;
  }
  return VegDamageAction::Hold;
}

void TrimVegetation(Shot* shot, int first, int end) {
  if (!shot || first >= end) return;
  std::vector<WorldVegetation> kept;
  for (WorldVegetation& veg : shot->vegetation) {
    // Trim damage timeline, carrying state at `first` if damaged before trim start.
    std::vector<VegDamageEvent> dmg;
    bool had_pre = false;
    VegDamageEvent pre{};
    for (const VegDamageEvent& ev : veg.damage) {
      if (ev.frame <= first) {
        had_pre = true;
        pre = ev;
      } else if (ev.frame < end) {
        dmg.push_back({ev.frame - first, ev.broken, ev.broken_mask});
      }
    }
    if (had_pre && (pre.broken || pre.broken_mask != 0)) {
      dmg.insert(dmg.begin(), {0, pre.broken, pre.broken_mask});
    }

    // Trim branch transform timeline, sampling boundary poses at `first` and `end - 1` if straddling.
    std::vector<VegBranchKey> keys;
    const VegPoseNow at_first = VegetationAt(veg, static_cast<double>(first));
    if (!at_first.branches.empty()) {
      keys.push_back({0, at_first.branches});
    }
    for (const VegBranchKey& k : veg.keys) {
      if (k.frame > first && k.frame < end) {
        keys.push_back({k.frame - first, k.branches});
      }
    }
    if (!keys.empty() && !veg.keys.empty() && veg.keys.back().frame >= end) {
      const VegPoseNow at_end = VegetationAt(veg, static_cast<double>(end - 1));
      const int last_f = end - 1 - first;
      if (keys.back().frame < last_f) keys.push_back({last_f, at_end.branches});
    }

    if (!dmg.empty() || !keys.empty()) {
      veg.damage = std::move(dmg);
      veg.keys = std::move(keys);
      kept.push_back(std::move(veg));
    }
  }
  shot->vegetation = std::move(kept);
}

std::string VegHex64(uint64_t v) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "0x%016llX", static_cast<unsigned long long>(v));
  return buf;
}

bool ParseVegHex64(const std::string& text, uint64_t* out) {
  if (!out || text.empty()) return false;
  char* end = nullptr;
  const unsigned long long val = std::strtoull(text.c_str(), &end, 0);
  if (end == text.c_str() || *end != '\0') return false;
  *out = static_cast<uint64_t>(val);
  return true;
}

}  // namespace gta6d
