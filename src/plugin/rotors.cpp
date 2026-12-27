#include "plugin/rotors.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

#include <kinhook/core/memory.hpp>

#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/mod_shop.h"

namespace gta6d::rotors {
namespace {

constexpr uint64_t kSetHeliBladesSpeed = 0xA8495F4E84092CC4ull;   // (vehicle, 0 to 1)
// The rotors' data and the engine's of an ECS handle (u32) -> pointer or 0, with their first bytes in build 1.0.2.1.
constexpr uint32_t kRotorsRva = 0x04EBBF10, kEngineRva = 0x050572A0;
const uint8_t kRotorsSig[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x23, 0x81, 0xE1};
const uint8_t kEngineSig[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A, 0x81, 0xE1};
constexpr uint8_t kHeli = 5, kBlimp = 6;   // the vehicle's type at +0xFA, as the native asks for it

std::mutex g_mutex;
int g_state = 0;   // 0 unchecked, 1 ready, -1 not this build
uintptr_t g_base = 0;
std::atomic<bool> g_faulted{false};

bool Same(uint32_t rva, const uint8_t* bytes, size_t count) {
  uint8_t now[32] = {};
  return count <= sizeof now && kinhook::memory::ReadSafe(g_base + rva, now, count) && std::memcmp(now, bytes, count) == 0;
}

bool Ready() {
  if (g_faulted.load()) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_state == 0) {
    g_base = game_image::Get().base;
    g_state = g_base && Same(kRotorsRva, kRotorsSig, sizeof kRotorsSig) && Same(kEngineRva, kEngineSig, sizeof kEngineSig) ? 1 : -1;
    if (g_state < 0) log::Line("rotors: the game's routines are not where build 1.0.2.1 has them");
  }
  return g_state > 0;
}

template <typename T>
T Get(uintptr_t at, uintptr_t off) {
  return *reinterpret_cast<const T*>(at + off);
}

bool Guarded(uint32_t ecs, State* state) {
  using Find = uintptr_t(__fastcall*)(uint32_t);
  __try {
    const uintptr_t rotors = reinterpret_cast<Find>(g_base + kRotorsRva)(ecs);
    const uintptr_t engine = reinterpret_cast<Find>(g_base + kEngineRva)(ecs);
    if (!rotors || !engine) return false;
    const uintptr_t vehicle = Get<uintptr_t>(rotors, 8) & ~uintptr_t{15};
    const uint8_t type = vehicle ? Get<uint8_t>(vehicle, 0xFA) : 0;
    if (type != kHeli && type != kBlimp) return false;
    const int count = Get<int>(rotors, 0x2C4), engines = Get<int>(engine, 0xEC);
    const uintptr_t first = Get<uintptr_t>(rotors, 0x2C8), runs = Get<uintptr_t>(engine, 0xF0);
    if (count < 1 || count > 8 || engines < 1 || engines > 8 || !first || !runs) return false;
    const float most = Get<float>(runs, 0x70);
    if (!(most > 0)) return false;
    state->engine = (Get<uint32_t>(engine, 0x10) & 4) != 0;
    state->held = (Get<uint8_t>(rotors, 0x10) & 1) != 0;
    state->count = count;
    state->speed = Get<float>(runs, 0x34) / most;
    state->turning = Get<float>(first, 0x0C);
    state->full = Get<float>(first, 0x08);
    state->bent = Get<float>(first, 0xA0);
    const uintptr_t blades = Get<uintptr_t>(first, 0x70);
    state->bent_most = blades ? Get<float>(blades, 0x7C) - Get<float>(first, 0xA4) : -1.0f;
    return std::isfinite(state->speed);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_faulted.store(true);
    return false;
  }
}

}  // namespace

bool Read(const natives::Entity& vehicle, State* state) {
  *state = State{};
  uint32_t ecs = 0;
  return Ready() && mod_shop::EcsOf(vehicle, &ecs) && Guarded(ecs, state);
}

bool Turn(const natives::Entity& vehicle, float speed) {
  if (!(speed >= 0)) return false;
  return natives::Call(kSetHeliBladesSpeed, natives::Args().E(vehicle).F(speed > 1 ? 1.0f : speed)).ok;
}

}  // namespace gta6d::rotors
