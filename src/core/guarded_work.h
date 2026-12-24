#pragma once

// Work that may run out of memory without taking the game with it.
//
// An exception that leaves a thread's function ends the whole process, and an export asks for hundreds of megabytes in a
// game that has left little. So each thread's work, and each command, goes through RunWork: what it held is let go of on
// the way out, and who asked for it is told why it ended. Only C++ exceptions are caught: a fault in the code is none.

#include <cstddef>
#include <cstdio>
#include <exception>
#include <new>
#include <stdexcept>
#include <utility>

namespace gta6d {

constexpr size_t kWhyRoom = 160;
constexpr char kNoMemory[] = "there was not enough memory";

// Does `work`. False when an exception ended it, with the reason in `why`, which takes no memory to write.
template <typename Work>
bool RunWork(Work&& work, char (&why)[kWhyRoom]) {
  try {
    std::forward<Work>(work)();
    return true;
  } catch (const std::bad_alloc&) {
    std::snprintf(why, kWhyRoom, "%s", kNoMemory);
  } catch (const std::exception& broke) {
    std::snprintf(why, kWhyRoom, "something went wrong (%s)", broke.what());
  }
  return false;
}
template <typename Work>
bool RunWork(Work&& work) {
  char ignored[kWhyRoom] = "";
  return RunWork(std::forward<Work>(work), ignored);
}

// What has to be put back however a function ends: done once, by Now or at the end of its scope.
template <typename Work>
class AtEnd {
 public:
  explicit AtEnd(Work work) : work_(std::move(work)) {}
  ~AtEnd() { Now(); }
  AtEnd(const AtEnd&) = delete;
  AtEnd& operator=(const AtEnd&) = delete;

  void Now() {
    if (done_) return;
    done_ = true;
    RunWork(work_);
  }

 private:
  Work work_;
  bool done_ = false;
};

}  // namespace gta6d
