#include "plugin/wheel_feed.h"
#include <windows.h>
#include <cmath>
#include <mutex>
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
bool enabled = false;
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
  std::unique_lock<std::mutex> lock(mutex,std::try_to_lock);
  if (!lock || !enabled) return;
  for (auto& c : channels) if (c.box && c.box == ctx.rdi) {
    const auto now = game_clock::Ticks();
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
  Channel* free_slot = nullptr;
  for (auto& c : channels) {
    if (c.until < now) { free_slot = &c; continue; }
    if (c.box != box) continue;
    c.until = now+kLeaseTicks;
    if (c.applied && c.applied < 4) log::Line("wheels: physics applied %u updates to %d wheels, target %.1f %.1f %.1f %.1f rad/s",
        c.applied, c.count, play.omega[0], play.omega[1], play.omega[2], play.omega[3]);
    c.play = play;
    return now-c.updated <= kLeaseTicks ? c.read : WheelSample{};
  }
  if (free_slot) *free_slot = {box,now+kLeaseTicks,0,{},play,0,0};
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
WheelSample Read(const natives::Entity& car) { return Exchange(car,{}); }
void Play(const natives::Entity& car, const WheelSample& sample) { Exchange(car,sample); }
}
