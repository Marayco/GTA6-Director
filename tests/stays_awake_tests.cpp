// The PC stays awake while a video, a still or a queue is made, and may sleep after it (plugin/stays_awake.h).

#include <stdexcept>
#include <thread>

#include "check.h"
#include "plugin/stays_awake.h"

using namespace gta6d;

namespace {

constexpr EXECUTION_STATE kMaySleep = ES_CONTINUOUS;
constexpr EXECUTION_STATE kAwake = ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED;

// What this thread has asked Windows for: a call that says when it was last told gives that back, and here changes nothing.
EXECUTION_STATE Asked(EXECUTION_STATE as_it_is) { return SetThreadExecutionState(as_it_is); }

void ThePcSleepsOnlyWhenItIsDone() {
  Asked(kMaySleep);
  {
    const StaysAwake awake;
    CHECK(Asked(kAwake) == kAwake);
  }
  CHECK(Asked(kMaySleep) == kMaySleep);
}

void AlsoWhereItBreaksOff() {
  try {
    const StaysAwake awake;
    throw std::runtime_error("no memory");
  } catch (const std::runtime_error&) {
  }
  CHECK(Asked(kMaySleep) == kMaySleep);
}

// The thread that makes a video has it, whatever the one of the queue around it does.
void EachThreadHasItsOwn() {
  const StaysAwake awake;
  EXECUTION_STATE there = 0;
  std::thread([&there] {
    { const StaysAwake its_own; }
    there = Asked(kMaySleep);
  }).join();
  CHECK(there == kMaySleep);
  CHECK(Asked(kAwake) == kAwake);
}

}  // namespace

int main() {
  ThePcSleepsOnlyWhenItIsDone();
  AlsoWhereItBreaksOff();
  EachThreadHasItsOwn();
  return test::Finish("stays_awake_tests");
}
