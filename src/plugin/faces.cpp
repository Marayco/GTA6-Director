#include "plugin/faces.h"

#include <windows.h>

#include <cstring>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/routines.h"

namespace gta6d::faces {
namespace {

// Of build 1.0.2.1.
constexpr routines::Routine kPedOf{"ped of an entity", 0x526E340,
    {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x86, 0x8F, 0x1C, 0xFB, 0x48, 0x85, 0xC0, 0x74, 0x1E, 0x48,
     0x89, 0xC6, 0x48, 0x8B, 0x00, 0xBA, 0x59, 0x16, 0x82, 0x94, 0x48, 0x89, 0xF1, 0xFF, 0x50, 0x08,
     0x84, 0xC0, 0x74, 0x09, 0x48, 0x89, 0xF0, 0x48, 0x83, 0xC4, 0x20, 0x5E, 0xC3, 0x31, 0xF6, 0xEB}};
constexpr routines::Routine kFaceOf{"face of a ped", 0x50BCCA0,
    {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1,
     0xFF, 0xFF, 0x01, 0x00, 0x0F, 0xAF, 0x0D, 0x11, 0x22, 0xB0, 0x05, 0x48, 0x8B, 0x05, 0x16, 0x22,
     0xB0, 0x05, 0x83, 0xC1, 0x1B, 0x0F, 0xB7, 0x04, 0x48, 0x48, 0x3D, 0xFF, 0xFF, 0x00, 0x00, 0x74}};
constexpr routines::Routine kClipOf{"clip lookup", 0x385050,
    {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x89, 0xD6, 0x85, 0xC9, 0x89, 0xCA, 0x0F, 0x94, 0xC0, 0x85,
     0xF6, 0x0F, 0x94, 0xC1, 0x08, 0xC1, 0x75, 0x4A, 0x48, 0x8D, 0x7C, 0x24, 0x20, 0x41, 0xB8, 0x01,
     0x00, 0x00, 0x00, 0x66, 0x41, 0xB9, 0xFF, 0xFF, 0x48, 0x89, 0xF9, 0xC7, 0x07, 0x00, 0x00, 0x00}};
constexpr routines::Routine kPlay{"face clip", 0x5D9AA60,
    {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x31, 0xF6,
     0x41, 0x80, 0x78, 0x1C, 0x00, 0x44, 0x8B, 0xA4, 0x24, 0x80, 0x00, 0x00, 0x00, 0x44, 0x89, 0xCD,
     0x4C, 0x89, 0xC3, 0x49, 0x89, 0xD6, 0x48, 0x89, 0xCF, 0x75, 0x09, 0x44, 0x39, 0xA7, 0xF0, 0x00}};
constexpr routines::Routine kLock{"clip lock", 0x4B40,
    {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x69, 0x1C, 0x48,
     0x8B, 0x19, 0x65, 0x48, 0x8B, 0x04, 0x25, 0x58, 0x00, 0x00, 0x00, 0x48, 0x89, 0xCE, 0x48, 0x8B,
     0x00, 0x8B, 0xB8, 0x54, 0x14, 0x00, 0x00, 0x83, 0xFF, 0xFF, 0x0F, 0x84, 0x83, 0x00, 0x00, 0x00}};
constexpr routines::Routine kUnlock{"clip unlock", 0x4D9DAB0,
    {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10, 0x75, 0x2A, 0x49, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF,
     0xFF, 0xFF, 0x44, 0x8D, 0x48, 0xFF, 0x48, 0x89, 0xC2, 0x4D, 0x09, 0xC1, 0xF0, 0x4C, 0x0F, 0xB1,
     0x09, 0x48, 0x39, 0xC2, 0x75, 0xEC, 0xF7, 0xC2, 0xFE, 0xFF, 0xFF, 0xFF, 0x0F, 0x85, 0x6E, 0xC1}};
constexpr uint32_t kLockRva = 0x0AAD44E0;
constexpr uint32_t kPedIndexOff = 0x9C;
constexpr uint32_t kFacePriorityOff = 0xF0;

std::vector<GamePerformance> g_list;
std::unordered_map<std::string, size_t> g_by_path;
constexpr const routines::Routine* kRoutines[] = {&kPedOf, &kFaceOf, &kClipOf, &kPlay, &kLock, &kUnlock};
health::Verdict g_found;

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

bool Known() {
  if (g_found.is() == health::Is::NotTried) {
    bool all = true;
    std::string why;
    for (const routines::Routine* one : kRoutines) all = routines::There(*one, &why) && all;
    routines::Keep(&g_found, health::part::kFaces, all, why);
  }
  return g_found.is() == health::Is::Works;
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
  if (!image.base || !Known()) {
    if (why) *why = image.base ? g_found.why() : "it needs game build 1.0.2.1";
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
    routines::Keep(&g_found, health::part::kFaces, false, "the game's face routine faulted");   // never again this run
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

health::Part Health() {
  health::Part part{health::part::kFaces, g_found.is(), g_found.why()};
  for (const routines::Routine* one : kRoutines) part.routines.push_back(routines::ForHealth(*one));
  return part;
}

}  // namespace gta6d::faces
