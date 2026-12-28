#include "plugin/bones.h"

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include <kinhook/core/memory.hpp>

#include "plugin/clip_player.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/routines.h"
#include "plugin/wardrobe.h"

namespace gta6d::bones {
namespace {

// (skeleton, bone id, int* index) -> bool: Kerosene's bodyshape.cpp kBoneIndex, on build 1.0.2.1.
constexpr routines::Routine kBoneIndex{"bone number", 0x000746E0,
                                       {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38,
                                        0x4C, 0x63, 0x69, 0x14, 0x45, 0x31, 0xE4, 0x4D, 0x85, 0xED, 0x7E, 0x6F, 0x4C, 0x8B, 0x71, 0x18,
                                        0x4C, 0x89, 0xC6, 0x48, 0x89, 0xCB, 0x4C, 0x8D, 0x44, 0x24, 0x2C, 0x89, 0xD7, 0x4C, 0x89, 0xF1}};
// (skeleton, float[4], index): where a bone is in the world.
constexpr routines::Routine kWorldPlace{"bone place", 0x04FB4F10,
                                        {0x56, 0x57, 0x48, 0x83, 0xEC, 0x68, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x50, 0x41, 0x83, 0xF8, 0xFF,
                                         0x0F, 0x84, 0x4D, 0x01, 0x00, 0x00, 0x4C, 0x63, 0x89, 0xD8, 0x01, 0x00, 0x00, 0x48, 0x8B, 0x01,
                                         0x4D, 0x63, 0xD8, 0x4F, 0x8D, 0x14, 0x49, 0x49, 0xC1, 0xE2, 0x05, 0x49, 0x01, 0xC2, 0x4F, 0x0F}};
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

health::Verdict g_found;   // the bone number routine
health::Verdict g_place;   // the bone place routine

void Look(const routines::Routine& routine, health::Verdict* found) {
  std::string why;
  routines::Keep(found, health::part::kBones, routines::There(routine, &why), why);
}

}  // namespace

bool SkeletonNow(const natives::Entity& ped, uintptr_t* skeleton, std::string* why) {
  if (!game_image::Get().base) {
    *why = "it needs game build 1.0.2.1";
    return false;
  }
  if (g_found.is() == health::Is::NotTried) Look(kBoneIndex, &g_found);
  if (g_found.is() == health::Is::Off) {
    *why = g_found.why();
    return false;
  }
  const uintptr_t object = static_cast<uintptr_t>(wardrobe::ObjectOf(ped));
  uintptr_t table = 0, getter = 0;
  if (!object || !kinhook::memory::ReadSafe(object, &table, sizeof table) || !InImage(table) ||
      !kinhook::memory::ReadSafe(table + kSkeletonGetter, &getter, sizeof getter) || !InImage(getter)) {
    *why = "the ped is not readable";
    return false;
  }
  const uintptr_t has = GuardedSkeleton(getter, object);
  uintptr_t first = 0;
  if (has < 0x10000 || !kinhook::memory::ReadSafe(has, &first, sizeof first)) {
    *why = "the ped has no skeleton yet";
    return false;
  }
  *skeleton = has;
  return true;
}

// "#" and eight digits (ById) are the id itself.
static uint32_t IdOfName(const std::string& name) {
  return name.size() == 9 && name[0] == '#' ? static_cast<uint32_t>(std::strtoul(name.c_str() + 1, nullptr, 16)) : clip_player::Joaat(name);
}

std::string ById(uint32_t id) {
  char name[16];
  std::snprintf(name, sizeof name, "#%08X", id);
  return name;
}

static int Locate(const natives::Entity& ped, const std::string& name, std::string* why, uintptr_t* skel) {
  uintptr_t skeleton = 0;
  if (!SkeletonNow(ped, &skeleton, why)) return -1;
  int index = -1;
  const int found = GuardedIndex(game_image::Get().base + kBoneIndex.rva, skeleton, IdOfName(name), &index);
  if (found < 0) {
    log::Line("bones: asking for \"%s\" faulted", name.c_str());
    *why = "asking the skeleton faulted";
    routines::Keep(&g_found, health::part::kBones, false, *why);   // never again this run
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
  if (g_place.is() == health::Is::NotTried) Look(kWorldPlace, &g_place);
  return g_place.is() == health::Is::Works && WorldPoint(game_image::Get().base + kWorldPlace.rva, skeleton, index, out);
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

health::Part Health() {
  const health::Verdict& tells = g_found.is() != health::Is::Off && g_place.is() == health::Is::Off ? g_place : g_found;
  health::Part part{health::part::kBones, tells.is(), tells.why()};
  part.routines = {routines::ForHealth(kBoneIndex), routines::ForHealth(kWorldPlace)};
  return part;
}

}  // namespace gta6d::bones
