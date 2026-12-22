#include "plugin/script_tick.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <vector>

#include "core/thread_choice.h"
#include "plugin/game_clock.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/lights.h"
#include "plugin/natives.h"
#include "kinhook/core/types.hpp"
#include "kinhook/hooks/hook_engine.hpp"

namespace gta6d::script_tick {
namespace {

constexpr uint64_t kPlayerPedId = 0x6471F11FF69D8A77ull;
constexpr uint64_t kGetFrameCount = 0x030EFF3E882056A7ull;
constexpr uint64_t kGetIdOfThisThread = 0x9410969FAAADA3CBull;
constexpr int64_t kElectFrames = 60;   // frames an election watches the callers for
constexpr int64_t kLostFrames = 90;    // frames without the elected thread before another is elected
constexpr uint32_t kDrainMs = 5000;

kinhook::hooks::InlineHook g_hook;
uintptr_t g_target = 0;                 // PLAYER_PED_ID's handler in the game
natives::Handler g_frame_count = nullptr;
natives::Handler g_this_thread = nullptr;
std::atomic<bool> g_hooked{false};
std::atomic<bool> g_gone{true};         // the handler starts with its own bytes
std::atomic<int> g_inside{0};
std::atomic<bool> g_ticking{false};

// Owned by the tick (one at a time, g_ticking).
int64_t g_last_frame = -1;
int64_t g_frame_seen = -1;   // the last a script called in, the director's tick or not
int64_t g_elect_start = -1;
int64_t g_chosen = -1;
int64_t g_chosen_seen = 0;
struct Seen {
  int64_t id, frames, last;
};
std::vector<Seen> g_seen;
LARGE_INTEGER g_last_count{};
double g_counts_per_second = 0;
int64_t g_rate_since = 0;
uint64_t g_rate_ticks = 0;

std::atomic<uint32_t> g_tick_thread{0};
std::mutex g_state_mutex;
State g_state;
std::atomic<int64_t> g_last_tick_count{0};

struct Step {
  void (*step)(float);
  const char* name;
};
std::vector<Step> g_steps;
std::mutex g_costs_mutex;
PartCosts g_costs;

std::mutex g_jobs_mutex;
std::vector<std::function<void()>> g_jobs;

struct Inside {
  Inside() { g_inside.fetch_add(1, std::memory_order_acq_rel); }
  ~Inside() { g_inside.fetch_sub(1, std::memory_order_acq_rel); }
};

int64_t CallInt(natives::Handler handler) {
  uint64_t ret[4] = {};
  natives::Context context{nullptr, ret, 0, 1};
  handler(&context);
  return static_cast<int64_t>(static_cast<int32_t>(ret[0]));
}

// True when this call is the elected script thread's: the tick runs.
bool Elected(int64_t frame, int64_t thread) {
  if (g_chosen >= 0) {
    if (thread == g_chosen) {
      g_chosen_seen = frame;
      return true;
    }
    if (frame - g_chosen_seen < kLostFrames) return false;
    log::Line("tick: game script thread %lld stopped: electing another", static_cast<long long>(g_chosen));
    g_chosen = -1;
    g_elect_start = -1;
  }
  if (g_elect_start < 0 || frame < g_elect_start) {
    g_elect_start = frame;
    g_seen.clear();
  }
  auto it = std::find_if(g_seen.begin(), g_seen.end(), [&](const Seen& s) { return s.id == thread; });
  if (it == g_seen.end()) g_seen.push_back({thread, 1, frame});
  else if (it->last != frame) {
    it->frames++;
    it->last = frame;
  }
  if (frame - g_elect_start < kElectFrames || g_seen.empty()) return false;
  // The game's flow (thread 2) over one that called a frame or two more (core/thread_choice.h).
  std::vector<ThreadCalls> calls;
  calls.reserve(g_seen.size());
  for (const Seen& s : g_seen) calls.push_back({s.id, s.frames});
  g_chosen = ElectedThread(calls);
  const auto best = std::find_if(g_seen.begin(), g_seen.end(), [](const Seen& s) { return s.id == g_chosen; });
  g_chosen_seen = frame;
  log::Line("tick: running in game script thread %lld (it called on %lld of %lld frames; %zu threads seen)",
            static_cast<long long>(g_chosen), static_cast<long long>(best->frames),
            static_cast<long long>(frame - g_elect_start), g_seen.size());
  return g_chosen == thread;
}

void RunJobs() {
  std::vector<std::function<void()>> jobs;
  {
    std::lock_guard<std::mutex> lock(g_jobs_mutex);
    jobs.swap(g_jobs);
  }
  if (jobs.empty()) return;
  {
    Timed timed("jobs posted by other threads");
    for (auto& job : jobs) job();
  }
  {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_state.jobs += jobs.size();
  }
}

void Tick() {
  const int64_t frame = CallInt(g_frame_count);
  if (frame == g_last_frame) return;
  if (frame != g_frame_seen) {
    g_frame_seen = frame;
    game_clock::NewFrame(frame);
  }
  const int64_t thread = CallInt(g_this_thread);
  if (thread <= 0) return;
  if (!Elected(frame, thread)) {
    // The flow script misses frames. One-frame lights must still be submitted on those frames.
    lights::DrawOnce(frame);  // Keep lights alive even during script re-election.
    return;
  }
  g_last_frame = frame;

  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  if (g_counts_per_second == 0) {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    g_counts_per_second = static_cast<double>(frequency.QuadPart);
  }
  const double wall = g_last_count.QuadPart ? static_cast<double>(now.QuadPart - g_last_count.QuadPart) / g_counts_per_second : 0.0;
  game_clock::Step(wall);
  // The steps are given the seconds on the wall; what goes with the game's people and vehicles asks game_clock.
  const float seconds = static_cast<float>(game_clock::Last().real);
  g_last_count = now;
  g_last_tick_count.store(now.QuadPart);

  g_tick_thread.store(GetCurrentThreadId());
  {
    Timed whole("the whole tick");
    for (const Step& step : g_steps) {
      Timed timed(step.name);
      step.step(seconds);
    }
    lights::DrawOnce(frame);
    RunJobs();
  }
  g_tick_thread.store(0);

  ++g_rate_ticks;
  std::lock_guard<std::mutex> lock(g_state_mutex);
  g_state.ticks++;
  g_state.frame = frame;
  g_state.script_thread = g_chosen;
  g_state.os_thread = GetCurrentThreadId();
  g_state.seconds = seconds;
  if (!g_rate_since) g_rate_since = now.QuadPart;
  const double span = static_cast<double>(now.QuadPart - g_rate_since) / g_counts_per_second;
  if (span >= 1.0) {
    g_state.rate = static_cast<double>(g_rate_ticks) / span;
    g_rate_ticks = 0;
    g_rate_since = now.QuadPart;
  }
}

uint32_t TickGuarded() {
  __try {
    Tick();
    return 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return GetExceptionCode();
  }
}

// A call that arrives while the detour is being taken out: the handler's own first bytes are back
// in a moment, and it goes in through them.
void WaitForOwnBytes() {
  for (int i = 0; i < 2000 && !g_gone.load(std::memory_order_acquire); ++i) Sleep(1);
}

void OnPlayerPedId(natives::Context* context) {
  Inside inside;
  const auto admitted = g_hook.Rundown().TryEnter();
  if (!admitted) {
    WaitForOwnBytes();
    reinterpret_cast<natives::Handler>(g_target)(context);
    return;
  }
  bool idle = false;
  if (context->argc >= 0 && g_ticking.compare_exchange_strong(idle, true)) {
    const uint32_t fault = TickGuarded();
    if (fault) {
      g_tick_thread.store(0);
      std::lock_guard<std::mutex> lock(g_state_mutex);
      if (g_state.faults++ < 16) log::Line("tick: faulted (0x%08X)", fault);
      g_state.last_fault = fault;
    }
    g_ticking.store(false);
  }
  g_hook.Original<natives::Handler>()(context);
}

}  // namespace

bool Install(std::string* error) {
  if (g_hooked.load()) return true;
  const uintptr_t ped = natives::HandlerOf(kPlayerPedId);
  const uintptr_t frames = natives::HandlerOf(kGetFrameCount);
  const uintptr_t thread = natives::HandlerOf(kGetIdOfThisThread);
  if (!ped || !frames || !thread) {
    *error = "PLAYER_PED_ID, GET_FRAME_COUNT or GET_ID_OF_THIS_THREAD is not in this game build";
    return false;
  }
  g_frame_count = reinterpret_cast<natives::Handler>(frames);
  g_this_thread = reinterpret_cast<natives::Handler>(thread);
  g_target = ped;
  g_gone.store(false);
  kinhook::hooks::InlineHookConfig config;
  config.name = "PLAYER_PED_ID";
  config.target = ped;
  config.detour = reinterpret_cast<uintptr_t>(&OnPlayerPedId);
  // The handler's first instructions, as this build has them: push rsi; push rdi; push rbx; sub rsp, 30h.
  // Another script hook's detour there (ViceHook's) is refused rather than chained over.
  config.preimages.push_back({"PLAYER_PED_ID prologue", ped, "56 57 53 48 83 EC 30 83 79 10 00 48 89 CE"});
  kinhook::Status status = g_hook.Install(config);
  if (!status) {
    // With no free memory within reach of the game's image the detour is the long jump: 14 bytes,
    // which are exactly the first six instructions (checked above), none of them a jump's target.
    log::Line("tick: the near detour did not go in (%s %s): trying the long one", kinhook::StatusCodeName(status.code),
              status.detail.c_str());
    config.allow_far_patch = true;
    status = g_hook.Install(config);
  }
  if (!status) {
    g_gone.store(true);
    *error = std::string("cannot route PLAYER_PED_ID through the plugin: ") + kinhook::StatusCodeName(status.code) +
             (status.detail.empty() ? "" : ": " + status.detail);
    return false;
  }
  // The plugin's own calls skip the detour.
  natives::Rebind(kPlayerPedId, g_hook.trampoline());
  g_hooked.store(true);
  {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_state.hooked = true;
  }
  log::Line("tick: on PLAYER_PED_ID at game+0x%llX", static_cast<unsigned long long>(ped - game_image::Get().base));
  return true;
}

bool Remove() {
  if (!g_hooked.load()) return true;
  natives::Rebind(kPlayerPedId, g_target);
  const kinhook::Status intact = g_hook.VerifyIntegrity();
  if (!intact) {
    log::Line("tick: PLAYER_PED_ID was patched again by someone else: leaving the detour in");
    natives::Rebind(kPlayerPedId, g_hook.trampoline());
    return false;
  }
  const kinhook::Status status = g_hook.Remove(kDrainMs);
  if (!status) {
    log::Line("tick: PLAYER_PED_ID could not be given back cleanly: %s %s", kinhook::StatusCodeName(status.code),
              status.detail.c_str());
    if (g_hook.installed()) {
      g_hook.Rundown().Reset();
      natives::Rebind(kPlayerPedId, g_hook.trampoline());
    }
    return false;
  }
  g_gone.store(true);
  g_hooked.store(false);
  const ULONGLONG deadline = GetTickCount64() + kDrainMs;
  while (g_inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
  const bool clean = g_inside.load(std::memory_order_acquire) == 0;
  if (clean) Sleep(50);
  else log::Line("tick: a script thread is still inside the plugin");
  {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_state.hooked = false;
  }
  // Jobs nobody will run any more are dropped: their askers time out.
  {
    std::lock_guard<std::mutex> lock(g_jobs_mutex);
    g_jobs.clear();
  }
  if (clean) log::Line("tick: out, PLAYER_PED_ID is the game's own again");
  return clean;
}

State Get() {
  State state;
  {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    state = g_state;
  }
  const int64_t last = g_last_tick_count.load();
  if (last && g_counts_per_second > 0) {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    state.age_ms = static_cast<double>(now.QuadPart - last) * 1000.0 / g_counts_per_second;
  }
  return state;
}

bool OnThread() {
  const uint32_t thread = g_tick_thread.load();
  return thread != 0 && thread == GetCurrentThreadId();
}

void AddFrame(void (*step)(float seconds), const char* name) { g_steps.push_back({step, name}); }

void Count(const char* name, double ms) {
  std::lock_guard<std::mutex> lock(g_costs_mutex);
  g_costs.Add(name, ms);
}

std::vector<PartCost> Costs() {
  std::lock_guard<std::mutex> lock(g_costs_mutex);
  return g_costs.Sorted();
}

void ClearCosts() {
  std::lock_guard<std::mutex> lock(g_costs_mutex);
  g_costs.Clear();
}

void Post(std::function<void()> job) {
  std::lock_guard<std::mutex> lock(g_jobs_mutex);
  g_jobs.push_back(std::move(job));
}

bool Run(const std::function<void()>& job, uint32_t timeout_ms, std::string* error) {
  if (OnThread()) {
    job();
    return true;
  }
  if (!g_hooked.load()) {
    if (error) *error = "the plugin is not on the game's script thread";
    return false;
  }
  struct Wait {
    std::mutex mutex;
    std::condition_variable done_cv;
    bool done = false;
    bool given_up = false;
  };
  auto wait = std::make_shared<Wait>();
  // The job runs under the wait's lock: an asker whose time is up while the job runs waits for it to
  // end (its wait takes the lock again), so what the job writes to is still there.
  Post([wait, job] {
    {
      std::lock_guard<std::mutex> lock(wait->mutex);
      if (wait->given_up) return;   // its asker has gone: what it would write to may be gone too
      job();
      wait->done = true;
    }
    wait->done_cv.notify_all();
  });
  std::unique_lock<std::mutex> lock(wait->mutex);
  if (wait->done_cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] { return wait->done; })) return true;
  wait->given_up = true;
  if (error) *error = "the game's scripts did not run in time (loading, paused, or in a menu)";
  return false;
}

}  // namespace gta6d::script_tick
