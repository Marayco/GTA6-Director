#pragma once

// A game that stands still: when that is written down, and how.
//
// A game that stops answering is closed by Windows some 20 s later and leaves nothing that says why. So the plugin's watch
// (plugin/hang_watch.h) writes the call stacks of the threads into the log while it stands: once after 8 s, once more after
// 12 s, so that a long wait can be told from a lock, and a line when it runs again. This is what of it needs no game: the
// times, which threads are written, and their text. Nothing here takes memory, which a thread that stands may have locked.

#include <cstddef>
#include <cstdint>

namespace gta6d {

inline constexpr uint64_t kHangQuietMs = 1000;    // scripts that have not run for this long are silent
inline constexpr uint64_t kHangFirstMs = 8000;    // both silent for this long: written
inline constexpr uint64_t kHangAgainMs = 12000;   // ... and once more: a person closes a game that stands after 13 s or later
inline constexpr uint64_t kHangGapMs = 5000;      // two looks further apart than this: the PC slept, and so did the game
inline constexpr int kMostHangs = 5;              // in one session: a game that stands again and again fills no log

enum class HangStep { Nothing, Write, WriteAgain, RunsAgain };

struct HangWatch {
  uint64_t looked_ms = 0;   // when it was looked at last
  uint64_t stood_ms = 0;    // how long it has stood; after RunsAgain, how long it did
  bool stands = false;
  int written = 0;          // times in this stand
  int hangs = 0;            // stands written
};

// One look: whether the scripts ran within kHangQuietMs, and whether the window's thread answered. It stands while neither
// does. A stand that was written is over when both do again.
HangStep HangLook(HangWatch* watch, bool scripts_run, bool window_answers, uint64_t now_ms);

// A module of the process. Kept in the order of their bases.
struct HangModule {
  uintptr_t base = 0;
  uintptr_t end = 0;
  char name[64] = {};   // the file's name, without its folder
};
// The file name for the log: letters outside ASCII become '?', and a long one is cut.
void HangModuleName(const wchar_t* name, HangModule* module);
const HangModule* HangModuleOf(const HangModule* modules, int count, uintptr_t address);

inline constexpr int kHangFrames = 24;     // of one stack
inline constexpr int kHangThreads = 512;   // looked at
inline constexpr int kHangOthers = 20;     // stacks written beside those of the threads that have a name (plugin/hang_watch.cpp)

struct HangThread {
  uint32_t id = 0;
  uint32_t state = 0;      // Windows' number for what it does (KTHREAD_STATE); 0 when it is not known
  uint32_t reason = 0;     // ... and for what it waits for (KWAIT_REASON)
  uint32_t busy_ms = 0;    // its processor time between the two looks at it
  uint64_t used = 0;       // its processor time at the first, in 100 ns
  bool in_game = false;    // the game or the plugin is in its stack
  int like = 0;            // others with the same stack, which are not written
  int frames = 0;
  uint32_t guesses = 0;    // a bit for each frame that was only found on the stack
  uintptr_t at[kHangFrames] = {};
};

// Waits for work or for another program's request, as most threads do: nothing to be learned from it.
bool HangIdle(uint32_t state, uint32_t reason);
const char* HangDoes(uint32_t state, uint32_t reason);

// "module+0x1234", a '?' behind a guess. One outside of every module is given as it is: other mods and the plugin put code
// there, and the log may name it ("the plugin's procedure is in front of the game window's").
inline constexpr size_t kHangFrameRoom = 96;
void HangFrameText(char (&text)[kHangFrameRoom], uintptr_t address, bool guess, const HangModule* modules, int count);

// Which of the threads are written, as their places in `picked`: those that used the processor first, then those of the game,
// those that wait for a lock first. One for each stack, with the number of the others in `like`. Threads without a stack
// are left out. How many were picked; `count` is at most kHangThreads.
int HangPick(HangThread* threads, int count, int* picked, int most);

// Values that point into the stack at `from` made to point into its copy at `to`.
void HangMovePointers(uint64_t* values, size_t count, uint64_t from, uint64_t size, uint64_t to);

}  // namespace gta6d
