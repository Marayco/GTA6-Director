#pragma once

// The plugin's place on the game's script thread.
//
// Natives may only be called where a game script calls them: on a script worker thread, with a
// game script thread current. Nearly every script calls PLAYER_PED_ID every frame, so that
// native's handler is routed through the plugin (the method is ViceHook's; the hook is KinHook's),
// and once per game frame the plugin does its own work there: the frame's steps first (the
// camera, the cast), then whatever was asked for from other threads.
//
// Always inside the same game script thread: many ped and entity flags are keyed by the script
// thread that set them, so the thread that calls PLAYER_PED_ID on the most frames is elected and
// kept; when it stops, another is elected.

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/health.h"
#include "core/part_costs.h"

namespace gta6d::script_tick {

struct State {
  bool hooked = false;
  std::string problem;         // why it is not, in words for a person; empty when it is, or was never tried
  uint64_t ticks = 0;          // frames the plugin ran on
  int64_t frame = -1;          // the game's frame count at the last tick
  int64_t script_thread = -1;  // the elected game script thread's id; -1 while none is
  uint64_t stood_in = 0;       // ticks of those in another thread's call, in its name
  uint32_t os_thread = 0;      // the Windows thread the last tick ran on
  float seconds = 0;           // the last tick's share of time
  double rate = 0;             // ticks a second, over about the last second
  uint64_t jobs = 0;           // jobs run
  uint32_t faults = 0;         // parts of ticks, and jobs, that faulted
  uint32_t last_fault = 0;
  double age_ms = -1;          // how long ago the last tick was; below 0 before the first
};

// Routes PLAYER_PED_ID through the plugin. natives::Scan must have run. May be called again after it failed.
bool Install(std::string* error);
// Takes the route out. False when it could not be taken out cleanly: the plugin must stay mapped.
bool Remove();
State Get();
// The game script the tick runs in now (State::script_thread is that of the last tick). On the script thread.
int64_t ThreadNow();
// When the last tick began and on which Windows thread, and whether it is still in it: without a lock, for the watch that
// looks at a game that stands (plugin/hang_watch.h). `age_ms` is below 0 before the first, and while there is no hook.
struct Pulse {
  double age_ms = -1;
  uint32_t os_thread = 0;
  bool inside = false;
};
Pulse LastTick();
// Whether the game is still coming up, so that nothing may draw yet (core/game_start.h). Never where the plugin has no
// place on the script thread: no tick could end it.
bool GameStarts();
// How many parts of ticks and jobs have faulted so far (State::faults), cheap enough for every frame.
uint32_t Faults();
// The game's scripts that called in each of the next `frames` frames, in their order: a line a frame. Waits for them.
std::string Callers(int frames);
// True on the script thread, inside a tick.
bool OnThread();

// A step of every frame, with the seconds since the last one. Added before Install, never removed. `name` (a literal)
// is what its time is shown as (Costs).
void AddFrame(void (*step)(float seconds), const char* name = "a step");

// What each part of the frame cost (core/part_costs.h), costliest first; Count adds one part's time, from any thread
// (a part of the director's tick: Timed). ClearCosts starts the table again.
void Count(const char* name, double ms);
std::vector<PartCost> Costs();
void ClearCosts();
// Counts the time from here to the end of the scope as `name`'s.
class Timed {
 public:
  explicit Timed(const char* name) : name_(name), start_(std::chrono::steady_clock::now()) {}
  ~Timed() { Count(name_, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_).count()); }
  Timed(const Timed&) = delete;
  Timed& operator=(const Timed&) = delete;

 private:
  const char* name_;
  std::chrono::steady_clock::time_point start_;
};

// Runs `job` inside the next tick and waits for it. False, with the reason, when no tick came in
// time (the game is loading or paused), the tick is not installed or the job faulted. Called on the
// script thread itself it runs at once.
bool Run(const std::function<void()>& job, uint32_t timeout_ms, std::string* error);
// Runs `job` inside the next tick, without waiting.
void Post(std::function<void()> job);
// Runs `job` inside a genuine running script VM native call (PLAYER_PED_ID on the elected script
// thread, with a real VM call stack rather than the post-UpdateAll synthetic ScriptScope).
// Needed for direct script VM invocations such as FlowController::StopFlow / Jump.
void PostVm(std::function<void()> job);

// A startup program may be replaced when gameplay begins. Only discard
// the observed program if it is still the one used for the failed request.
void ForgetStartupProgram(uintptr_t program);

// How long the plugin, as it goes, waits for a tick to take its people and vehicles out of the game. A notice
// that stands the game's scripts then is answered by the plugin's watch in some 4 s (plugin/notices.h); a swap
// that waited 3 s during one left them all in the game (2026-12-16).
inline constexpr uint32_t kLeavingWaitMs = 10000;
// The plugin begins its way out: from here every Run shares what is waited in vain (core/leaving_wait.h).
void BeginLeaving();

// How it stands, for plugin/health.h: from any thread, and nothing is tried by it.
health::Part Health();

}  // namespace gta6d::script_tick
