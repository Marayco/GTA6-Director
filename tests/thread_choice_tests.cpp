// Which of the game's script threads the plugin's tick runs in (core/thread_choice.h).

#include "core/thread_choice.h"

#include "check.h"

using namespace gta6d;

int main() {
  // 2026-12-16: thread 101 called in all 60 frames, the game's flow (2) in 59: the flow. Fails if the tick goes
  // to the thread that won by a frame.
  CHECK(ElectedThread({{101, 60}, {2, 59}}) == 2);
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
