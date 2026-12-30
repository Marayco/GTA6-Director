// Which of the game's script threads the plugin's tick runs in (core/thread_choice.h).

#include "core/thread_choice.h"

#include "check.h"

using namespace gta6d;

int main() {
  // 2026-12-16: thread 101 called in all 60 frames, the game's flow (2) in 59: the flow. Fails if the tick goes
  // to the thread that won by a frame.
  CHECK(ElectedThread({{101, 60}, {2, 59}}) == 2);
  // 2026-12-29: regional thread 26 called 60/60 while thread 2 called 56/60; thread 26 later unloaded on Travel
  // and left its thread-keyed ped freeze stuck on the player. Thread 2 must win whenever it is active (>= half).
  CHECK(ElectedThread({{26, 60}, {2, 56}}) == 2);
  CHECK(ElectedThread({{2, 61}, {57, 61}, {101, 60}}) == 2);
  // A thread that called far less often is not chosen for being older.
  CHECK(ElectedThread({{2, 20}, {101, 60}}) == 101);
  CHECK(ElectedThread({{7, 57}, {101, 60}}) == 7);   // within the slack
  CHECK(ElectedThread({{7, 56}, {101, 60}}) == 101);  // past it
  CHECK(ElectedThread({{7, 57}, {101, 60}, {3, 10}}) == 7);
  // Nobody, or nobody that called.
  CHECK(ElectedThread({}) == -1);
  CHECK(ElectedThread({{5, 0}}) == -1);
  CHECK(ElectedThread({{9, 1}}) == 9);
  return test::Finish("thread_choice_tests");
}
