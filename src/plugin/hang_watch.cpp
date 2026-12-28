#include "plugin/hang_watch.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <iterator>
#include <thread>

#include "core/guarded_call.h"
#include "core/guarded_work.h"
#include "core/hang_watch.h"
#include "core/thread_stacks.h"
#include "plugin/game_image.h"
#include "plugin/game_lock.h"
#include "plugin/game_window.h"
#include "plugin/log.h"
#include "plugin/overlay.h"
#include "plugin/script_tick.h"
#include "plugin/studio_lights.h"

namespace gta6d::hang_watch {
namespace {

constexpr DWORD kLookEveryMs = 500;
constexpr UINT kAnswerMs = 250;        // the window's thread is waited for this long
constexpr DWORD kBusyWithinMs = 250;   // how long it is looked which threads use the processor
constexpr DWORD kEndMs = 5000;

HANDLE g_stop = nullptr;
std::thread* g_thread = nullptr;   // never destroyed by itself: a game that closes has ended it by then
std::atomic<bool> g_asked{false};

// The watch's own, all of it there from the beginning.
HWND g_window = nullptr;     // the game's, as it was while the scripts ran
uint64_t g_pictures = 0;     // presented until then
HangModule g_modules[kMostModules];
int g_module_count = 0;
HangThread g_threads[kHangThreads];
int g_thread_count = 0;

bool Ends(DWORD within_ms) { return WaitForSingleObject(g_stop, within_ms) != WAIT_TIMEOUT; }

bool WindowAnswers() {
  if (!g_window || !IsWindow(g_window)) return true;   // nobody to ask
  DWORD_PTR answer = 0;
  return SendMessageTimeoutW(g_window, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, kAnswerMs, &answer) != 0;
}

void SayThread(const char* who, const HangThread& thread) {
  char like[48] = "";
  if (thread.like) std::snprintf(like, sizeof(like), ", as %d more with the same stack", thread.like);
  log::Unwaited("hang: %s %u %s, used the processor for %u of %lu ms%s", who, thread.id, HangDoes(thread.state, thread.reason), thread.busy_ms,
                kBusyWithinMs, like);
}

void SayFrames(const HangThread& thread, int from) {
  for (int i = from; i < thread.frames; ++i) {
    char text[kHangFrameRoom];
    HangFrameText(text, thread.at[i], ((thread.guesses >> i) & 1) != 0, g_modules, g_module_count);
    log::Unwaited("hang:   #%d %s", i, text);
  }
}

// One of the threads that matter most. Where it is comes before its stack is walked: should the walk not come back, the
// log has that much.
void WriteOne(const char* who, uint32_t id) {
  HangThread thread;
  thread.id = id;
  for (int i = 0; i < g_thread_count; ++i) {
    if (g_threads[i].id == id) thread = g_threads[i];
  }
  const bool copied = id != 0 && CopyThread(&thread);
  SayThread(who, thread);
  if (!copied) {
    log::Unwaited("hang:   it is gone or cannot be looked at");
    return;
  }
  SayFrames(thread, 0);
  WalkCopy(g_modules, g_module_count, &thread);
  SayFrames(thread, 1);
}

bool InGame(const HangThread& thread) {
  const HangModule* const own = HangModuleOf(g_modules, g_module_count, reinterpret_cast<uintptr_t>(&InGame));
  for (int i = 0; i < thread.frames; ++i) {
    if (game_image::Contains(thread.at[i]) || (own && HangModuleOf(g_modules, g_module_count, thread.at[i]) == own)) return true;
  }
  return false;
}

void WriteStacks(uint32_t script_thread) {
  g_module_count = ReadHangModules(g_modules, kMostModules);
  g_thread_count = ReadHangThreads(g_threads, kHangThreads, 0);
  if (Ends(kBusyWithinMs)) return;
  ReadHangThreads(g_threads, kHangThreads, g_thread_count);

  const uint32_t window_thread = g_window ? GetWindowThreadProcessId(g_window, nullptr) : 0;
  // Who has the lock every native waits for, and what was read from the disk so far: more of it in the next stacks is a game
  // that still loads.
  const LockSeen lock = game_lock::Look();
  IO_COUNTERS io{};
  GetProcessIoCounters(GetCurrentProcess(), &io);
  char owner[24] = "nobody has";
  if (lock.owner() != kNobody) std::snprintf(owner, sizeof(owner), "thread %u has", lock.owner());
  log::Unwaited("hang: %s the natives' lock; %llu MB read since the game started%s", owner, static_cast<unsigned long long>(io.ReadTransferCount >> 20),
                studio_lights::HoldsTheRest() ? "; the studio lights are coming on" : "");
  const uint32_t named[] = {window_thread, script_thread, overlay::PresentThread()};
  constexpr const char* kNames[] = {"the window's thread", "the last script thread", "the last presenting thread"};
  int written = 0;
  for (size_t i = 0; i < std::size(named); ++i) {
    if (std::find(named, named + i, named[i]) != named + i) {
      log::Unwaited("hang: %s is one of those above, %u", kNames[i], named[i]);
      continue;
    }
    WriteOne(kNames[i], named[i]);
    ++written;
  }

  int idle = 0;
  for (int i = 0; i < g_thread_count; ++i) {
    HangThread& thread = g_threads[i];
    if (std::find(std::begin(named), std::end(named), thread.id) != std::end(named)) continue;
    if (HangIdle(thread.state, thread.reason) && !thread.busy_ms) {
      ++idle;
      continue;
    }
    if (Ends(0)) return;
    if (!CopyThread(&thread)) continue;
    WalkCopy(g_modules, g_module_count, &thread);
    thread.in_game = InGame(thread);
  }
  int picked[kHangOthers];
  const int stacks = HangPick(g_threads, g_thread_count, picked, kHangOthers);
  int said = 0;
  for (int i = 0; i < stacks; ++i) {
    if (Ends(0)) return;
    const HangThread& thread = g_threads[picked[i]];
    SayThread("thread", thread);
    SayFrames(thread, 0);
    said += 1 + thread.like;
  }
  log::Unwaited("hang: %d threads in all: %d named, %d in the %d stacks after them, %d that wait for work", g_thread_count, written, said, stacks,
                idle);
}

void Look(HangWatch* watch) {
  const script_tick::Pulse pulse = script_tick::LastTick();
  if (g_asked.exchange(false)) {
    log::Unwaited("hang: asked for, the game runs. Its stacks, innermost first; a ? is a guess");
    WriteStacks(pulse.os_thread);
  }
  // Below 0: they never ran, and the game still loads.
  const bool scripts = pulse.age_ms < static_cast<double>(kHangQuietMs);
  if (scripts) {
    g_window = reinterpret_cast<HWND>(game_window::Handle());
    g_pictures = overlay::PresentCount();
  }
  const bool window = (scripts && !watch->stands) || WindowAnswers();
  const HangStep step = HangLook(watch, scripts, window, GetTickCount64());
  const auto seconds = static_cast<unsigned long long>(watch->stood_ms / 1000);
  switch (step) {
    case HangStep::Nothing: return;
    case HangStep::RunsAgain: log::Unwaited("hang: it runs again after %llu s", seconds); return;
    case HangStep::Write:
      log::Unwaited("hang: the game stands still for %llu s: no script ran%s, and its window does not answer; %llu pictures came since. "
                    "The stacks of its threads, innermost first; a ? is a guess",
                    seconds, pulse.inside ? ", the last one is in the plugin's tick" : "",
                    static_cast<unsigned long long>(overlay::PresentCount() - g_pictures));
      break;
    case HangStep::WriteAgain:
      log::Unwaited("hang: after %llu s once more: the scripts %s, the window %s; %llu pictures came since", seconds, scripts ? "run" : "stand",
                    window ? "answers" : "does not answer", static_cast<unsigned long long>(overlay::PresentCount() - g_pictures));
      break;
  }
  WriteStacks(pulse.os_thread);
}

void Watch() {
  HangWatch watch;
  while (!Ends(kLookEveryMs)) {
    if (const uint32_t fault = Guarded([&] { Look(&watch); })) {
      log::Unwaited("hang: the watch faulted (0x%08X) and is off", fault);
      return;
    }
  }
}

}  // namespace

void Init(bool supported_build) {
  if (!supported_build || g_thread) return;
  g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!g_stop) return;
  PrepareThreadStacks();
  RunWork([] { g_thread = new std::thread(Watch); });
}

bool WriteNow() {
  if (!g_thread) return false;
  g_asked.store(true);
  return true;
}

bool Shutdown() {
  if (g_thread) {
    SetEvent(g_stop);
    if (WaitForSingleObject(g_thread->native_handle(), kEndMs) != WAIT_OBJECT_0) {
      log::Line("hang: the watch did not end in time");
      return false;   // it still waits on g_stop
    }
    g_thread->join();
    delete g_thread;
    g_thread = nullptr;
  }
  if (g_stop) {
    CloseHandle(g_stop);
    g_stop = nullptr;
  }
  return true;
}

}  // namespace gta6d::hang_watch
