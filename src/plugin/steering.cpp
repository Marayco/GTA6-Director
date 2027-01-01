#include "plugin/steering.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

#include <kinhook/core/memory.hpp>

#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/mod_shop.h"

namespace gta6d::steering {
namespace {

constexpr uint64_t kSetVehicleSteerBias = 0x1611B03C7B2551EEull;   // (vehicle, value)
constexpr uint64_t kGetSteeringAngle = 0x44C7D18B3358FD04ull;      // (vehicle) -> float
// The control-input block of an ECS handle (u32) -> pointer or 0, and the native's body, with their first bytes as
// read in build 1.0.2.1 on 2026-12-17.
constexpr uint32_t kControlBlockRva = 0x04EC2D10, kSteerBiasRva = 0x04A9C210;
const uint8_t kControlBlockSig[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A};
const uint8_t kSteerBiasSig[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x60, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x50};
using ControlBlockFn = uint64_t(__fastcall*)(uint32_t);

std::mutex g_mutex;
std::atomic<int> g_state{0};   // 0 unchecked, 1 ready, -1 not this build
uintptr_t g_base = 0;
std::atomic<bool> g_faulted{false};

bool Same(uint32_t rva, const uint8_t* bytes, size_t count) {
  uint8_t now[32] = {};
  return count <= sizeof now && kinhook::memory::ReadSafe(g_base + rva, now, count) && std::memcmp(now, bytes, count) == 0;
}

bool Ready(std::string* why) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_faulted.load()) {
    log::Off(health::part::kSteering, "a call into the game faulted: off until the plugin is loaded again");
    if (why) *why = "steering is off after a fault: load the plugin again";
    return false;
  }
  if (g_state == 0) {
    g_state = -1;
    g_base = game_image::Get().base;
    if (g_base && Same(kControlBlockRva, kControlBlockSig, sizeof kControlBlockSig) &&
        Same(kSteerBiasRva, kSteerBiasSig, sizeof kSteerBiasSig)) {
      g_state = 1;
    } else {
      log::Off(health::part::kSteering, "the game's steering routines are not where build 1.0.2.1 has them");
    }
  }
  if (g_state < 0 && why) *why = "the game's steering routines are not where build 1.0.2.1 has them";
  return g_state > 0;
}

uint64_t GuardedBlock(uint32_t ecs) {
  __try {
    return reinterpret_cast<ControlBlockFn>(g_base + kControlBlockRva)(ecs);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_faulted.store(true);
    return 0;
  }
}

// Whether the vehicle has its control-input block (why: the reason when not).
bool HasBlock(const natives::Entity& vehicle, std::string* why) {
  if (!Ready(why)) return false;
  uint32_t ecs = 0;
  if (!mod_shop::EcsOf(vehicle, &ecs)) {
    if (why) *why = "the game has no such vehicle";
    return false;
  }
  if (!GuardedBlock(ecs)) {
    if (why) *why = g_faulted.load() ? "the game's lookup faulted" : "the vehicle has no control inputs";
    return false;
  }
  return true;
}

}  // namespace

bool Pedals(const natives::Entity& vehicle, float throttle, float brake) {
  // Kerosene drivetrain_car.cpp, build 1.0.2.1. Never retain a controller
  // pointer or send input to the player's device.
  constexpr uint32_t channel = 0x5299a50;
  const uint8_t sig[] = {0x48,0x83,0xec,0x38,0x8b,0x44,0x24,0x60,0x4d,0x8b,0x10,0x4c,0x8d,0x44,0x24,0x30};
  uint32_t ecs = 0;
  if (!Ready(nullptr) || !Same(channel, sig, sizeof sig) || !mod_shop::EcsOf(vehicle, &ecs)) return false;
  const uint64_t block = GuardedBlock(ecs);
  if (!block) return false;
  using Post = int64_t (*)(uint64_t, uint64_t, const float*, int, int);
  const auto post = reinterpret_cast<Post>(g_base + channel);
  const float brk[] = {brake < 0.f ? 0.f : brake > 1.f ? 1.f : brake, 0.f};
  const float thr[] = {throttle < 0.f ? 0.f : throttle > 1.f ? 1.f : throttle, 0.f};
  __try {
    if (brk[0] > 0.001f) post(block, 0x0E83633C00000000ull, brk, 1, 55);
    if (thr[0] > 0.001f) post(block, 0xEA0151DC00000000ull, thr, 1, 55);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_faulted.store(true);
    return false;
  }
}

bool SpinTires(const natives::Entity& vehicle, bool brake) {
  return Pedals(vehicle, 1.0f, brake ? 1.0f : 0.0f);
}

bool Read(const natives::Entity& vehicle, float* steer) {
  if (!HasBlock(vehicle, nullptr)) return false;
  const natives::Result read = natives::Call(kGetSteeringAngle, natives::Args().E(vehicle));
  if (!read.ok) return false;
  *steer = read.Float();
  return std::isfinite(*steer);
}

bool Set(const natives::Entity& vehicle, float steer, std::string* why) {
  if (!std::isfinite(steer)) steer = 0.0f;
  steer = steer < -1.0f ? -1.0f : steer > 1.0f ? 1.0f : steer;
  if (!HasBlock(vehicle, why)) return false;
  const natives::Result done = natives::Call(kSetVehicleSteerBias, natives::Args().E(vehicle).F(steer));
  if (!done.ok) {
    if (why) *why = "the game refused the call";
    return false;
  }
  return true;
}

health::Part Health() {
  const bool faulted = g_faulted.load();
  health::Part part{health::part::kSteering, faulted ? health::Is::Off : health::Checked(g_state)};
  if (faulted) part.why = "a call into the game faulted: off until the plugin is loaded again";
  else if (part.is == health::Is::Off) part.why = "the game's steering routines are not where build 1.0.2.1 has them";
  part.routines = {{"control inputs", kControlBlockRva, kControlBlockSig, sizeof kControlBlockSig},
                   {"steer bias", kSteerBiasRva, kSteerBiasSig, sizeof kSteerBiasSig}};
  return part;
}

}  // namespace gta6d::steering
