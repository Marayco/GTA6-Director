#include "plugin/body_cloth.h"

#include <windows.h>

#include <atomic>
#include <cstring>

#include <kinhook/core/memory.hpp>
#include <kinhook/core/types.hpp>
#include <kinhook/hooks/hook_engine.hpp>

#include "plugin/body_player.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/switched_off.h"

namespace gta6d::body_cloth {
namespace {

constexpr uint32_t kBuild = 1794606036u;   // Xbox Series 1.0.2.1
constexpr uint32_t kJobRva = 0x048B0590;
const uint8_t kJobStarts[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0xB8, 0x38, 0x84, 0x00, 0x00, 0xE8};
constexpr uint32_t kMostFrameBytes = 1u << 20;

using JobFn = uintptr_t (*)(uintptr_t job);

kinhook::hooks::InlineHook g_hook;
uintptr_t g_target = 0;
std::atomic<bool> g_gone{true};
std::atomic<int> g_inside{0};
std::atomic<bool> g_faulted{false}, g_allowed{true};
std::atomic<uint64_t> g_jobs{0}, g_unknown{0}, g_followed{0};
int g_checked = 0;   // 1 the job is where 1.0.2.1 has it, -1 not

struct Found {
  uintptr_t skeleton = 0;
  float* frame = nullptr;
  uint32_t bytes = 0;
  const BoneChannels* channels = nullptr;
};

// Whose cloth it is and where its numbers are. 1 found, 0 the frame is laid out in another way, -1 a fault.
int Read(uintptr_t job, Found* found) {
  __try {
    const auto at = [](uintptr_t address) { return *reinterpret_cast<const uintptr_t*>(address); };
    const uintptr_t frame = at(job + 0x28), layout = at(job + 0x30), component = at(job + 0x38);
    if (!frame || !layout || !component) return 0;
    const uintptr_t own = component + 8;   // the layout the bones' places are for
    if (at(layout + 0x28) != at(own + 0x28)) return 0;
    const uint32_t bytes = *reinterpret_cast<const uint32_t*>(layout + 0x34);
    if (bytes != *reinterpret_cast<const uint32_t*>(own + 0x34) || bytes < 4 || bytes > kMostFrameBytes) return 0;
    const uintptr_t places = at(component + 0x88), body = at(component + 0x98);
    if (!places || !body) return 0;
    const uintptr_t pose = at(body + 0x80);
    if (!pose) return 0;
    found->skeleton = at(pose + 0x40);
    found->frame = reinterpret_cast<float*>(frame);
    found->bytes = bytes;
    found->channels = reinterpret_cast<const BoneChannels*>(places + 0x20);
    return found->skeleton ? 1 : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}

void BeforeTheJob(uintptr_t job) {
  if (!job || g_faulted.load(std::memory_order_relaxed) || !g_allowed.load(std::memory_order_relaxed) || !body_player::Plays()) return;
  g_jobs.fetch_add(1, std::memory_order_relaxed);
  Found found;
  const int read = Read(job, &found);
  if (read < 0) {
    g_faulted = true;
  } else if (read == 0) {
    g_unknown.fetch_add(1, std::memory_order_relaxed);
  } else {
    const int written = body_player::AtTheCloth(found.skeleton, found.frame, found.bytes / sizeof(float), found.channels);
    if (written < 0) g_faulted = true;
    if (written > 0) g_followed.fetch_add(1, std::memory_order_relaxed);
  }
}

uintptr_t OnJob(uintptr_t job) {
  g_inside.fetch_add(1, std::memory_order_acq_rel);
  const auto admitted = g_hook.Rundown().TryEnter();
  uintptr_t result = 0;
  if (!admitted) {
    // The hook is on its way out: the job's own first bytes are back in a moment.
    for (int i = 0; i < 2000 && !g_gone.load(std::memory_order_acquire); ++i) Sleep(1);
    result = reinterpret_cast<JobFn>(g_target)(job);
  } else {
    BeforeTheJob(job);
    result = g_hook.Original<JobFn>()(job);
  }
  g_inside.fetch_sub(1, std::memory_order_acq_rel);
  return result;
}

}  // namespace

bool HookIn(std::string* why) {
  if (switched_off::Is(SwitchedPart::BodyCloth)) {
    *why = "it is switched off";
    return false;
  }
  if (g_hook.installed()) return true;
  if (g_checked == 0) {
    const game_image::Image& image = game_image::Get();
    g_target = image.base + kJobRva;
    uint8_t now[sizeof kJobStarts] = {};
    g_checked = image.base && image.timestamp == kBuild && kinhook::memory::ReadSafe(g_target, now, sizeof now) &&
                        std::memcmp(now, kJobStarts, sizeof now) == 0 ? 1 : -1;
    if (g_checked < 0) log::Line("movement: the game's cloth job is not where 1.0.2.1 has it: clothes hang as the game's own animation has them");
  }
  if (g_checked < 0) {
    *why = "the game's cloth job is not where build 1.0.2.1 has it";
    return false;
  }
  kinhook::hooks::InlineHookConfig config;
  config.name = "the game's cloth";
  config.target = g_target;
  config.detour = reinterpret_cast<uintptr_t>(&OnJob);
  g_gone = false;
  if (const kinhook::Status status = g_hook.Install(config); !status) {
    g_gone = true;
    g_checked = -1;
    *why = "the game's cloth job could not be hooked";
    log::Line("movement: %s", why->c_str());
    return false;
  }
  log::Line("movement: clothes follow the recorded bodies");
  return true;
}

void Allow(bool on) { g_allowed = on; }

State Get() {
  State state;
  state.in = g_hook.installed();
  state.allowed = g_allowed && !switched_off::Is(SwitchedPart::BodyCloth);
  state.faulted = g_faulted;
  state.jobs = g_jobs;
  state.unknown = g_unknown;
  state.followed = g_followed;
  return state;
}

bool Remove() {
  if (!g_hook.installed()) return true;
  // Another mod that hooked it after us calls on into ours: taking it out would take theirs out with it.
  if (!g_hook.VerifyIntegrity()) {
    log::Line("movement: the game's cloth job was changed again by someone else: leaving the hook in");
    return false;
  }
  if (const kinhook::Status status = g_hook.Remove(2000); !status) {
    if (g_hook.installed()) g_hook.Rundown().Reset();   // still in: calls go through it as before
    log::Line("movement: the game's cloth job could not be given back cleanly");
    return false;
  }
  g_gone.store(true, std::memory_order_release);
  const uint64_t deadline = GetTickCount64() + 2000;
  while (g_inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
  const bool clean = g_inside.load(std::memory_order_acquire) == 0;
  if (clean) Sleep(50);
  return clean;
}

}  // namespace gta6d::body_cloth
