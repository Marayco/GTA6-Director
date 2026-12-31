#include "plugin/body_rig.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

#include <kinhook/core/memory.hpp>

#include "plugin/bones.h"

namespace gta6d::body_rig {
namespace {

using kinhook::memory::ReadSafe;

constexpr uintptr_t kGroupCount = 0x14, kGroups = 0x18, kLaterParents = 0x198, kOwnBones = 0x1D0, kAllBones = 0x1D4, kSlots = 0x1D8;
constexpr uintptr_t kGroupIdRoom = 0x18, kGroupHasIds = 0x1C, kGroupIds = 0x20, kGroupRests = 0x28, kGroupParents = 0x40, kGroupBones = 0x6C;
constexpr size_t kSlotFloats = 12;   // a turn, a place and a size of four numbers each
constexpr int kMostSlots = 4096;
constexpr uint32_t kMostIds = 0x4000;

bool GuardedHasGroups(uintptr_t skeleton, const uintptr_t* groups, const uint16_t* counts, size_t count) {
  __try {
    return HasGroups(skeleton, groups, counts, count);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

}  // namespace

bool HasGroups(uintptr_t skeleton, const uintptr_t* groups, const uint16_t* counts, size_t count) {
  if (*reinterpret_cast<const uint32_t*>(skeleton + kGroupCount) != count) return false;
  const uintptr_t* has = reinterpret_cast<const uintptr_t*>(skeleton + kGroups);
  for (size_t i = 0; i < count; ++i) {
    if (has[i] != groups[i] || *reinterpret_cast<const uint16_t*>(groups[i] + kGroupBones) != counts[i]) return false;
  }
  return true;
}

static bool ReadOf(const natives::Entity& ped, bool object, Rig* rig, std::string* why) {
  Rig next;
  next.ped = ped;
  next.object = object;
  if (!(object ? bones::SkeletonOfObject(ped, &next.skeleton, why) : bones::SkeletonOf(ped, &next.skeleton, why))) return false;
  *why = "its skeleton is not built as the ones known";
  uint32_t groups = 0;
  int32_t own = 0, all = 0;
  if (!ReadSafe(next.skeleton + kGroupCount, &groups, 4) || !ReadSafe(next.skeleton + kOwnBones, &own, 4) ||
      !ReadSafe(next.skeleton + kAllBones, &all, 4)) {
    return false;
  }
  if (groups == 0 || groups > kBodyMostGroups || all <= 0 || static_cast<size_t>(all) > kBodyMostBones) return false;
  next.groups.resize(groups);
  if (!ReadSafe(next.skeleton + kGroups, next.groups.data(), groups * sizeof(uintptr_t))) return false;
  for (const uintptr_t group : next.groups) {
    uint16_t count = 0;
    uintptr_t rests = 0;
    if (group < 0x10000 || !ReadSafe(group + kGroupBones, &count, 2) || !ReadSafe(group + kGroupRests, &rests, 8)) return false;
    next.counts.push_back(count);
    if (count == 0) continue;
    const size_t at = next.rest.size();
    if (at + count > static_cast<size_t>(all)) return false;
    next.rest.resize(at + count);
    if (!ReadSafe(rests, next.rest.data() + at, count * sizeof(RestBone))) return false;
    next.layout.groups.push_back({BodyGroupKey(reinterpret_cast<const uint32_t*>(next.rest.data() + at), count, sizeof(RestBone) / 4), count});
  }
  const size_t total = next.rest.size(), first = static_cast<size_t>(own);
  if (own <= 0 || own > next.counts.front()) return false;
  // Numbers that are none would go through every pose made from them.
  for (const RestBone& bone : next.rest) {
    for (int i = 0; i < 3; ++i) {
      if (!std::isfinite(bone.turn[i]) || !std::isfinite(bone.place[i]) || !std::isfinite(bone.size[i])) return false;
    }
    if (!std::isfinite(bone.turn[3])) return false;
  }
  next.parents.assign(total, -1);
  uintptr_t parents = 0, later = 0;
  if (!ReadSafe(next.groups.front() + kGroupParents, &parents, 8) || !parents || !ReadSafe(parents, next.parents.data(), first * 2)) return false;
  if (total > first && (!ReadSafe(next.skeleton + kLaterParents, &later, 8) || !later || !ReadSafe(later, next.parents.data() + first, (total - first) * 2))) {
    std::fill(next.parents.begin() + static_cast<std::ptrdiff_t>(first), next.parents.end(), static_cast<int16_t>(-1));
  }
  if (object) {
    next.parts.assign(total, 0);
    next.hands.assign(total, 0);
    why->clear();
    *rig = std::move(next);
    return true;
  }
  std::string none;
  next.head = bones::IndexOf(ped, "skel_head", &none);
  next.parts = PartsOf(next.parents.data(), total, bones::IndexOf(ped, "skel_spine0", &none), next.head);
  next.palms[0] = bones::IndexOf(ped, "skel_r_hand", &none);
  next.palms[1] = bones::IndexOf(ped, "skel_l_hand", &none);
  next.weapon_hands[0] = bones::IndexOf(ped, "wh_r_hand", &none);
  next.weapon_hands[1] = bones::IndexOf(ped, "wh_l_hand", &none);
  next.arms[0][0] = bones::IndexOf(ped, "skel_r_clavicle", &none);
  next.arms[0][1] = bones::IndexOf(ped, "skel_r_upperarm", &none);
  next.arms[0][2] = bones::IndexOf(ped, "skel_r_forearm", &none);
  next.arms[0][3] = next.palms[0];
  next.arms[1][0] = bones::IndexOf(ped, "skel_l_clavicle", &none);
  next.arms[1][1] = bones::IndexOf(ped, "skel_l_upperarm", &none);
  next.arms[1][2] = bones::IndexOf(ped, "skel_l_forearm", &none);
  next.arms[1][3] = next.palms[1];
  next.hands = HandsOf(next.parents.data(), total, next.palms[0], bones::IndexOf(ped, "ph_r_hand", &none), next.palms[1], bones::IndexOf(ped, "ph_l_hand", &none));
  // Hair and hats go with the head, not with its face.
  for (size_t i = first; i < total; ++i) {
    if (next.parts[i] == kBodyFace) next.parts[i] = kBodyUpper;
  }
  next.feet[0] = bones::IndexOf(ped, "skel_l_foot", &none);
  next.feet[1] = bones::IndexOf(ped, "skel_r_foot", &none);
  // Cache bone index -> bone ID table once per Rig creation so IdOf() is O(1) with zero syscalls/allocations.
  uint32_t id_room = 0, id_has = 0;
  uintptr_t id_table = 0;
  if (!next.groups.empty() && ReadSafe(next.groups.front() + kGroupIdRoom, &id_room, 4) &&
      ReadSafe(next.groups.front() + kGroupHasIds, &id_has, 4) &&
      ReadSafe(next.groups.front() + kGroupIds, &id_table, 8) &&
      id_has != 0 && id_room != 0 && id_room <= kMostIds && id_table != 0) {
    struct IdEntry {
      uint32_t id, number;
    };
    static std::vector<IdEntry> id_scratch;
    id_scratch.resize(id_room);
    if (ReadSafe(id_table, id_scratch.data(), id_scratch.size() * sizeof(IdEntry))) {
      next.bone_ids.assign(total, 0);
      for (const IdEntry& one : id_scratch) {
        if (one.id == 0xFFFFFFFFu || one.number >= next.bone_ids.size()) continue;
        uint32_t& slot = next.bone_ids[one.number];
        if (one.id > 0xFFFFu) {
          if (slot <= 0xFFFFu) slot = one.id;
        } else if (slot <= 0xFFFFu) {
          slot = one.id;
        }
      }
    }
  }
  why->clear();
  *rig = std::move(next);
  return true;
}

bool Read(const natives::Entity& ped, Rig* rig, std::string* why) { return ReadOf(ped, false, rig, why); }
bool ReadObject(const natives::Entity& object, Rig* rig, std::string* why) { return ReadOf(object, true, rig, why); }

bool Still(const Rig& rig) {
  uintptr_t skeleton = 0;
  std::string why;
  return (rig.object ? bones::SkeletonOfObject(rig.ped, &skeleton, &why) : bones::SkeletonNow(rig.ped, &skeleton, &why)) && skeleton == rig.skeleton &&
         GuardedHasGroups(skeleton, rig.groups.data(), rig.counts.data(), rig.groups.size());
}

uint32_t IdOf(const Rig& rig, int bone) {
  if (bone < 0) return 0;
  const size_t idx = static_cast<size_t>(bone);
  if (!rig.bone_ids.empty()) return idx < rig.bone_ids.size() ? rig.bone_ids[idx] : 0;
  uint32_t room = 0, has = 0;
  uintptr_t table = 0;
  if (rig.groups.empty() || !ReadSafe(rig.groups.front() + kGroupIdRoom, &room, 4) || !ReadSafe(rig.groups.front() + kGroupHasIds, &has, 4) ||
      !ReadSafe(rig.groups.front() + kGroupIds, &table, 8) || has == 0 || room == 0 || room > kMostIds || !table) {
    return 0;
  }
  struct Entry {
    uint32_t id, number;
  };
  static std::vector<Entry> ids;
  ids.resize(room);
  if (!ReadSafe(table, ids.data(), ids.size() * sizeof(Entry))) return 0;
  uint32_t older = 0;
  for (const Entry& one : ids) {
    if (one.id == 0xFFFFFFFFu || one.number != static_cast<uint32_t>(bone)) continue;
    if (one.id > 0xFFFFu) return one.id;
    older = one.id;
  }
  return older;
}

bool Posed(const Rig& rig, std::vector<BodyBone>* bones) {
  uintptr_t buffer = 0;
  int32_t slots = 0;
  if (!ReadSafe(rig.skeleton, &buffer, 8) || !buffer || !ReadSafe(rig.skeleton + kSlots, &slots, 4) || slots <= 0 || slots > kMostSlots) return false;
  thread_local std::vector<int16_t> table;
  thread_local std::vector<float> has;
  table.resize(rig.bones());
  has.resize(static_cast<size_t>(slots) * kSlotFloats);
  if (!ReadSafe(buffer + static_cast<size_t>(2 * slots + 1) * kSlotFloats * 4, table.data(), table.size() * 2) ||
      !ReadSafe(buffer, has.data(), has.size() * 4)) {
    return false;
  }
  bones->assign(rig.bones(), BodyBone{});
  for (size_t i = 0; i < table.size(); ++i) {
    BodyBone& bone = (*bones)[i];
    if (table[i] < 0 || table[i] >= slots) {
      bone.turn_is = bone.place_is = bone.size_is = BodyIs::Live;
      continue;
    }
    RawBone raw;
    static_assert(sizeof(RawBone) == kSlotFloats * 4);
    std::memcpy(&raw, has.data() + static_cast<size_t>(table[i]) * kSlotFloats, sizeof raw);
    bone = Meaning(raw, rig.rest[i]);
  }
  return true;
}

bool FoldLean(const Rig& rig, const float place[3], float heading, const float turn[3], bool limp, std::vector<BodyBone>* bones,
              LeanCheck* check) {
  if (!kFoldTheLean || bones->empty() || bones->size() != rig.bones()) return false;
  BodyBone leans = bones->front();
  if (!FoldTheLean(heading, turn, rig.rest.front(), &leans)) return false;
  const BodyBone stands = bones->front();
  const auto within = [&](int bone, float out[3]) {
    return BoneWithin(bones->data(), rig.rest.data(), rig.parents.data(), bones->size(), bone, out);
  };
  for (const int bone : {rig.head, rig.feet[0], rig.feet[1]}) {
    float is[3] = {}, upright[3] = {}, folded[3] = {};
    if (!bones::PlaceIn(rig.skeleton, bone, is) || !within(bone, upright)) continue;
    bones->front() = leans;
    within(bone, folded);
    bones->front() = stands;
    check->Add(place, heading, is, upright, folded);
  }
  if (!check->Folds(limp)) return false;
  bones->front() = leans;
  return true;
}

}  // namespace gta6d::body_rig
