// The film's lock tried for a moment (core/lock_within.h).

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

#include "check.h"
#include "core/lock_within.h"

namespace gta6d {
namespace {

using namespace std::chrono_literals;

// A lock that is free after so many tries, on a clock that goes on by a tenth of a millisecond each time it is read.
struct Tried {
  int free_after = 0;
  int tries = 0;
  bool held = false;
  bool try_lock() {
    ++tries;
    held = tries > free_after;
    return held;
  }
  void lock() { held = true; }
  void unlock() { held = false; }
};
struct Ticking {
  using duration = std::chrono::microseconds;
  using rep = duration::rep;
  using period = duration::period;
  using time_point = std::chrono::time_point<Ticking>;
  static constexpr bool is_steady = true;
  static inline int64_t now_us = 0;
  static time_point now() {
    now_us += 100;
    return time_point(duration(now_us));
  }
};

void TestItWaitsForAShortHoldAndLeavesALongOne() {
  Tried free;
  Ticking::now_us = 0;
  CHECK((LockWithin<Tried, Ticking>(free, 2000us).owns_lock()));
  CHECK(free.tries == 1 && Ticking::now_us == 0);   // free: no clock is read
  CHECK(!free.held);
  Tried soon;
  soon.free_after = 6;
  CHECK((LockWithin<Tried, Ticking>(soon, 2000us).owns_lock()));
  Tried late;
  late.free_after = 1000;
  Ticking::now_us = 0;
  CHECK((!LockWithin<Tried, Ticking>(late, 2000us).owns_lock()));
  CHECK(Ticking::now_us <= 2200 && late.tries >= 15);
}

void TestAcrossThreads() {
  std::mutex mutex;
  std::atomic<bool> held{false}, asked{false};
  std::thread other([&] {
    std::lock_guard<std::mutex> lock(mutex);
    held = true;
    while (!asked) std::this_thread::yield();   // held through the first try, however late this machine gets to it
    std::this_thread::sleep_for(20ms);
  });
  while (!held) std::this_thread::yield();
  CHECK(!LockWithin(mutex, 1us).owns_lock());
  asked = true;
  CHECK(LockWithin(mutex, 30s).owns_lock());
  other.join();
  CHECK(LockWithin(mutex, 0us).owns_lock());
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::TestItWaitsForAShortHoldAndLeavesALongOne();
  gta6d::TestAcrossThreads();
  return test::Finish("lock_within_tests");
}
