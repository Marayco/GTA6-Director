#include "plugin/bones.h"

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <cmath>

#include <kinhook/core/memory.hpp>

#include "plugin/clip_player.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/wardrobe.h"

namespace gta6d::bones {
namespace {

constexpr uint32_t kBuild = 1794606036u;   // Xbox Series 1.0.2.1
// (skeleton, bone id, int* index) -> bool: Kerosene's bodyshape.cpp kBoneIndex, with the bytes it checks there.
constexpr uint32_t kBoneIndexRva = 0x000746E0;
const uint8_t kBoneIndexSig[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38};
constexpr uint32_t kSkeletonGetter = 0xA8;   // in the ped's table: (ped) -> its skeleton

using SkeletonFn = uintptr_t(__fastcall*)(uintptr_t);
using BoneIndexFn = bool(__fastcall*)(uintptr_t, uint32_t, int*);

bool InImage(uintptr_t address) {
  const game_image::Image& image = game_image::Get();
  return image.base && address >= image.base && address < image.base + image.size;
}

uintptr_t GuardedSkeleton(uintptr_t fn, uintptr_t ped) {
  __try {
    return reinterpret_cast<SkeletonFn>(fn)(ped);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return 0;
  }
}

// 1 found, 0 not in the skeleton, -1 a fault.
int GuardedIndex(uintptr_t fn, uintptr_t skeleton, uint32_t id, int* index) {
  __try {
    *index = -1;
    return reinterpret_cast<BoneIndexFn>(fn)(skeleton, id, index) && *index >= 0 ? 1 : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}

int g_checked = 0;   // 1 the routine is where 1.0.2.1 has it, -1 not

}  // namespace

static int Locate(const natives::Entity& ped, const std::string& name, std::string* why, uintptr_t* skel) {
  const game_image::Image& image = game_image::Get();
  if (!image.base || image.timestamp != kBuild) {
    *why = "bones are only known on Xbox Series 1.0.2.1";
    return -1;
  }
  if (g_checked == 0) {
    uint8_t now[sizeof kBoneIndexSig] = {};
    g_checked = kinhook::memory::ReadSafe(image.base + kBoneIndexRva, now, sizeof now) &&
                        std::memcmp(now, kBoneIndexSig, sizeof now) == 0
                    ? 1
                    : -1;
    if (g_checked < 0) log::Line("bones: the game's bone routine is not where 1.0.2.1 has it");
  }
  if (g_checked < 0) {
    *why = "the game's bone routine is not where it is known";
    return -1;
  }
  const uintptr_t object = static_cast<uintptr_t>(wardrobe::ObjectOf(ped));
  uintptr_t table = 0, getter = 0;
  if (!object || !kinhook::memory::ReadSafe(object, &table, sizeof table) || !InImage(table) ||
      !kinhook::memory::ReadSafe(table + kSkeletonGetter, &getter, sizeof getter) || !InImage(getter)) {
    *why = "the ped is not readable";
    return -1;
  }
  const uintptr_t skeleton = GuardedSkeleton(getter, object);
  uintptr_t first = 0;
  if (skeleton < 0x10000 || !kinhook::memory::ReadSafe(skeleton, &first, sizeof first)) {
    *why = "the ped has no skeleton yet";
    return -1;
  }
  int index = -1;
  const int found = GuardedIndex(image.base + kBoneIndexRva, skeleton, clip_player::Joaat(name), &index);
  if (found < 0) {
    log::Line("bones: asking for \"%s\" faulted", name.c_str());
    g_checked = -1;   // never again this run
    *why = "asking the skeleton faulted";
    return -1;
  }
  if (found == 0) {
    *why = "the skeleton has no bone \"" + name + "\"";
    return -1;
  }
  if (skel) *skel = skeleton;
  return index;
}

bool SkeletonOf(const natives::Entity& ped, uintptr_t* skeleton, std::string* why) {
  return Locate(ped, "skel_root", why, skeleton) >= 0;
}

int IndexOf(const natives::Entity& ped, const std::string& name, std::string* why) {
  return Locate(ped, name, why, nullptr);
}

// Kerosene bodyshape.cpp worldPos, Xbox Series 1.0.2.1. Coordinates in Director space.
static bool WorldPoint(uintptr_t fn, uintptr_t skeleton, int index, float out[3]) {
  alignas(16) float v[4] = {};
  __try {
    reinterpret_cast<void (*)(uintptr_t, float*, int)>(fn)(skeleton, v, index);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
  if (!std::isfinite(v[0] + v[1] + v[2])) return false;
  out[0] = v[0];
  out[1] = v[2];
  out[2] = -v[1];
  return true;
}

bool FacePosition(const natives::Entity& ped, float out[3]) {
  return CameraPoint(ped, 1, out);
}

// Its first bytes are looked at before it is ever called.
static bool WorldPointOf(uintptr_t skeleton, int index, float out[3]) {
  const uintptr_t fn = game_image::Get().base + 0x04FB4F10;
  constexpr uint8_t sig[] = {0x56,0x57,0x48,0x83,0xEC,0x68,0xC5,0xF8,0x29,0x74,0x24,0x50,0x41,0x83,0xF8,0xFF};
  uint8_t bytes[sizeof sig] = {};
  return InImage(fn) && kinhook::memory::ReadSafe(fn, bytes, sizeof bytes) && !std::memcmp(bytes, sig, sizeof sig) &&
         WorldPoint(fn, skeleton, index, out);
}

bool PlaceIn(uintptr_t skeleton, int bone, float out[3]) { return bone >= 0 && WorldPointOf(skeleton, bone, out); }

bool Place(const natives::Entity& ped, const std::string& name, float out[3]) {
  uintptr_t skeleton = 0;
  std::string why;
  const int index = Locate(ped, name, &why, &skeleton);
  return index >= 0 && WorldPointOf(skeleton, index, out);
}

bool CameraPoint(const natives::Entity& ped, int point, float out[3]) {
  constexpr const char* names[] = {"", "fb_l_eyeball", "skel_spine3", "skel_l_hand", "skel_r_hand", "skel_pelvis"};
  if (point < 1 || point > 5) return false;
  uintptr_t skel = 0;
  std::string why;
  int index = Locate(ped, names[point], &why, &skel);
  if (point == 1 && index < 0) index = Locate(ped, "skel_head", &why, &skel);
  return index >= 0 && WorldPointOf(skel, index, out);
}

}  // namespace gta6d::bones
