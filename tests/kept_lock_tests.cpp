// How often the game's lock is given back after a native that faulted (core/kept_lock.h).

#include "check.h"
#include "core/kept_lock.h"

using namespace gta6d;

namespace {

LockSeen Of(uint32_t owner, uint32_t count) { return {(static_cast<uint64_t>(owner) << 32) | (owner == kNobody ? 0u : 1u), count}; }

// The lock as the game keeps it, for one thread at a time.
struct Lock {
  LockSeen seen = Of(kNobody, 0);
  void Take(uint32_t thread) { seen = seen.owner() == thread ? Of(thread, seen.count + 1) : Of(thread, 1); }
  void Give() { seen = seen.count > 1 ? Of(seen.owner(), seen.count - 1) : Of(kNobody, 0); }
};

// After a native that took the lock `kept` times and faulted, the thread has it as often as before.
void TestItIsAsBefore() {
  for (uint32_t held = 0; held < 4; ++held) {
    for (uint32_t kept = 0; kept < 4; ++kept) {
      Lock lock;
      for (uint32_t i = 0; i < held; ++i) lock.Take(7);
      const LockSeen before = lock.seen;
      for (uint32_t i = 0; i < kept; ++i) lock.Take(7);
      lock.Take(7);
      const uint32_t times = TimesToGiveBack(before, lock.seen);
      CHECK(times == kept + 1);
      for (uint32_t i = 0; i < times; ++i) lock.Give();
      CHECK(lock.seen.count == held);
      CHECK(lock.seen.owner() == (held ? 7u : kNobody));
    }
  }
}

// Another thread had it when the native was called: its count says nothing about this one.
void TestAnotherHadIt() {
  Lock lock;
  lock.Take(7);
  lock.Take(7);
  CHECK(TimesToGiveBack(Of(3, 5), lock.seen) == 2);
}

// Never more than there is, and nothing of a lock that is not this thread's.
void TestNothingToGive() {
  CHECK(TimesToGiveBack(Of(kNobody, 0), Of(kNobody, 0)) == 0);
  CHECK(TimesToGiveBack(Of(7, 3), Of(7, 3)) == 0);
  CHECK(TimesToGiveBack(Of(7, 3), Of(7, 2)) == 0);
}

}  // namespace

int main() {
  TestItIsAsBefore();
  TestAnotherHadIt();
  TestNothingToGive();
  return test::Finish("kept_lock_tests");
}
