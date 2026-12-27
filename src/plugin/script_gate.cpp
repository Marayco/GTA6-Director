#include "plugin/script_gate.h"

#include <windows.h>

#include <atomic>
#include <mutex>

#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "kinhook/core/types.hpp"
#include "kinhook/hooks/hook_engine.hpp"

namespace gta6d::script_gate {
namespace {

constexpr uint64_t kStartNewScriptWithNameHash = 0x5ACCC56D14E3983Cull;
constexpr uint64_t kGetIdOfThisThread = 0x9410969FAAADA3CBull;
constexpr uint64_t kIteratorReset = 0x232797B2C6C7D147ull;
constexpr uint64_t kIteratorNext = 0x817C8283C31C04E9ull;
constexpr uint64_t kHashOfThread = 0xCA4D7C2F8DB34762ull;
constexpr uint64_t kIsThreadActive = 0x27059BE8B91651C9ull;
constexpr uint64_t kGetEntityScript = 0x5B4D4934A2E49B9Eull;
constexpr uint64_t kRequestThreadExit = 0xA8529B93821B9BCEull;
constexpr uint32_t kDrainMs = 5000;

kinhook::hooks::InlineHook g_hook;
uintptr_t g_target = 0;
natives::Handler g_this_thread = nullptr;
std::atomic<bool> g_on{false};
std::atomic<bool> g_gone{true};
std::atomic<bool> g_left{false};           // the plugin leaves: it does not go in again
std::mutex g_install;                      // one goes in or out at a time
std::atomic<int> g_inside{0};
std::atomic<uint32_t> g_held[kMostHeld];   // 0 is an empty place
std::atomic<uint64_t> g_starts{0};
std::atomic<uint64_t> g_refused{0};

std::mutex g_mutex;
std::vector<Start> g_last;

struct Inside {
  Inside() { g_inside.fetch_add(1, std::memory_order_acq_rel); }
  ~Inside() { g_inside.fetch_sub(1, std::memory_order_acq_rel); }
};

void Note(const Start& start) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_last.size() >= kKept) g_last.erase(g_last.begin());
  g_last.push_back(start);
}

int32_t CallerThread() {
  if (!g_this_thread) return 0;
  uint64_t ret[4] = {};
  natives::Context context{nullptr, ret, 0, 1};
  g_this_thread(&context);
  return static_cast<int32_t>(ret[0]);
}

void WaitForOwnBytes() {
  for (int i = 0; i < 2000 && !g_gone.load(std::memory_order_acquire); ++i) Sleep(1);
}

void OnStart(natives::Context* context) {
  Inside inside;
  const auto admitted = g_hook.Rundown().TryEnter();
  if (!admitted) {
    WaitForOwnBytes();
    reinterpret_cast<natives::Handler>(g_target)(context);
    return;
  }
  const auto original = g_hook.Original<natives::Handler>();
  // A negative count is the game asking the handler for its own id, not a call.
  if (context->argc < 1 || !context->args) {
    original(context);
    return;
  }
  Start start;
  start.hash = static_cast<uint32_t>(context->args[0]);
  start.by_thread = CallerThread();
  start.at = GetTickCount64();
  for (int i = 0; i < 4 && i < context->argc; ++i) start.cells[i] = context->args[i];
  g_starts.fetch_add(1);
  if (!g_left.load(std::memory_order_acquire) && Held(start.hash)) {   // the plugin gone, nobody could let it start again
    start.refused = true;
    if (context->ret) context->ret[0] = 0;
    if (g_refused.fetch_add(1) < 8) log::Line("scripts: 0x%08X was not started (held), asked by thread %d", start.hash, start.by_thread);
    Note(start);
    return;
  }
  original(context);
  if (context->ret) start.result = static_cast<uint32_t>(context->ret[0]);
  Note(start);
}

}  // namespace

bool Install(std::string* error) {
  std::lock_guard<std::mutex> installing(g_install);
  if (g_left.load()) {
    *error = "the plugin is leaving";
    return false;
  }
  if (g_on.load()) return true;
  const uintptr_t target = natives::HandlerOf(kStartNewScriptWithNameHash);
  const uintptr_t thread = natives::HandlerOf(kGetIdOfThisThread);
  if (!target || !thread) {
    *error = "START_NEW_SCRIPT_WITH_NAME_HASH is not in this game build";
    return false;
  }
  g_this_thread = reinterpret_cast<natives::Handler>(thread);
  g_target = target;
  g_gone.store(false);
  kinhook::hooks::InlineHookConfig config;
  config.name = "START_NEW_SCRIPT_WITH_NAME_HASH";
  config.target = target;
  config.detour = reinterpret_cast<uintptr_t>(&OnStart);
  // The handler's first instructions, as this build has them: push rsi; sub rsp, 30h;
  // cmp dword [rcx+10h], 0; mov rsi, rcx. Anything else there is somebody else's patch.
  config.preimages.push_back({"START_NEW_SCRIPT_WITH_NAME_HASH prologue", target, "56 48 83 EC 30 83 79 10 00 48 89 CE"});
  const kinhook::Status status = g_hook.Install(config);
  if (!status) {
    g_gone.store(true);
    *error = std::string("cannot route START_NEW_SCRIPT_WITH_NAME_HASH through the plugin: ") +
             kinhook::StatusCodeName(status.code) + (status.detail.empty() ? "" : ": " + status.detail);
    return false;
  }
  // The plugin's own calls skip the detour.
  natives::Rebind(kStartNewScriptWithNameHash, g_hook.trampoline());
  g_on.store(true);
  log::Line("scripts: the gate is on START_NEW_SCRIPT_WITH_NAME_HASH at game+0x%llX",
            static_cast<unsigned long long>(target - game_image::Get().base));
  return true;
}

bool Remove() {
  std::lock_guard<std::mutex> removing(g_install);
  if (!g_on.load()) return true;
  natives::Rebind(kStartNewScriptWithNameHash, g_target);
  const kinhook::Status intact = g_hook.VerifyIntegrity();
  if (!intact) {
    log::Line("scripts: START_NEW_SCRIPT_WITH_NAME_HASH was patched again by someone else: leaving the detour in");
    natives::Rebind(kStartNewScriptWithNameHash, g_hook.trampoline());
    return false;
  }
  const kinhook::Status status = g_hook.Remove(kDrainMs);
  if (!status) {
    log::Line("scripts: START_NEW_SCRIPT_WITH_NAME_HASH could not be given back cleanly: %s %s",
              kinhook::StatusCodeName(status.code), status.detail.c_str());
    if (g_hook.installed()) {
      g_hook.Rundown().Reset();
      natives::Rebind(kStartNewScriptWithNameHash, g_hook.trampoline());
    }
    return false;
  }
  g_gone.store(true);
  g_on.store(false);
  const ULONGLONG deadline = GetTickCount64() + kDrainMs;
  while (g_inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
  const bool clean = g_inside.load(std::memory_order_acquire) == 0;
  if (clean) Sleep(50);
  else log::Line("scripts: a script thread is still inside the plugin");
  if (clean) log::Line("scripts: the gate is out");
  return clean;
}

bool Leave() {
  g_left.store(true);
  return Remove();
}

bool Left() { return g_left.load(); }

bool Held(uint32_t hash) {
  if (!hash) return false;
  for (auto& place : g_held) {
    if (place.load(std::memory_order_relaxed) == hash) return true;
  }
  return false;
}

bool Hold(uint32_t hash, bool held) {
  if (!hash) return false;
  if (!held) {
    for (auto& place : g_held) {
      uint32_t expected = hash;
      place.compare_exchange_strong(expected, 0);
    }
    return true;
  }
  if (Held(hash)) return true;
  for (auto& place : g_held) {
    uint32_t expected = 0;
    if (place.compare_exchange_strong(expected, hash)) return true;
  }
  return false;
}

State Get() {
  State state;
  state.on = g_on.load();
  state.starts = g_starts.load();
  state.refused = g_refused.load();
  for (auto& place : g_held) {
    const uint32_t hash = place.load();
    if (hash) state.held.push_back(hash);
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  state.last = g_last;
  return state;
}

std::vector<Thread> Threads() {
  std::vector<Thread> threads;
  if (!natives::Call(kIteratorReset).ok) return threads;
  for (int i = 0; i < 256; ++i) {
    const natives::Result next = natives::Call(kIteratorNext);
    if (!next.ok || next.Int() <= 0) break;
    Thread thread;
    thread.id = next.Int();
    thread.hash = HashOf(thread.id);
    thread.active = natives::Call(kIsThreadActive, natives::Args().I(thread.id).B(false)).Bool();
    threads.push_back(thread);
  }
  return threads;
}

int32_t ThisThread() { return natives::Call(kGetIdOfThisThread).Int(); }
int32_t OwnerOf(const natives::Entity& entity) {
  return entity.valid() ? natives::Call(kGetEntityScript, natives::Args().E(entity)).Int() : 0;
}
bool Nobodys(const natives::Entity& entity) {
  if (!entity.valid()) return false;
  const natives::Result owner = natives::Call(kGetEntityScript, natives::Args().E(entity));
  return owner.ok && owner.Int() == 0;
}
uint32_t HashOf(int32_t thread) {
  return static_cast<uint32_t>(natives::Call(kHashOfThread, natives::Args().I(thread)).cells[0]);
}

void AskToExit(int32_t thread) { natives::Call(kRequestThreadExit, natives::Args().I(thread)); }

}  // namespace gta6d::script_gate
