#include "plugin/wheel_feed.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <kinhook/core/memory.hpp>
#include <kinhook/hooks/mid_hook.hpp>
#include "plugin/game_clock.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/mod_shop.h"

namespace gta6d::wheel_feed {
namespace {
// Build 1.0.2.1, Kerosene drivetrain_wheelread.h and drivetrain_car.cpp.
// Match the active gearbox. Wheel pointers are local to this physics update.
kinhook::hooks::MidHook hook;
uintptr_t base;
std::mutex mutex;
// Asked for each tick; one nobody asks for any more is let go after these many (in milliseconds a slow frame let go of
// the wheels of a drive under way, and a recording lost their turning).
constexpr uint64_t kLeaseTicks = 3;
struct Channel {
  uintptr_t box = 0;
  uint64_t until = 0, updated = 0;   // game_clock::Ticks
  WheelSample read, play;
  unsigned applied = 0;
  int count = 0;   // its wheels, once read
};
Channel channels[16];
std::atomic<bool> enabled{false};
std::atomic<uint64_t> active_until{0};

// Direct wheel component lookup for build 1.0.2.1 (works for every ground vehicle, playback & scrubbing).
constexpr uint64_t kWheelsOfRva = 0x0515D910u;
constexpr uint8_t kWheelsOfSig[16] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D,
                                      0x00, 0x00, 0x04, 0x00, 0x75, 0x3A, 0x81, 0xE1};
constexpr size_t kWheelCountOff = 0x94;
constexpr size_t kWheelArrayOff = 0x98;
constexpr size_t kWheelStateOff = 0x1188;
constexpr size_t kWheelAngleOff = 0x1280;
constexpr size_t kWheelRadiusOff = 0x1290;
constexpr size_t kWheelSpinOff = 0x14;
constexpr float kTwoPi = 6.28318531f;
using WheelsOfFn = uint8_t* (*)(uint32_t ecs);
std::atomic<int> g_direct_state{0};   // 0 unchecked, 1 ready, -1 unavailable/faulted
WheelsOfFn g_wheels_of = nullptr;
std::atomic<bool> g_direct_logged{false};

bool DirectReady() {
  const int st = g_direct_state.load(std::memory_order_acquire);
  if (st != 0) return st > 0;
  std::lock_guard<std::mutex> lock(mutex);
  if (g_direct_state.load(std::memory_order_relaxed) != 0) return g_direct_state.load(std::memory_order_relaxed) > 0;
  const uintptr_t img = base ? base : game_image::Get().base;
  uint8_t probe[16] = {};
  if (img && kinhook::memory::ReadSafe(img + kWheelsOfRva, probe, sizeof(probe)) &&
      std::memcmp(probe, kWheelsOfSig, sizeof(kWheelsOfSig)) == 0) {
    g_wheels_of = reinterpret_cast<WheelsOfFn>(img + kWheelsOfRva);
    g_direct_state.store(1, std::memory_order_release);
    return true;
  }
  g_direct_state.store(-1, std::memory_order_release);
  log::Line("wheels: direct wheel spin unavailable on this game build");
  return false;
}

std::atomic<int> g_watch{0};
struct Watched {
  float angle = 0, rate = 0, radius = 0;   // of the first wheel, as the game had it
  bool rated = false;
};
int ApplySpinGuarded(WheelsOfFn lookup, uint32_t ecs, float travel, float speed, const WheelSample* recorded,
                     const float* angles, const WheelSlip* slip, Watched* first) {
  __try {
    uint8_t* comp = lookup(ecs);
    if (!comp) return 0;
    const int count = *reinterpret_cast<const int*>(comp + kWheelCountOff);
    uint8_t** list = *reinterpret_cast<uint8_t***>(comp + kWheelArrayOff);
    if (count < 1 || count > 32 || !list) return 0;
    int applied = 0;
    for (int i = 0; i < count; ++i) {
      uint8_t* wheel = list[i];
      if (!wheel) continue;
      const float r = *reinterpret_cast<const float*>(wheel + kWheelRadiusOff);
      float* angle = reinterpret_cast<float*>(wheel + kWheelAngleOff);
      if (!(r > 0.05f && r < 3.0f) || !std::isfinite(*angle) || !(std::fabs(*angle) < 3.2f)) continue;
      uint8_t* state = *reinterpret_cast<uint8_t**>(wheel + kWheelStateOff);
      if (applied == 0) {
        first->angle = *angle;
        first->rate = state ? *reinterpret_cast<float*>(state + kWheelSpinOff) : 0.0f;
        first->radius = r;
        first->rated = state != nullptr;
      }
      if (recorded && recorded->valid && angles && i < kSampledWheels && std::isfinite(angles[i]) &&
          std::isfinite(recorded->omega[i])) {
        *angle = std::remainder(angles[i], kTwoPi);
        if (state) *reinterpret_cast<float*>(state + kWheelSpinOff) = recorded->omega[i];
      } else {
        const bool slips = slip && SlipsInABurnout(i, count);
        *angle = std::remainder(-travel / r - (slips ? slip->turned() : 0.0f), kTwoPi);
        if (state) *reinterpret_cast<float*>(state + kWheelSpinOff) = speed / r + (slips ? slip->rate() : 0.0f);
      }
      ++applied;
    }
    return applied;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}
uintptr_t Gearbox(uint32_t ecs) {
  __try {
    auto p = reinterpret_cast<uintptr_t(*)(uint32_t)>(base+0x5056860)(ecs);
    return p ? p+16 : 0;
  } __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
template<typename T> T Get(uintptr_t p, uintptr_t off) {
  return *reinterpret_cast<const T*>(p+off);
}
// The game's routine goes over as many wheels as the vehicle has (the count at +0x64 of its fixed data), whatever it is:
// a motorcycle's two come through it as a car's four do.
bool Transfer(const kinhook::hooks::MidHookContext& ctx, Channel& c) {
  __try {
    const auto fixed = Get<uintptr_t>(ctx.rsi, 8);
    const int count = fixed ? Get<int>(fixed, 0x64) : 0;
    if (!WheelsFit(count) || Get<uintptr_t>(ctx.rsi,16) != ctx.r14 ||
        Get<uintptr_t>(ctx.r14,0x2a8) != c.box || Get<uintptr_t>(ctx.r14,0x2a0) != ctx.rbx) return false;
    float* rates[kSampledWheels];
    for (int i=0;i<count;++i) {
      auto ptr = Get<uintptr_t>(ctx.r14,0x1270+8*i);
      if (ptr < 65536 || (ptr & 7)) return false;
      rates[i] = reinterpret_cast<float*>(ptr+0x14);
      if (!(std::abs(*rates[i]) < 800.f)) return false;
    }
    c.count = count;
    for (int i=0;i<count;++i) {
      c.read.omega[i] = *rates[i];
      if (c.play.valid) *rates[i] = c.play.omega[i];
    }
    if (c.play.valid) ++c.applied;
    return true;
  } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void Tick(kinhook::hooks::MidHookContext& ctx, void*) {
  if (!enabled.load(std::memory_order_relaxed)) return;
  const auto now = game_clock::Ticks();
  if (now > active_until.load(std::memory_order_relaxed)) return;
  std::unique_lock<std::mutex> lock(mutex,std::try_to_lock);
  if (!lock || !enabled) return;
  for (auto& c : channels) if (c.box && c.box == ctx.rdi) {
    if (now <= c.until && Transfer(ctx,c)) { c.updated = now; c.read.valid = true; }
    break;
  }
}
WheelSample Exchange(const natives::Entity& car, WheelSample play) {
  uint32_t ecs = 0;
  if (!hook.installed() || !mod_shop::EcsOf(car,&ecs)) return {};
  const auto box = Gearbox(ecs);
  if (!box) return {};
  std::lock_guard<std::mutex> lock(mutex);
  const auto now = game_clock::Ticks();
  const auto lease_end = now + kLeaseTicks;
  active_until.store(lease_end, std::memory_order_relaxed);
  Channel* free_slot = nullptr;
  for (auto& c : channels) {
    if (c.until < now) { free_slot = &c; continue; }
    if (c.box != box) continue;
    c.until = lease_end;
    if (c.applied && c.applied < 4) log::Line("wheels: physics applied %u updates to %d wheels, target %.1f %.1f %.1f %.1f rad/s",
        c.applied, c.count, play.omega[0], play.omega[1], play.omega[2], play.omega[3]);
    c.play = play;
    return now-c.updated <= kLeaseTicks ? c.read : WheelSample{};
  }
  if (free_slot) *free_slot = {box,lease_end,0,{},play,0,0};
  return {};
}
}
void Init() {
  base = game_image::Get().base;
  if (!base) return;
  kinhook::hooks::MidHookConfig cfg;
  cfg.name = "Director wheel samples";
  cfg.target = base+0x5198abf;
  cfg.callback = Tick;
  cfg.preimages.push_back({"gearbox",base+0x5056860,"89 C8 25 00 00 3E 00 3D 00 00 04 00 75 3A 81 E1"});
  cfg.preimages.push_back({"wheels",cfg.target,"48 8B 46 08 C5 F8 28 F8 80 78 71 00"});
  auto status = hook.Install(cfg);
  std::lock_guard<std::mutex> lock(mutex);
  enabled = !!status;
  log::Line("wheels: %s",kinhook::StatusCodeName(status.code));
}
bool Stop() {
  { std::lock_guard<std::mutex> lock(mutex); enabled = false; }
  return !hook.installed() || !!hook.Remove();
}
void Watch(int calls) { g_watch.store(calls); }
WheelSample Read(const natives::Entity& car) { return Exchange(car,{}); }
void Play(const natives::Entity& car, const WheelSample& sample) { Exchange(car,sample); }
bool Spin(const natives::Entity& car, float travel, float speed, const WheelSample* recorded, const float* angles, const WheelSlip* slip) {
  if (!DirectReady() || !std::isfinite(travel) || !std::isfinite(speed)) return false;
  uint32_t ecs = 0;
  if (!mod_shop::EcsOf(car, &ecs)) return false;
  Watched first;
  const int applied = ApplySpinGuarded(g_wheels_of, ecs, travel, speed, recorded, angles, slip, &first);
  if (g_watch.load(std::memory_order_relaxed) > 0 && g_watch.fetch_sub(1) > 0) {
    const float r = std::max(0.01f, first.radius);
    log::Line("wheels: tick %llu of %u: travel %.4f at %.3f m/s; the game had %.4f at %.3f, now %.4f at %.3f (radius %.3f, %d wheels%s%s)",
              static_cast<unsigned long long>(game_clock::Ticks()), ecs, travel, speed, first.angle, first.rate, std::remainder(-travel / r, kTwoPi),
              speed / r, first.radius, applied, first.rated ? "" : ", no state", recorded ? ", as recorded" : "");
  }
  if (applied < 0) {
    g_direct_state.store(-1, std::memory_order_release);
    log::Line("wheels: direct wheel spin faulted, disabling");
    return false;
  }
  if (applied > 0 && !g_direct_logged.exchange(true, std::memory_order_relaxed)) {
    log::Line("wheels: direct wheel spin active (%d wheels)", applied);
  }
  return applied > 0;
}
}
