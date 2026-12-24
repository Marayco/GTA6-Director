// A fault of the plugin's own code, caught (core/guarded_call.h). Built with the plugin's flags, as every test is: under
// /EHsc the locks below stay taken.

#include <windows.h>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

#include "check.h"
#include "core/guarded_call.h"

namespace gta6d {
namespace {

void WriteNowhere() {
  volatile int* volatile nowhere = nullptr;
  *nowhere = 1;
}

__declspec(noinline) void WriteNowhereUnthrowing() noexcept { WriteNowhere(); }

// Another thread's try: the one that holds a std::mutex may not try it itself.
bool FreeForOthers(std::mutex& mutex) {
  bool taken = false;
  std::thread other([&] {
    taken = mutex.try_lock();
    if (taken) mutex.unlock();
  });
  other.join();
  return taken;
}

std::mutex g_outer, g_inner;

__declspec(noinline) void FaultUnderTwoLocks() {
  std::lock_guard<std::mutex> outer(g_outer);
  const std::unique_lock<std::mutex> inner(g_inner);
  WriteNowhere();
}

__declspec(noinline) void FaultInACallThatThrowsNothing() {
  std::lock_guard<std::mutex> outer(g_outer);
  WriteNowhereUnthrowing();
}

// The film's tick died in the middle of its work and kept the film's lock: the next frame of the editor waited for it
// for ever.
void AFaultLetsGoOfTheLocksItLeaves() {
  CHECK(Guarded([] { FaultUnderTwoLocks(); }) == EXCEPTION_ACCESS_VIOLATION);
  CHECK(FreeForOthers(g_outer));
  CHECK(FreeForOthers(g_inner));
  // One from inside a noexcept function is a fault like any other: the program does not end over it.
  CHECK(Guarded([] { FaultInACallThatThrowsNothing(); }) == EXCEPTION_ACCESS_VIOLATION);
  CHECK(FreeForOthers(g_outer));
}

void ACallThatIsFineSaysSo() {
  int ran = 0;
  CHECK(Guarded([&] { ++ran; }) == 0);
  const std::function<void()> job = [&] { ++ran; };
  CHECK(Guarded(job) == 0);
  CHECK(ran == 2);
}

// As script_tick::Run does it: the job runs under the asker's lock, on another thread. Fails when the asker cannot come
// back from its wait, or is told that all went well.
void TheOneWhoAskedComesBack() {
  struct Wait {
    std::mutex mutex;
    std::condition_variable done_cv;
    bool done = false;
    uint32_t fault = 0;
  };
  const auto wait = std::make_shared<Wait>();
  const std::function<void()> job = [] { FaultUnderTwoLocks(); };
  std::thread script([wait, job] {
    {
      std::lock_guard<std::mutex> lock(wait->mutex);
      wait->fault = Guarded(job);
      wait->done = true;
    }
    wait->done_cv.notify_all();
  });
  {
    std::unique_lock<std::mutex> lock(wait->mutex);
    CHECK(wait->done_cv.wait_for(lock, std::chrono::seconds(20), [&] { return wait->done; }));
    CHECK(wait->fault == EXCEPTION_ACCESS_VIOLATION);
  }
  script.join();
}

void APartThatKeepsFaultingIsLeftOut() {
  PartFaults part;
  CHECK(!part.out());
  for (int i = 1; i < PartFaults::kMost; ++i) CHECK(!part.Fault());
  CHECK(!part.out());
  CHECK(part.Fault());    // this one is told
  CHECK(part.out());
  CHECK(!part.Fault());   // and only once
  CHECK(part.out());
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::AFaultLetsGoOfTheLocksItLeaves();
  gta6d::ACallThatIsFineSaysSo();
  gta6d::TheOneWhoAskedComesBack();
  gta6d::APartThatKeepsFaultingIsLeftOut();
  return test::Finish("guarded_call_tests");
}
