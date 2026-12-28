// When a game that stands still is written down, which of its threads, and their stacks (core/hang_watch.h,
// core/thread_stacks.h).

#include <windows.h>

#include <atomic>
#include <cstring>
#include <memory>
#include <string>
#include <thread>

#include "check.h"
#include "core/hang_watch.h"
#include "core/thread_stacks.h"

using namespace gta6d;

namespace {

// Looks every half second for `ms`, and gives how often each step came.
struct Steps {
  int write = 0, again = 0, runs = 0;
};
Steps Look(HangWatch* watch, uint64_t* now, uint64_t ms, bool scripts, bool window) {
  Steps steps;
  for (const uint64_t end = *now + ms; *now < end;) {
    *now += 500;
    switch (HangLook(watch, scripts, window, *now)) {
      case HangStep::Write: ++steps.write; break;
      case HangStep::WriteAgain: ++steps.again; break;
      case HangStep::RunsAgain: ++steps.runs; break;
      case HangStep::Nothing: break;
    }
  }
  return steps;
}

void TestAStandIsWrittenTwiceAndItsEndOnce() {
  HangWatch watch;
  uint64_t now = 1000;
  CHECK(Look(&watch, &now, 60000, true, true).write == 0);
  CHECK(Look(&watch, &now, 7000, false, false).write == 0);
  Steps steps = Look(&watch, &now, 1000, false, false);
  CHECK(steps.write == 1 && steps.again == 0);
  steps = Look(&watch, &now, 3000, false, false);
  CHECK(steps.write == 0 && steps.again == 0);
  steps = Look(&watch, &now, 60000, false, false);
  CHECK(steps.write == 0 && steps.again == 1);
  // The one answers and the other does not: it still stands.
  CHECK(Look(&watch, &now, 2000, true, false).runs == 0);
  CHECK(Look(&watch, &now, 2000, false, true).runs == 0);
  now += 500;
  CHECK(HangLook(&watch, true, true, now) == HangStep::RunsAgain);
  CHECK(watch.stood_ms >= 74000 && watch.stood_ms <= 78000);
  CHECK(Look(&watch, &now, 5000, true, true).runs == 0);
}

void TestOneOfTheTwoAnswering() {
  // The pause menu: no script runs, and the window answers. And a window that is busy while the game goes on.
  HangWatch watch;
  uint64_t now = 1000;
  CHECK(Look(&watch, &now, 60000, false, true).write == 0);
  CHECK(Look(&watch, &now, 60000, true, false).write == 0);
  // An answer before it was written down ends the stand, with no word.
  Look(&watch, &now, 6000, false, false);
  Steps steps = Look(&watch, &now, 500, false, true);
  CHECK(steps.runs == 0 && watch.stood_ms == 0);
  CHECK(Look(&watch, &now, 6000, false, false).write == 0);
}

void TestAPcThatSleptIsNoStand() {
  HangWatch watch;
  uint64_t now = 1000;
  Look(&watch, &now, 1000, false, false);
  now += 3600000;
  CHECK(HangLook(&watch, false, false, now) == HangStep::Nothing);
  now += 500;
  CHECK(HangLook(&watch, true, true, now) == HangStep::Nothing);
}

void TestNoMoreThanAFewStandsAreWritten() {
  HangWatch watch;
  uint64_t now = 1000;
  int written = 0, over = 0;
  for (int i = 0; i < kMostHangs + 3; ++i) {
    written += Look(&watch, &now, 10000, false, false).write;
    over += Look(&watch, &now, 1000, true, true).runs;
  }
  CHECK(written == kMostHangs && over == kMostHangs);
}

void TestAFrameIsItsModuleAndOffset() {
  HangModule modules[2];
  modules[0].base = 0x10000;
  modules[0].end = 0x20000;
  HangModuleName(L"game.dll", &modules[0]);
  modules[1].base = 0x30000;
  modules[1].end = 0x38000;
  HangModuleName(L"m\x00F6" L"d.asi", &modules[1]);
  char text[kHangFrameRoom];
  HangFrameText(text, 0x11234, false, modules, 2);
  CHECK(std::string(text) == "game.dll+0x1234");
  HangFrameText(text, 0x30000, true, modules, 2);
  CHECK(std::string(text) == "m?d.asi+0x0 ?");
  HangFrameText(text, 0x20000, false, modules, 2);
  CHECK(std::string(text) == "0x20000 in no module");
  CHECK(!HangModuleOf(modules, 2, 0xFFFF) && !HangModuleOf(modules, 2, 0x38000) && !HangModuleOf(modules, 0, 0x11234));
  CHECK(HangModuleOf(modules, 2, 0x37FFF) == &modules[1]);
  HangModuleName(std::wstring(300, L'x').c_str(), &modules[0]);
  CHECK(std::strlen(modules[0].name) == sizeof(modules[0].name) - 1);
}

void TestWhichThreadsArePicked() {
  HangThread threads[6];
  const auto set = [&](int i, uint32_t reason, bool in_game, uint32_t busy_ms, uintptr_t top) {
    threads[i].id = 100 + i;
    threads[i].state = 5;
    threads[i].reason = reason;
    threads[i].in_game = in_game;
    threads[i].busy_ms = busy_ms;
    threads[i].frames = 2;
    threads[i].at[0] = top;
    threads[i].at[1] = 0x99;
  };
  set(0, 6, false, 0, 1);
  set(1, 6, true, 0, 2);
  set(2, 37, true, 0, 3);
  set(3, 6, true, 0, 2);    // stands where 1 does
  set(4, 6, false, 40, 4);
  set(5, 37, true, 0, 5);
  threads[5].frames = 0;    // it could not be looked at
  int picked[6] = {};
  CHECK(HangPick(threads, 6, picked, 6) == 4);
  CHECK(picked[0] == 4 && picked[1] == 2 && picked[2] == 1 && picked[3] == 0);
  CHECK(threads[1].like == 1 && threads[2].like == 0);
  CHECK(HangPick(threads, 6, picked, 2) == 2 && picked[1] == 2);
  CHECK(HangIdle(5, 15) && !HangIdle(5, 37) && !HangIdle(2, 15));
}

void TestPointersMoveWithTheirStack() {
  uint64_t values[] = {0x1000, 0x10FF, 0x1100, 0xFFF, 0x7FF012345678};
  HangMovePointers(values, 5, 0x1000, 0x100, 0x50000);
  CHECK(values[0] == 0x50000 && values[1] == 0x500FF && values[2] == 0x1100 && values[3] == 0xFFF && values[4] == 0x7FF012345678);
}

// A thread that waits below a few functions of its own.
HANDLE g_go = nullptr;
std::atomic<uint32_t> g_waits{0};
std::atomic<int> g_sum{0};
__declspec(noinline) void Below(int depth) {
  volatile char room[600];
  room[0] = static_cast<char>(depth);
  if (depth > 0) {
    Below(depth - 1);
  } else {
    g_waits.store(GetCurrentThreadId());
    WaitForSingleObject(g_go, INFINITE);
  }
  g_sum.fetch_add(room[0]);   // so that the call before it stays a call
}

void TestTheStackOfAWaitingThread() {
  PrepareThreadStacks();
  g_go = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  std::thread waits([] { Below(5); });
  while (!g_waits.load()) Sleep(1);
  Sleep(50);   // into its wait

  const auto modules = std::make_unique<HangModule[]>(kMostModules);
  const int module_count = ReadHangModules(modules.get(), kMostModules);
  CHECK(module_count > 2);
  const HangModule* const own = HangModuleOf(modules.get(), module_count, reinterpret_cast<uintptr_t>(&Below));
  CHECK(own && std::strstr(own->name, "hang_watch_tests"));

  const auto threads = std::make_unique<HangThread[]>(kHangThreads);
  const int count = ReadHangThreads(threads.get(), kHangThreads, 0);
  CHECK(ReadHangThreads(threads.get(), kHangThreads, count) == count);
  HangThread* thread = nullptr;
  bool this_one = false;
  for (int i = 0; i < count; ++i) {
    if (threads[i].id == g_waits.load()) thread = &threads[i];
    this_one = this_one || threads[i].id == GetCurrentThreadId();
  }
  CHECK(thread && this_one);
  if (thread) {
    CHECK(std::string(HangDoes(thread->state, thread->reason)) == "waits for an object" && thread->busy_ms < 50);
    CHECK(CopyThread(thread) && thread->frames == 1);
    WalkCopy(modules.get(), module_count, thread);
    int here = 0;
    bool whole = true;
    for (int i = 0; i < thread->frames; ++i) {
      const HangModule* const in = HangModuleOf(modules.get(), module_count, thread->at[i]);
      whole = whole && in;
      here += in == own;
    }
    CHECK(whole && thread->guesses == 0);
    CHECK(here >= 6);   // Below, six times, and what the thread began with
    char text[kHangFrameRoom];
    HangFrameText(text, thread->at[0], false, modules.get(), module_count);
    CHECK(!_strnicmp(text, "ntdll.dll+0x", 12));
  }
  HangThread self;
  self.id = GetCurrentThreadId();
  CHECK(!CopyThread(&self));

  // It goes on as if nothing had been.
  SetEvent(g_go);
  waits.join();
  CHECK(g_sum.load() == 15);
  CloseHandle(g_go);
}

}  // namespace

int main() {
  TestAStandIsWrittenTwiceAndItsEndOnce();
  TestOneOfTheTwoAnswering();
  TestAPcThatSleptIsNoStand();
  TestNoMoreThanAFewStandsAreWritten();
  TestAFrameIsItsModuleAndOffset();
  TestWhichThreadsArePicked();
  TestPointersMoveWithTheirStack();
  TestTheStackOfAWaitingThread();
  return test::Finish("hang_watch_tests");
}
