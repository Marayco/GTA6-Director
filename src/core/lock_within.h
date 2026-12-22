#pragma once

// A lock tried for a moment rather than once.
//
// The director's tick runs on the game's script thread and must not stand there while the editor is at its film, so it
// tried the film's lock once and left the tick out when it was taken. But the editor's frame holds it for half a
// millisecond of every one it draws, and a tick left out is a frame in which the film's vehicles and people go on by
// themselves (tests/sync_tests.cpp: twice as far off as with every tick). Waiting out what the editor does each frame
// costs the game nothing that is seen; a long hold (a film saved, a question asked of the game with the lock held) is
// still left alone.

#include <chrono>
#include <mutex>
#include <thread>

namespace gta6d {

// `clock`: for the tests, which have no other thread to wait for.
template <typename Mutex, typename Clock = std::chrono::steady_clock>
std::unique_lock<Mutex> LockWithin(Mutex& mutex, std::chrono::microseconds longest) {
  std::unique_lock<Mutex> lock(mutex, std::try_to_lock);
  if (lock.owns_lock()) return lock;
  const auto until = Clock::now() + longest;
  while (!lock.owns_lock() && Clock::now() < until) {
    std::this_thread::yield();
    (void)lock.try_lock();
  }
  return lock;
}

}  // namespace gta6d
