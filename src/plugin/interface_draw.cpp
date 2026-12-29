#include "plugin/interface_draw.h"

#include <windows.h>

#include <atomic>
#include <mutex>

#include "plugin/game_image.h"
#include "plugin/log.h"
#include "kinhook/core/memory.hpp"
#include "kinhook/core/types.hpp"
#include "kinhook/hooks/hook_engine.hpp"

namespace gta6d::interface_draw {
namespace {

constexpr uint32_t kBuild = 1794606036;           // Xbox Series 1.0.2.1
// Lays the first picture over the second (null: the one for the window) with one draw of three vertices. The game's
// interface phase ends with it, unless kPictureOfItsOwn is set; every caller hands it the interface's picture. Read in the
// game's code, not seen in the game yet.
constexpr uint32_t kLayOver = 0x125BA0;
constexpr uint32_t kPictureOfItsOwn = 0xA9438F4;  // a byte: the host lays the interface over the scene
constexpr uint32_t kDrainMs = 5000;

using LayFn = uint64_t (*)(void* interface_picture, void* over);

kinhook::hooks::InlineHook g_hook;
uintptr_t g_target = 0;
std::atomic<bool> g_hide{false};
std::atomic<bool> g_on{false};
std::atomic<bool> g_gone{true};
std::atomic<bool> g_left{false};           // the plugin leaves: it does not go in again
std::atomic<int> g_inside{0};
std::atomic<uint64_t> g_calls{0};
std::atomic<uint64_t> g_skipped{0};
std::mutex g_install;                      // one goes in or out at a time

struct Inside {
  Inside() { g_inside.fetch_add(1, std::memory_order_acq_rel); }
  ~Inside() { g_inside.fetch_sub(1, std::memory_order_acq_rel); }
};

void WaitForOwnBytes() {
  for (int i = 0; i < 2000 && !g_gone.load(std::memory_order_acquire); ++i) Sleep(1);
}

// On the game's drawing thread, in every frame: no lock, and nothing of the game's is touched.
uint64_t OnLay(void* interface_picture, void* over) {
  Inside inside;
  const auto admitted = g_hook.Rundown().TryEnter();
  if (!admitted) {
    WaitForOwnBytes();
    return reinterpret_cast<LayFn>(g_target)(interface_picture, over);
  }
  g_calls.fetch_add(1, std::memory_order_relaxed);
  if (g_hide.load(std::memory_order_acquire)) {
    g_skipped.fetch_add(1, std::memory_order_release);
    return 0;   // nobody looks at it
  }
  return g_hook.Original<LayFn>()(interface_picture, over);
}

// Waits for the calls that came to the detour, and for one that is only about to leave it.
bool NobodyInside() {
  const ULONGLONG deadline = GetTickCount64() + kDrainMs;
  while (g_inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
  if (g_inside.load(std::memory_order_acquire) != 0) {
    log::Line("interface draw: a thread is still inside the plugin");
    return false;
  }
  Sleep(50);
  return true;
}

bool ThisBuild() {
  const game_image::Image& image = game_image::Get();
  return image.base && image.timestamp == kBuild;
}

}  // namespace

bool Install(std::string* error) {
  std::lock_guard<std::mutex> installing(g_install);
  if (g_left.load()) {
    *error = "the plugin is leaving";
    return false;
  }
  if (g_on.load()) return true;
  if (!ThisBuild()) {
    *error = "it needs game build 1.0.2.1";
    return false;
  }
  g_target = game_image::Get().base + kLayOver;
  g_hook.Rundown();   // made here, so that no thread of the game's is the first to ask for it
  g_hide.store(false);
  g_gone.store(false);
  kinhook::hooks::InlineHookConfig config;
  config.name = "the game's interface routine";
  config.target = g_target;
  config.detour = reinterpret_cast<uintptr_t>(&OnLay);
  // The routine's first instructions, as this build has them: eight pushes; sub rsp, 128h; vmovaps [rsp+110h], xmm7;
  // vmovaps [rsp+100h], xmm6. Anything else there is somebody else's patch.
  config.preimages.push_back({"interface routine prologue", g_target,
                              "41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC 28 01 00 00 "
                              "C5 F8 29 BC 24 10 01 00 00 C5 F8 29 B4 24 00 01 00 00"});
  const kinhook::Status status = g_hook.Install(config);
  if (!status) {
    g_gone.store(true);
    *error = std::string("the game's interface routine cannot be hooked: ") + kinhook::StatusCodeName(status.code) +
             (status.detail.empty() ? "" : ": " + status.detail);
    return false;
  }
  g_on.store(true, std::memory_order_release);
  log::Line("interface draw: the plugin is on the routine that lays the game's interface over its picture, at game+0x%X", kLayOver);
  return true;
}

bool Remove() {
  std::lock_guard<std::mutex> removing(g_install);
  g_hide.store(false, std::memory_order_release);   // whatever comes of it, the interface is there again
  if (!g_on.load()) return !g_target || NobodyInside();
  const kinhook::Status intact = g_hook.VerifyIntegrity();
  if (!intact) {
    log::Line("interface draw: the routine was patched again by someone else: leaving the detour in");
    return false;
  }
  const kinhook::Status status = g_hook.Remove(kDrainMs);
  if (!status) {
    log::Line("interface draw: the routine could not be given back cleanly: %s %s", kinhook::StatusCodeName(status.code), status.detail.c_str());
    if (g_hook.installed()) {
      g_hook.Rundown().Reset();   // still in: calls go through it as before
    } else {
      g_gone.store(true);
      g_on.store(false);
    }
    return false;
  }
  g_gone.store(true);
  g_on.store(false);
  if (!NobodyInside()) return false;
  log::Line("interface draw: the game's interface routine is its own again");
  return true;
}

bool Leave() {
  g_left.store(true);
  return Remove();
}

void Hide(bool hide) { g_hide.store(hide && g_on.load(std::memory_order_acquire) && !g_left.load(), std::memory_order_release); }
bool Hiding() { return g_hide.load(std::memory_order_acquire); }
bool In() { return g_on.load(std::memory_order_acquire); }

void Count(uint64_t* calls, uint64_t* skipped) {
  *skipped = g_skipped.load(std::memory_order_acquire);
  *calls = g_calls.load(std::memory_order_acquire);
}

int PictureOfItsOwn() {
  uint8_t own = 0;
  if (!ThisBuild() || !kinhook::memory::ReadSafe(game_image::Get().base + kPictureOfItsOwn, &own, sizeof own)) return -1;
  return own ? 1 : 0;
}

}  // namespace gta6d::interface_draw
