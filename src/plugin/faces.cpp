#include "plugin/faces.h"

#include <windows.h>

#include <cstring>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <kinhook/core/memory.hpp>

#include "plugin/game_image.h"
#include "plugin/log.h"

namespace gta6d::faces {
namespace {

constexpr uint32_t kBuild = 1794606036;   // Xbox Series 1.0.2.1

struct Routine {
  uint32_t rva;
  uint8_t starts[12];   // looked at before it is ever called
};
constexpr Routine kPedOf{0x526E340, {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x86, 0x8F, 0x1C, 0xFB, 0x48, 0x85}};
constexpr Routine kFaceOf{0x50BCCA0, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00}};
constexpr Routine kClipOf{0x385050, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x89, 0xD6, 0x85, 0xC9, 0x89, 0xCA}};
constexpr Routine kPlay{0x5D9AA60, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83}};
constexpr Routine kLock{0x4B40, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28}};
constexpr Routine kUnlock{0x4D9DAB0, {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10, 0x75, 0x2A, 0x49, 0xB8, 0x00, 0x00}};
constexpr uint32_t kLockRva = 0x0AAD44E0;
constexpr uint32_t kPedIndexOff = 0x9C;
constexpr uint32_t kFacePriorityOff = 0xF0;

std::vector<GamePerformance> g_list;
std::unordered_map<std::string, size_t> g_by_path;
int g_checked = 0;   // 1 the game's routines are where they are known, -1 not

// What the routine is given (faces.h).
struct Params {
  float blend_in, blend_out, seconds, first, last, rate, strength;
  uint8_t channel;
  uint8_t pad[3];
  uint32_t filter;
  uint8_t flags;
  uint8_t pad2[11];
};
static_assert(offsetof(Params, channel) == 0x1C && offsetof(Params, filter) == 0x20 && offsetof(Params, flags) == 0x24);

std::string_view Packed(const wchar_t* name) {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&g_list), &own)) {
    return {};
  }
  const HRSRC found = FindResourceW(own, name, MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(own, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  if (!bytes) return {};
  return std::string_view(static_cast<const char*>(bytes), SizeofResource(own, found));
}

bool Known(uintptr_t base) {
  if (g_checked == 0) {
    g_checked = 1;
    for (const Routine* one : {&kPedOf, &kFaceOf, &kClipOf, &kPlay, &kLock, &kUnlock}) {
      uint8_t now[sizeof one->starts] = {};
      if (!kinhook::memory::ReadSafe(base + one->rva, now, sizeof now) || std::memcmp(now, one->starts, sizeof now) != 0) g_checked = -1;
    }
    if (g_checked < 0) log::Line("faces: the game's routines are not where 1.0.2.1 has them");
  }
  return g_checked > 0;
}

enum class Outcome { Shown, NoPed, NoFace, NoClip, Refused, Faulted };

// The native's own steps, with every parameter of the routine under it.
Outcome PlayGuarded(uintptr_t base, const natives::Entity& ped, uint32_t dict, uint32_t clip, const Params* params, int priority) {
  using Lock = void (*)(uintptr_t);
  bool locked = false;
  Outcome outcome = Outcome::Shown;
  __try {
    reinterpret_cast<Lock>(base + kLock.rva)(base + kLockRva);
    locked = true;
    natives::Entity ref = ped;
    const uintptr_t object = reinterpret_cast<uintptr_t (*)(natives::Entity*)>(base + kPedOf.rva)(&ref);
    const uintptr_t face = object ? reinterpret_cast<uintptr_t (*)(uint32_t)>(base + kFaceOf.rva)(*reinterpret_cast<uint32_t*>(object + kPedIndexOff)) : 0;
    const uintptr_t found = face ? reinterpret_cast<uintptr_t (*)(uint32_t, uint32_t)>(base + kClipOf.rva)(dict, clip) : 0;
    if (!object) {
      outcome = Outcome::NoPed;
    } else if (!face) {
      outcome = Outcome::NoFace;
    } else if (!found) {
      outcome = Outcome::NoClip;
    } else {
      const int before = *reinterpret_cast<int*>(face + kFacePriorityOff);
      reinterpret_cast<int (*)(uintptr_t, uintptr_t, const Params*, uint32_t, int)>(base + kPlay.rva)(face, found, params, 0, priority);
      if (before > priority) outcome = Outcome::Refused;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    outcome = Outcome::Faulted;
  }
  if (locked) {
    __try {
      reinterpret_cast<Lock>(base + kUnlock.rva)(base + kLockRva);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
      outcome = Outcome::Faulted;
    }
  }
  return outcome;
}

}  // namespace

void Init() {
  g_list = ParsePerformances(Packed(L"FACES"), kFaceRoot);
  g_by_path.clear();
  for (size_t i = 0; i < g_list.size(); ++i) g_by_path.emplace(g_list[i].path, i);
  log::Line("faces: %zu listed", g_list.size());
}

const std::vector<GamePerformance>& All() { return g_list; }

const GamePerformance* Find(const std::string& path) {
  const auto found = g_by_path.find(path);
  return found == g_by_path.end() ? nullptr : &g_list[found->second];
}

bool Put(const natives::Entity& ped, const Show& show, std::string* why) {
  const game_image::Image& image = game_image::Get();
  if (!image.base || image.timestamp != kBuild || !Known(image.base)) {
    if (why) *why = "faces are known from build 1.0.2.1 only";
    return false;
  }
  alignas(16) Params params = {};
  params.blend_in = show.blend_in;
  params.blend_out = show.blend_out;
  params.seconds = show.seconds;
  params.first = show.phase;
  params.last = 1;
  params.rate = show.rate;
  params.strength = show.strength;
  params.channel = static_cast<uint8_t>(show.channel);
  const Outcome outcome = PlayGuarded(image.base, ped, show.dict, show.clip, &params, show.priority);
  if (outcome == Outcome::Shown) return true;
  if (outcome == Outcome::Faulted) {
    g_checked = -1;   // never again this run
    log::Line("faces: the game's face routine faulted (%08X %08X)", show.dict, show.clip);
  }
  if (why) {
    *why = outcome == Outcome::NoPed ? "no such ped" : outcome == Outcome::NoFace ? "this ped has no face of its own to move"
         : outcome == Outcome::NoClip ? "its clip is not in memory" : outcome == Outcome::Refused ? "another face has it"
                                                                    : "the game's face routine faulted";
  }
  return false;
}

void Stop(const natives::Entity& ped, const Show& last) {
  Show out = last;
  out.blend_in = 0;
  out.rate = 0;
  out.seconds = 0.01f;   // over at once, and let go of over its blend
  Put(ped, out, nullptr);
}

}  // namespace gta6d::faces
