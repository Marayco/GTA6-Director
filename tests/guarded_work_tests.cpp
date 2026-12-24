#include "core/guarded_work.h"

#include <atomic>
#include <cstring>
#include <new>
#include <stdexcept>
#include <string>
#include <thread>

#include "check.h"
#include "core/over_rows.h"

using namespace gta6d;

namespace {

// Asked at run time, so that the compiler does not find the code after a throw to be never reached.
volatile bool g_breaks = true;
void NoMemory() {
  if (g_breaks) throw std::bad_alloc();
}
void Torn(const std::string& what) {
  if (g_breaks) throw std::runtime_error(what);
}

// An export's thread that finds no memory: the exception left the thread's function, and the game with it.
void WorkWithoutMemoryEndsAndSaysWhy() {
  char why[kWhyRoom] = "";
  CHECK(RunWork([] {}, why) && why[0] == 0);
  CHECK(!RunWork([] { NoMemory(); }, why));
  CHECK(std::strcmp(why, kNoMemory) == 0);
  CHECK(!RunWork([] { Torn("the list is torn"); }, why));
  CHECK(std::string(why).find("the list is torn") != std::string::npos);
  CHECK(!RunWork([] { Torn(std::string(1000, 'x')); }, why));   // no longer than there is room for
  CHECK(std::strlen(why) < kWhyRoom);
  CHECK(!RunWork([] { NoMemory(); }));
  std::atomic<bool> told{false};
  std::thread thread([&told] {
    char broke[kWhyRoom] = "";
    if (!RunWork([] { NoMemory(); }, broke)) told.store(true);
  });
  thread.join();
  CHECK(told.load());
}

// The camera, the grade and the world's speed go back once: where the video says so, or on the way out of one that broke.
void WhatIsPutBackIsPutBackOnce() {
  int back = 0;
  {
    AtEnd at_end([&] { ++back; });
    CHECK(back == 0);
    at_end.Now();
    CHECK(back == 1);
  }
  CHECK(back == 1);
  CHECK(!RunWork([&] {
    AtEnd at_end([&] { ++back; });
    NoMemory();
  }));
  CHECK(back == 2);
  // Putting back finds no memory either: that does not end the game on the way out.
  CHECK(!RunWork([&] {
    AtEnd at_end([&] {
      ++back;
      NoMemory();
    });
    NoMemory();
  }));
  CHECK(back == 3);
}

// A picture is made smaller on several threads: what one of them finds is the caller's to hear.
void ARowsThreadHandsItsExceptionOver() {
  char why[kWhyRoom] = "";
  CHECK(!RunWork([] {
    OverRows(4096, [](uint32_t, uint32_t) { NoMemory(); });
  }, why));
  CHECK(std::strcmp(why, kNoMemory) == 0);
  std::atomic<uint32_t> rows{0};
  OverRows(4096, [&rows](uint32_t from, uint32_t to) { rows.fetch_add(to - from); });
  CHECK(rows.load() == 4096);
}

}  // namespace

int main() {
  WorkWithoutMemoryEndsAndSaysWhy();
  WhatIsPutBackIsPutBackOnce();
  ARowsThreadHandsItsExceptionOver();
  return test::Finish("guarded_work_tests");
}
