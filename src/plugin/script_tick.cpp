#include "plugin/script_tick.h"

#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/game_start.h"
#include "core/guarded_call.h"
#include "core/leaving_wait.h"
#include "core/script_binding.h"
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
kinhook::hooks::InlineHook g_update_all_hook;
using UpdateAllFn = void (*)(uint8_t);
using GetThreadFn = void* (*)(uint32_t);
using ScopeEnterFn = void (*)(void* thread, void* machine, void* scope, uint8_t enter_vm, uint32_t run_id);
using ScopeLeaveFn = void (*)(void* scope);
uintptr_t g_update_all_target = 0;
GetThreadFn g_get_thread = nullptr;
ScopeEnterFn g_scope_enter = nullptr;
ScopeLeaveFn g_scope_leave = nullptr;
std::atomic<bool> g_update_all_hooked{false};
std::atomic<bool> g_update_all_seen{false};
void** g_slot = nullptr;                      // scarlett-gut .nvid indirect-jump slot, when PLAYER_PED_ID detours via .nvi
std::atomic<uintptr_t> g_slot_original{0};    // original HAL detour target held in *g_slot
uintptr_t g_target = 0;                       // PLAYER_PED_ID's handler in the game
const uint8_t kPlayerPedStarts[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE};
// Per-game-frame script manager update (rage::scrThread::UpdateAll, 1.0.2.1): runs on 100% of game frames
// inside CTheScripts::Process while the global script lock and TLS in-scripts flag are held.
constexpr uintptr_t kUpdateAllRva = 0x3DEC110;
constexpr uintptr_t kGetThreadRva = 0x4F61F30;
constexpr uintptr_t kScopeEnterRva = 0x66080;
constexpr uintptr_t kScopeLeaveRva = 0x65FD0;
const uint8_t kUpdateAllStarts[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00, 0x89, 0xCB};
const uint8_t kGetThreadStarts[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x85, 0xC9, 0x75, 0x08, 0x31, 0xC0, 0x48, 0x83, 0xC4, 0x20, 0x5E};
const uint8_t kScopeEnterStarts[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x4C, 0x8D, 0x7C};
const uint8_t kScopeLeaveStarts[] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x20};
natives::Handler g_frame_count = nullptr;
natives::Handler g_this_thread = nullptr;
std::atomic<bool> g_hooked{false};
std::atomic<bool> g_gone{true};         // the handler starts with its own bytes
std::atomic<int> g_inside{0};
std::atomic<bool> g_ticking{false};
std::atomic<uint64_t> g_stood_in{0};
std::atomic<uint32_t> g_faults{0};
std::atomic<bool> g_leaving{false};      // the plugin is on its way out (BeginLeaving)
std::atomic<uint32_t> g_stood_ms{0};     // waited since then for scripts that did not run (core/leaving_wait.h)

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
uintptr_t g_chosen_script = 0;   // the elected thread, as the machine has it while it calls
std::atomic<uintptr_t> g_chosen_program{0};   // active scrProgram* observed while g_chosen runs PLAYER_PED_ID
bool g_can_stand_in = false;     // this build's way of keeping the running script is the one known here
LARGE_INTEGER g_last_count{};
double g_counts_per_second = 0;
int64_t g_rate_since = 0;
uint64_t g_rate_ticks = 0;

// Set in the process's environment once the game's scripts ran under any copy of the plugin (GameStarts).
constexpr const wchar_t* kScriptsRan = L"GTA6D_SCRIPTS_RAN";

std::atomic<uint32_t> g_tick_thread{0};
std::atomic<uint32_t> g_last_thread{0};   // the last it was, kept after the tick
std::mutex g_state_mutex;
State g_state;
std::atomic<int64_t> g_last_tick_count{0};

struct Step {
  void (*step)(float);
  const char* name;
  PartFaults faults;
  double spent = 0;         // seconds of the last second or so
  uint64_t said_at = 0;     // GetTickCount64 when the log was last told that it is slow
};
std::vector<Step> g_steps;
std::mutex g_costs_mutex;
std::vector<PartCost> g_cost_parts;
std::unordered_map<const char*, size_t> g_cost_index;

struct CostSample {
  const char* name = "";
  double ms = 0;
};
constexpr size_t kTickCostBatch = 256;
CostSample g_tick_cost_batch[kTickCostBatch];
size_t g_tick_cost_count = 0;

uint32_t ThisWindowsThread() { return __readgsdword(0x48); }

void AddCostLocked(const char* name, double ms) {
  PartCost* part = nullptr;
  const auto it = g_cost_index.find(name);
  if (it != g_cost_index.end()) {
    part = &g_cost_parts[it->second];
  } else {
    for (size_t i = 0; i < g_cost_parts.size(); ++i) {
      if (g_cost_parts[i].name == name || std::strcmp(g_cost_parts[i].name, name) == 0) {
        part = &g_cost_parts[i];
        break;
      }
    }
    if (!part) {
      const size_t idx = g_cost_parts.size();
      g_cost_parts.push_back(PartCost{});
      part = &g_cost_parts.back();
      part->name = name;
      part->average_ms = ms;
      g_cost_index.emplace(name, idx);
    }
  }
  part->last_ms = ms;
  part->average_ms += (ms - part->average_ms) * kPartCostAverageWeight;
  part->worst_ms = std::max(part->worst_ms, ms);
  part->total_ms += ms;
  ++part->runs;
}

void FlushTickCosts() {
  const size_t n = g_tick_cost_count;
  if (n == 0) return;
  g_tick_cost_count = 0;
  std::lock_guard<std::mutex> lock(g_costs_mutex);
  for (size_t i = 0; i < n; ++i) AddCostLocked(g_tick_cost_batch[i].name, g_tick_cost_batch[i].ms);
}

std::mutex g_jobs_mutex;
std::vector<std::function<void()>> g_jobs;
std::mutex g_vm_jobs_mutex;
std::vector<std::function<void()>> g_vm_jobs;
std::atomic<bool> g_has_vm_jobs{false};

// Where the game keeps which script it runs: a cell of the Windows thread's own storage has its script machine (one, on
// whichever thread of the game's runs the scripts that frame), and that the script thread it is running. The natives ask
// it whose call it is (game+0x4F61F00).
constexpr uintptr_t kAskWhoseCall = 0x4F61F00;
constexpr size_t kScriptMachine = 0x1478;
// How the game binds its machine to a thread (core/script_binding.h), and what is known of the routine: a jump to the part
// that takes the program and the variables from the thread, and writes them beside it.
constexpr uintptr_t kBind = 0x4F67760;
constexpr uint8_t kBinds[] = {0x48, 0x89, 0x51, 0x08, 0xE9, 0x07, 0x00, 0x00, 0x00};   // mov [rcx + 8], rdx; jmp
constexpr uint8_t kBindsRest[] = {0x48, 0x8B, 0x41, 0x08, 0x48, 0x85, 0xC0, 0x74, 0x10, 0x48, 0x8B, 0x90, 0x70, 0x02, 0x00, 0x00, 0x48, 0x8B, 0x80, 0xC0,
                                  0x02, 0x00, 0x00, 0xEB, 0x04, 0x31, 0xC0, 0x31, 0xD2, 0x48, 0x89, 0x41, 0x18, 0x48, 0x89, 0x51, 0x20, 0xC3};
void (*g_bind)(uintptr_t* machine, uintptr_t thread) = nullptr;
size_t g_storage = 0;   // the game's part among those of the thread's storage, in bytes

// Reads that place from the game's code. The game is an image Vodka maps itself, so its storage is not the first there is
// but one of Vodka's choosing, and what the code asked Windows for is a call to a few bytes that know which.
bool FindTheRunningScript(const game_image::Image& image) {
  const uintptr_t at = image.base + kAskWhoseCall, bind = image.base + kBind;
  if (std::max(at, bind) + 0x40 >= image.text_end) return false;
  constexpr uint8_t kAsks[] = {0x65, 0x48, 0x8B, 0x04, 0x25, 0x58, 0x00, 0x00, 0x00};   // mov rax, gs:[58h]
  constexpr uint8_t kReads[] = {0x48, 0x8B, 0x00, 0x48, 0x8B, 0x90, 0x78, 0x14, 0x00, 0x00};   // mov rax, [rax]; mov rdx, [rax + 1478h]
  const auto is = [](uintptr_t where, const auto& bytes) { return std::memcmp(reinterpret_cast<const void*>(where), bytes, sizeof(bytes)) == 0; };
  if (!is(at + sizeof(kAsks), kReads) || !is(bind, kBinds) || !is(bind + 0x10, kBindsRest)) return false;
  g_bind = reinterpret_cast<decltype(g_bind)>(bind);
  g_storage = 0;
  if (is(at, kAsks)) return true;
  if (*reinterpret_cast<const uint8_t*>(at) != 0xE8) return false;
  int32_t to = 0;
  std::memcpy(&to, reinterpret_cast<const void*>(at + 1), sizeof(to));
  const uintptr_t asks = at + 5 + static_cast<intptr_t>(to);
  constexpr uint8_t kAdds[] = {0x48, 0x8D, 0x80};   // lea rax, [rax + ...]
  uint32_t part = 0;
  MEMORY_BASIC_INFORMATION memory{};
  if (!VirtualQuery(reinterpret_cast<const void*>(asks), &memory, sizeof(memory)) || memory.State != MEM_COMMIT || (memory.Protect & PAGE_NOACCESS) ||
      !is(asks, kAsks) || !is(asks + sizeof(kAsks), kAdds)) {
    return false;
  }
  std::memcpy(&part, reinterpret_cast<const void*>(asks + sizeof(kAsks) + sizeof(kAdds)), sizeof(part));
  g_storage = part;
  return part % 8 == 0 && part < 0x2000;
}
// The machine, within a script's call only; null when no script runs.
uintptr_t* Machine() {
  const auto game = *reinterpret_cast<char* const*>(__readgsqword(0x58) + g_storage);
  return *reinterpret_cast<uintptr_t* const*>(game + kScriptMachine);
}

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

// The elected thread does not call in every frame (one in 20 to 60, in runs one in 10: seen 2026-12-22), and a frame without
// a tick was drawn with the camera of the one before while the world had moved on: a car followed by it jumped a metre away
// and back. Whichever script calls first then stands in for it: for the time of the tick the machine is told that it runs the
// elected one, so that all that is made and set stays that thread's. `own` puts it back at the end of the tick.
bool StandsIn(ScriptBinding* own) {
  uintptr_t* const machine = g_chosen_script ? own->machine() : nullptr;
  if (!machine) return false;
  own->Lend();
  const uintptr_t was = machine[ScriptBinding::kThread];
  machine[ScriptBinding::kThread] = g_chosen_script;
  if (CallInt(g_this_thread) == g_chosen) {
    g_bind(machine, g_chosen_script);
    return true;
  }
  machine[ScriptBinding::kThread] = was;
  g_chosen_script = 0;   // it has ended
  return false;
}

void CaptureChosenProgram(uintptr_t* machine) {
  if (!machine) return;
  const uintptr_t table = machine[0];
  if (!game_image::Contains(table)) return;
  const uintptr_t fn = *reinterpret_cast<const uintptr_t*>(table + 0x20);
  if (!game_image::Contains(fn)) return;
  const uintptr_t prog = reinterpret_cast<uintptr_t (*)(uintptr_t*)>(fn)(machine);
  if (prog) g_chosen_program.store(prog, std::memory_order_release);
}

// True when the tick runs in this call: as the elected script thread's.
bool Elected(int64_t frame, int64_t thread, ScriptBinding* own) {
  if (g_chosen >= 0) {
    if (thread == g_chosen) {
      g_chosen_seen = frame;
      uintptr_t* const machine = own->machine();
      g_chosen_script = machine ? machine[ScriptBinding::kThread] : 0;
      if (machine) CaptureChosenProgram(machine);
      return true;
    }
    if (StandsIn(own)) {
      g_stood_in.fetch_add(1, std::memory_order_relaxed);
      return true;
    }
    if (frame - g_chosen_seen < kLostFrames) return false;
    log::Line("tick: game script thread %lld stopped: electing another", static_cast<long long>(g_chosen));
    g_chosen = -1;
    g_chosen_program.store(0, std::memory_order_release);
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

// A bug of the plugin's own, caught: the game goes on, and so does the rest of the frame.
void NoteFault(const char* what, uint32_t fault, const FaultInfo* info = nullptr) {
  g_faults.fetch_add(1, std::memory_order_relaxed);
  std::lock_guard<std::mutex> lock(g_state_mutex);
  g_state.last_fault = fault;
  if (g_state.faults++ < 16) {
    if (info && info->address != 0) {
      HMODULE mod = nullptr;
      char mod_name[MAX_PATH] = "unknown";
      uintptr_t mod_base = 0;
      if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             reinterpret_cast<LPCSTR>(info->address), &mod) && mod) {
        mod_base = reinterpret_cast<uintptr_t>(mod);
        char full[MAX_PATH] = {};
        if (GetModuleFileNameA(mod, full, sizeof(full)) > 0) {
          const char* slash = std::strrchr(full, '\\');
          std::snprintf(mod_name, sizeof(mod_name), "%s", slash ? slash + 1 : full);
        }
      }
      log::Line("tick: %s faulted (0x%08X at %s+0x%llX, ip=0x%llX, %s 0x%llX)", what, fault, mod_name,
                static_cast<unsigned long long>(info->address - mod_base),
                static_cast<unsigned long long>(info->address),
                info->access_kind == 1 ? "write" : info->access_kind == 8 ? "exec" : "read",
                static_cast<unsigned long long>(info->access_address));
    } else {
      log::Line("tick: %s faulted (0x%08X)", what, fault);
    }
  }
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
    for (auto& job : jobs) {
      if (const uint32_t fault = Guarded(job)) NoteFault("a job", fault);
    }
  }
  {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_state.jobs += jobs.size();
  }
}

// Which scripts called, in their order, for `frames` frames (`tick callers`).
std::atomic<int> g_callers_left{0};
std::mutex g_callers_mutex;
std::string g_callers;
void NoteCaller(int64_t frame) {
  static int64_t last = -1;
  static std::vector<int64_t> seen;
  const int64_t thread = CallInt(g_this_thread);
  std::lock_guard<std::mutex> lock(g_callers_mutex);
  if (frame != last) {
    if (last >= 0) g_callers += '\n';
    last = frame;
    seen.clear();
    if (g_callers_left.fetch_sub(1) <= 1) return;
  }
  if (std::find(seen.begin(), seen.end(), thread) != seen.end()) return;
  seen.push_back(thread);
  g_callers += std::to_string(thread) + ' ';
}

void Tick() {
  const int64_t frame = CallInt(g_frame_count);
  if (g_callers_left.load(std::memory_order_relaxed) > 0) NoteCaller(frame);
  if (frame == g_last_frame) return;
  const natives::InScriptCall here;   // before a tick and without one too: the clock and the lights ask the game as well
  if (frame != g_frame_seen) {
    g_frame_seen = frame;
    game_clock::NewFrame(frame);
  }
  const int64_t thread = CallInt(g_this_thread);
  if (thread <= 0) return;
  ScriptBinding own(g_can_stand_in ? Machine() : nullptr);   // whichever way the tick ends
  if (!Elected(frame, thread, &own)) {
    lights::DrawOnce(frame);   // while one is elected too: a light is asked for in every frame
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

  const uint32_t os_tid = ThisWindowsThread();
  g_tick_thread.store(os_tid, std::memory_order_relaxed);
  g_last_thread.store(os_tid, std::memory_order_relaxed);
  g_tick_cost_count = 0;
  {
    Timed whole("the whole tick");
    // Each on its own: one that faults takes neither the others nor the jobs with it, or nothing could be saved or
    // taken out of the game any more.
    for (Step& step : g_steps) {
      if (step.faults.out()) continue;
      Timed timed(step.name);
      LARGE_INTEGER began, over;
      QueryPerformanceCounter(&began);
      FaultInfo info;
      const uint32_t fault = Guarded([&] { step.step(seconds); }, &info);
      QueryPerformanceCounter(&over);
      step.spent += static_cast<double>(over.QuadPart - began.QuadPart) / g_counts_per_second;
      if (!fault) continue;
      NoteFault(step.name, fault, &info);
      if (step.faults.Fault()) log::Line("tick: %s has faulted %d times: left out from now on", step.name, PartFaults::kMost);
    }
    {
      FaultInfo light_info;
      if (const uint32_t fault = Guarded([&] { lights::DrawOnce(frame); }, &light_info)) NoteFault("the lights", fault, &light_info);
    }
    RunJobs();
    game_clock::TickEnds();
  }
  FlushTickCosts();
  g_tick_thread.store(0, std::memory_order_relaxed);

  ++g_rate_ticks;
  std::lock_guard<std::mutex> lock(g_state_mutex);
  // For a copy swapped in later: the process keeps it, whatever becomes of this one.
  if (g_state.ticks == 0) SetEnvironmentVariableW(kScriptsRan, L"1");
  g_state.ticks++;
  g_state.frame = frame;
  g_state.script_thread = g_chosen;
  g_state.os_thread = os_tid;
  g_state.seconds = seconds;
  if (!g_rate_since) g_rate_since = now.QuadPart;
  const double span = static_cast<double>(now.QuadPart - g_rate_since) / g_counts_per_second;
  if (span >= 1.0) {
    g_state.rate = static_cast<double>(g_rate_ticks) / span;
    // A part of the plugin that takes a good share of the game's time is said, so that a tester's log tells whose the slow frames are.
    constexpr double kSlowShare = 0.25;
    constexpr uint64_t kSaidEveryMs = 60000;
    const uint64_t at = GetTickCount64();
    for (Step& step : g_steps) {
      const double spent = std::exchange(step.spent, 0.0);
      if (spent < kSlowShare * span || (step.said_at && at - step.said_at < kSaidEveryMs)) continue;
      step.said_at = at;
      log::Line("tick: %s takes %.0f %% of the time, %.1f ms a tick of %.1f", step.name, 100 * spent / span,
                1000 * spent / static_cast<double>(g_rate_ticks), 1000 * span / static_cast<double>(g_rate_ticks));
    }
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

// In a scarlett-gut native executable (Larp More Better v0.9+), PLAYER_PED_ID's first 5 bytes are
// baked as `jmp rel32` into `.nvi`, where a 6-byte `jmp qword ptr [rip+disp32]` reads a writable
// pointer slot in `.nvid` pointing to the HAL's own detour. Hooking that slot preserves the HAL's
// detour while still refusing unknown foreign hooks (such as ViceHook) outside `.nvi`.
void** FindPlayerPedDetourSlot(uintptr_t ped) {
  return game_image::NativeDetourSlot(ped, kPlayerPedStarts + 5, sizeof(kPlayerPedStarts) - 5);
}

bool SwapPointerSlot(void** slot, void* expected, void* replacement) {
  DWORD old_protect = 0;
  if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old_protect)) return false;
  void* prev = InterlockedCompareExchangePointer(slot, replacement, expected);
  DWORD ignored = 0;
  VirtualProtect(slot, sizeof(void*), old_protect, &ignored);
  return prev == expected;
}

void RunVmJobsIfPending() {
  if (!g_has_vm_jobs.load(std::memory_order_acquire)) return;
  std::vector<std::function<void()>> jobs;
  {
    std::lock_guard<std::mutex> lock(g_vm_jobs_mutex);
    jobs.swap(g_vm_jobs);
    g_has_vm_jobs.store(false, std::memory_order_release);
  }
  if (jobs.empty()) return;
  natives::InScriptCall in_call;
  for (auto& job : jobs) {
    FaultInfo info;
    if (const uint32_t fault = Guarded([&] { job(); }, &info)) {
      NoteFault("a VM job", fault, &info);
    }
  }
}

void RunTickIfIdle(natives::Context* context) {
  if (g_update_all_hooked.load(std::memory_order_acquire) && g_update_all_seen.load(std::memory_order_acquire) && g_chosen >= 0) {
    if (g_callers_left.load(std::memory_order_relaxed) > 0) NoteCaller(CallInt(g_frame_count));
    if (context->argc >= 0 && CallInt(g_this_thread) == g_chosen) {
      if (g_can_stand_in && g_chosen_program.load(std::memory_order_acquire) == 0) {
        CaptureChosenProgram(Machine());
      }
      if (g_has_vm_jobs.load(std::memory_order_acquire)) {
        bool idle = false;
        if (g_ticking.compare_exchange_strong(idle, true)) {
          RunVmJobsIfPending();
          g_ticking.store(false);
        }
      }
    }
    return;
  }
  bool idle = false;
  if (context->argc >= 0 && g_ticking.compare_exchange_strong(idle, true)) {
    const uint32_t fault = TickGuarded();
    if (fault) {
      FlushTickCosts();
      g_chosen_script = 0;
      g_tick_thread.store(0, std::memory_order_relaxed);
      NoteFault("the tick itself", fault);
    }
    if (g_has_vm_jobs.load(std::memory_order_acquire) && CallInt(g_this_thread) == g_chosen) {
      RunVmJobsIfPending();
    }
    g_ticking.store(false);
  }
}

struct ScriptScope {
  uint8_t bytes[0x68]{};
  uint64_t frame[7]{};       // 0x38-byte VM call frame so scrMachine::GetCurrentProgram (+0x20) returns thread's program
  uint64_t locals[4]{};      // fallback non-zero locals pointer if machine[+0x70] is null
  uintptr_t* machine = nullptr;
  uintptr_t saved_top = 0;
  uintptr_t saved_base = 0;
  bool pushed_frame = false;
  bool active = false;
  bool Enter(void* thread) {
    if (!thread || !g_scope_enter || !g_scope_leave) return false;
    std::memset(bytes, 0, sizeof(bytes));
    std::memset(frame, 0, sizeof(frame));
    std::memset(locals, 0, sizeof(locals));
    bytes[0x60] = 1;
    g_scope_enter(thread, nullptr, bytes, 1, 0);
    active = true;
    machine = g_can_stand_in ? Machine() : nullptr;
    const uintptr_t prog = g_chosen_program.load(std::memory_order_acquire);
    const uintptr_t use_prog = prog ? prog : (machine ? machine[3] : 0);
    if (machine && use_prog != 0) {
      saved_top = machine[9];    // +0x48: call stack top
      saved_base = machine[10];  // +0x50: call stack base
      frame[1] = use_prog;       // +0x08: active scrProgram* (with ped/vehicle task types)
      frame[2] = machine[18];    // +0x90: operand stack top
      frame[3] = machine[14] ? machine[14] : reinterpret_cast<uintptr_t>(locals);  // +0x18: non-zero locals base
      frame[4] = frame[3];       // +0x20
      const uintptr_t frame_addr = reinterpret_cast<uintptr_t>(frame);
      machine[9] = frame_addr;
      machine[10] = frame_addr;
      pushed_frame = true;
    }
    return true;
  }
  void Leave() {
    if (!active) return;
    active = false;
    if (pushed_frame && machine) {
      machine[9] = saved_top;
      machine[10] = saved_base;
      pushed_frame = false;
    }
    if (bytes[0x60] == 1) g_scope_leave(bytes);
  }
  ~ScriptScope() { Leave(); }
};

void RunPostScriptTick() {
  if (g_gone.load(std::memory_order_acquire)) return;
  const int64_t chosen = g_chosen;
  if (chosen <= 0 || !g_get_thread || !g_scope_enter || !g_scope_leave) return;
  void* const thread = g_get_thread(static_cast<uint32_t>(chosen));
  if (!thread) {
    const int64_t frame = CallInt(g_frame_count);
    if (frame - g_chosen_seen >= kLostFrames) {
      log::Line("tick: game script thread %lld ended: electing another", static_cast<long long>(chosen));
      g_chosen = -1;
      g_chosen_program.store(0, std::memory_order_release);
      g_elect_start = -1;
    }
    return;
  }
  const uint8_t state = *reinterpret_cast<const uint8_t*>(static_cast<const char*>(thread) + 0x344);
  if (state >= 4) return;
  bool idle = false;
  if (!g_ticking.compare_exchange_strong(idle, true)) return;
  {
    ScriptScope scope;
    if (scope.Enter(thread)) {
      const uint32_t fault = TickGuarded();
      if (fault) {
        FlushTickCosts();
        g_chosen_script = 0;
        g_tick_thread.store(0, std::memory_order_relaxed);
        NoteFault("the post-script tick", fault);
      }
      scope.Leave();
    }
  }
  g_ticking.store(false);
}

void OnUpdateAll(uint8_t flag) {
  Inside inside;
  const auto admitted = g_update_all_hook.Rundown().TryEnter();
  if (!admitted) {
    WaitForOwnBytes();
    reinterpret_cast<UpdateAllFn>(g_update_all_target)(flag);
    return;
  }
  g_update_all_hook.Original<UpdateAllFn>()(flag);
  g_update_all_seen.store(true, std::memory_order_release);
  RunPostScriptTick();
}

void InstallUpdateAllHook() {
  const game_image::Image& image = game_image::Get();
  if (!image.base) return;
  const uintptr_t upd = image.base + kUpdateAllRva;
  const uintptr_t get = image.base + kGetThreadRva;
  const uintptr_t ent = image.base + kScopeEnterRva;
  const uintptr_t lve = image.base + kScopeLeaveRva;
  if (std::max({upd, get, ent, lve}) + 0x20 >= image.text_end) return;
  const auto match = [](uintptr_t where, const uint8_t* bytes, size_t n) {
    return std::memcmp(reinterpret_cast<const void*>(where), bytes, n) == 0;
  };
  if (!match(upd, kUpdateAllStarts, sizeof(kUpdateAllStarts)) ||
      !match(get, kGetThreadStarts, sizeof(kGetThreadStarts)) ||
      !match(ent, kScopeEnterStarts, sizeof(kScopeEnterStarts)) ||
      !match(lve, kScopeLeaveStarts, sizeof(kScopeLeaveStarts))) {
    log::Line("tick: per-frame scrThread::UpdateAll preimage did not match; staying on PLAYER_PED_ID");
    return;
  }
  g_get_thread = reinterpret_cast<GetThreadFn>(get);
  g_scope_enter = reinterpret_cast<ScopeEnterFn>(ent);
  g_scope_leave = reinterpret_cast<ScopeLeaveFn>(lve);
  g_update_all_target = upd;
  g_update_all_seen.store(false, std::memory_order_release);

  kinhook::hooks::InlineHookConfig config;
  config.name = "scrThread::UpdateAll";
  config.target = upd;
  config.detour = reinterpret_cast<uintptr_t>(&OnUpdateAll);
  config.preimages.push_back({"scrThread::UpdateAll prologue", upd, "41 57 41 56 56 57 53 48 81 EC A0 00 00 00 89 CB"});
  kinhook::Status status = g_update_all_hook.Install(config);
  if (!status) {
    config.allow_far_patch = true;
    status = g_update_all_hook.Install(config);
  }
  if (!status) {
    log::Line("tick: scrThread::UpdateAll hook failed (%s %s); staying on PLAYER_PED_ID",
              kinhook::StatusCodeName(status.code), status.detail.c_str());
    return;
  }
  g_update_all_hooked.store(true, std::memory_order_release);
  log::Line("tick: per-frame post-script hook on scrThread::UpdateAll at game+0x%llX",
            static_cast<unsigned long long>(kUpdateAllRva));
}

bool RemoveUpdateAllHook() {
  if (!g_update_all_hooked.load(std::memory_order_acquire)) return true;
  const kinhook::Status intact = g_update_all_hook.VerifyIntegrity();
  if (!intact) {
    log::Line("tick: scrThread::UpdateAll was patched again by someone else: leaving the detour in");
    return false;
  }
  const kinhook::Status status = g_update_all_hook.Remove(kDrainMs);
  if (!status) {
    log::Line("tick: scrThread::UpdateAll could not be given back cleanly: %s %s",
              kinhook::StatusCodeName(status.code), status.detail.c_str());
    if (g_update_all_hook.installed()) g_update_all_hook.Rundown().Reset();
    return false;
  }
  g_update_all_hooked.store(false, std::memory_order_release);
  g_update_all_seen.store(false, std::memory_order_release);
  log::Line("tick: out, scrThread::UpdateAll is the game's own again");
  return true;
}

void OnPlayerPedId(natives::Context* context) {
  Inside inside;
  if (const uintptr_t slot_orig = g_slot_original.load(std::memory_order_acquire)) {
    if (!g_gone.load(std::memory_order_acquire)) RunTickIfIdle(context);
    reinterpret_cast<natives::Handler>(slot_orig)(context);
    return;
  }
  const auto admitted = g_hook.Rundown().TryEnter();
  if (!admitted) {
    WaitForOwnBytes();
    reinterpret_cast<natives::Handler>(g_target)(context);
    return;
  }
  RunTickIfIdle(context);
  g_hook.Original<natives::Handler>()(context);
}

bool PutIn(std::string* error) {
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
  g_can_stand_in = FindTheRunningScript(game_image::Get());
  if (!g_can_stand_in) log::Line("tick: the game keeps its running script another way: frames the elected thread does not call in have no tick");
  g_gone.store(false);
  if (void** nvi_slot = FindPlayerPedDetourSlot(ped)) {
    void* orig = *nvi_slot;
    g_slot_original.store(reinterpret_cast<uintptr_t>(orig), std::memory_order_release);
    if (SwapPointerSlot(nvi_slot, orig, reinterpret_cast<void*>(&OnPlayerPedId))) {
      g_slot = nvi_slot;
      natives::Rebind(kPlayerPedId, reinterpret_cast<uintptr_t>(orig));
      g_hooked.store(true);
      {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        g_state.hooked = true;
      }
      log::Line("tick: on PLAYER_PED_ID via .nvi slot at game+0x%llX",
                static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(nvi_slot) - game_image::Get().base));
      InstallUpdateAllHook();
      return true;
    }
    g_slot_original.store(0, std::memory_order_release);
  }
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
    log::Line("tick: cannot route PLAYER_PED_ID through the plugin: %s %s", kinhook::StatusCodeName(status.code), status.detail.c_str());
    // Its first bytes are not the game's own: somebody else is there.
    *error = status.code == kinhook::StatusCode::PreimageMismatch || status.code == kinhook::StatusCode::ForeignHookDetected
                 ? "Another script mod (ViceHook, for one) holds the game's script function, or an earlier copy of Director does. "
                   "Take the other mod out and restart the game."
                 : std::string("The game's script function cannot be reached (") + kinhook::StatusCodeName(status.code) +
                       "). Restart the game, then load Director again.";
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
  InstallUpdateAllHook();
  return true;
}

}  // namespace

bool Install(std::string* error) {
  const bool in = PutIn(error);
  log::Off(health::part::kScripts, in ? std::string() : *error);
  std::lock_guard<std::mutex> lock(g_state_mutex);
  g_state.problem = in ? std::string() : *error;
  return in;
}

void BeginLeaving() { g_leaving.store(true); }

bool Remove() {
  if (!g_hooked.load()) return true;
  g_gone.store(true, std::memory_order_release);
  const bool upd_ok = RemoveUpdateAllHook();
  natives::Rebind(kPlayerPedId, g_target);
  if (g_slot != nullptr) {
    const uintptr_t orig = g_slot_original.load(std::memory_order_acquire);
    if (!SwapPointerSlot(g_slot, reinterpret_cast<void*>(&OnPlayerPedId), reinterpret_cast<void*>(orig))) {
      log::Line("tick: PLAYER_PED_ID .nvi slot was patched again by someone else: leaving the detour in");
      natives::Rebind(kPlayerPedId, orig);
      return false;
    }
    g_hooked.store(false);
    const ULONGLONG deadline = GetTickCount64() + kDrainMs;
    while (g_inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
    const bool clean = upd_ok && g_inside.load(std::memory_order_acquire) == 0;
    if (clean) {
      Sleep(50);
      g_slot = nullptr;   // g_slot_original stays: a call that comes late goes on to the runtime's own function
    } else {
      log::Line("tick: a script thread is still inside the plugin");
    }
    {
      std::lock_guard<std::mutex> lock(g_state_mutex);
      g_state.hooked = false;
    }
    {
      std::lock_guard<std::mutex> lock(g_jobs_mutex);
      g_jobs.clear();
    }
    if (clean) log::Line("tick: out, PLAYER_PED_ID is the game's own again");
    return clean;
  }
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
  g_hooked.store(false);
  const ULONGLONG deadline = GetTickCount64() + kDrainMs;
  while (g_inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
  const bool clean = upd_ok && g_inside.load(std::memory_order_acquire) == 0;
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

std::string Callers(int frames) {
  {
    std::lock_guard<std::mutex> lock(g_callers_mutex);
    g_callers.clear();
  }
  g_callers_left.store(frames + 1);
  for (int waited = 0; g_callers_left.load() > 0 && waited < frames * 200; waited += 20) Sleep(20);
  g_callers_left.store(0);
  std::lock_guard<std::mutex> lock(g_callers_mutex);
  return g_callers;
}

bool GameStarts() {
  uint64_t ticks = 0;
  {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    if (!g_state.hooked) return false;
    ticks = g_state.ticks;
  }
  if (ticks != 0) return false;
  wchar_t word[4]{};
  const bool ran_before = GetEnvironmentVariableW(kScriptsRan, word, 4) != 0;
  FILETIME made{}, left{}, kernel{}, user{}, now{};
  if (!GetProcessTimes(GetCurrentProcess(), &made, &left, &kernel, &user)) return false;
  GetSystemTimeAsFileTime(&now);
  const auto ticks_of = [](const FILETIME& t) { return (static_cast<uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
  const uint64_t age_ms = ticks_of(now) > ticks_of(made) ? (ticks_of(now) - ticks_of(made)) / 10000 : 0;
  return GameStillStarts(ticks, ran_before, age_ms);
}

int64_t ThreadNow() { return g_chosen; }

State Get() {
  State state;
  {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    state = g_state;
  }
  state.stood_in = g_stood_in.load(std::memory_order_relaxed);
  const int64_t last = g_last_tick_count.load();
  if (last && g_counts_per_second > 0) {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    state.age_ms = static_cast<double>(now.QuadPart - last) * 1000.0 / g_counts_per_second;
  }
  return state;
}

Pulse LastTick() {
  Pulse pulse;
  const int64_t last = g_last_tick_count.load();
  if (!last || !g_hooked.load()) return pulse;
  LARGE_INTEGER now, frequency;
  QueryPerformanceCounter(&now);
  QueryPerformanceFrequency(&frequency);
  // Another thread may have begun one since: that is now.
  pulse.age_ms = now.QuadPart > last ? static_cast<double>(now.QuadPart - last) * 1000.0 / static_cast<double>(frequency.QuadPart) : 0.0;
  pulse.os_thread = g_last_thread.load();
  pulse.inside = g_tick_thread.load() != 0;
  return pulse;
}

uint32_t Faults() { return g_faults.load(std::memory_order_relaxed); }

bool OnThread() {
  const uint32_t thread = g_tick_thread.load(std::memory_order_relaxed);
  return thread != 0 && thread == ThisWindowsThread();
}

void AddFrame(void (*step)(float seconds), const char* name) { g_steps.push_back({step, name, {}}); }

void Count(const char* name, double ms) {
  if (ThisWindowsThread() == g_tick_thread.load(std::memory_order_relaxed)) {
    if (g_tick_cost_count >= kTickCostBatch) FlushTickCosts();
    g_tick_cost_batch[g_tick_cost_count++] = {name, ms};
    return;
  }
  std::lock_guard<std::mutex> lock(g_costs_mutex);
  AddCostLocked(name, ms);
}

std::vector<PartCost> Costs() {
  std::vector<PartCost> out;
  {
    std::lock_guard<std::mutex> lock(g_costs_mutex);
    out = g_cost_parts;
  }
  std::stable_sort(out.begin(), out.end(), [](const PartCost& a, const PartCost& b) { return a.total_ms > b.total_ms; });
  return out;
}

void ClearCosts() {
  if (OnThread()) g_tick_cost_count = 0;
  std::lock_guard<std::mutex> lock(g_costs_mutex);
  g_cost_parts.clear();
  g_cost_index.clear();
}

void Post(std::function<void()> job) {
  std::lock_guard<std::mutex> lock(g_jobs_mutex);
  g_jobs.push_back(std::move(job));
}

void ForgetStartupProgram(uintptr_t program) {
  g_chosen_program.compare_exchange_strong(program, 0, std::memory_order_acq_rel);
}

void PostVm(std::function<void()> job) {
  std::lock_guard<std::mutex> lock(g_vm_jobs_mutex);
  g_vm_jobs.push_back(std::move(job));
  g_has_vm_jobs.store(true, std::memory_order_release);
}

bool Run(const std::function<void()>& job, uint32_t timeout_ms, std::string* error) {
  if (OnThread()) {
    job();
    return true;
  }
  if (!g_hooked.load()) {
    if (error) {
      *error = Get().problem;
      if (error->empty()) *error = "the plugin is not on the game's script thread";
    }
    return false;
  }
  const bool leaving = g_leaving.load();
  if (leaving) timeout_ms = LeavingWait(timeout_ms, g_stood_ms.load());
  struct Wait {
    std::mutex mutex;
    std::condition_variable done_cv;
    bool done = false;
    bool given_up = false;
    uint32_t fault = 0;
  };
  auto wait = std::make_shared<Wait>();
  // The job runs under the wait's lock: an asker whose time is up while the job runs waits for it to
  // end (its wait takes the lock again), so what the job writes to is still there. One that faults is over too: its
  // asker is told, and is not left waiting.
  Post([wait, job] {
    uint32_t fault = 0;
    {
      std::lock_guard<std::mutex> lock(wait->mutex);
      if (wait->given_up) return;   // its asker has gone: what it would write to may be gone too
      fault = Guarded(job);
      wait->fault = fault;
      wait->done = true;
    }
    wait->done_cv.notify_all();
    if (fault) NoteFault("a job", fault);
  });
  std::unique_lock<std::mutex> lock(wait->mutex);
  if (wait->done_cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] { return wait->done; })) {
    if (!wait->fault) return true;
    char text[96];
    std::snprintf(text, sizeof(text), "Director ran into an error of its own while doing this (0x%08X)", wait->fault);
    if (error) *error = text;
    return false;
  }
  wait->given_up = true;
  if (leaving) g_stood_ms.fetch_add(timeout_ms);
  if (error) *error = "the game's scripts did not run in time (loading, paused, or in a menu)";
  return false;
}

health::Part Health() {
  const State now = Get();
  health::Part part{health::part::kScripts, now.hooked && now.ticks ? health::Is::Works : now.problem.empty() ? health::Is::NotTried : health::Is::Off,
                    now.problem};
  if (now.hooked && !now.ticks) part.why = "the hook is in, and the game's scripts have not run yet";
  if (now.hooked && now.ticks && now.age_ms > 2000) part.why = "they last ran " + std::to_string(static_cast<int>(now.age_ms / 1000)) + " s ago";
  if (now.faults) part.why += (part.why.empty() ? "" : "; ") + std::to_string(now.faults) + " parts of ticks faulted";
  const game_image::Image& image = game_image::Get();
  const uintptr_t at = g_target ? g_target : natives::HandlerOf(kPlayerPedId);
  if (image.base && at > image.base && at < image.base + image.size) {
    part.routines = {{"PLAYER_PED_ID", static_cast<uint32_t>(at - image.base), kPlayerPedStarts, sizeof kPlayerPedStarts}};
  }
  return part;
}

}  // namespace gta6d::script_tick
