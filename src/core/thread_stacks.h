#pragma once

// The threads of this process and their call stacks, read by one of them while others may stand holding any lock.
//
// So nothing here asks the C runtime or Windows' loader for anything a lock guards: the modules are read as a debugger
// reads them, the list of threads comes from the kernel into memory of its own. A thread is suspended only for as long as
// its registers and its stack are copied, which is all done by the kernel; the stack is walked in the copy, with the
// thread running again: the tables that say how to walk it have a lock too.
//
// By one thread at a time: the copy has one place.

#include <cstdint>

#include "core/hang_watch.h"

namespace gta6d {

inline constexpr int kMostModules = 1024;

// Once, before anything stands: finds the call the list of threads comes from.
void PrepareThreadStacks();

// The modules of the process, in the order of their bases. How many.
int ReadHangModules(HangModule* modules, int most);

// The threads of the process: what they do now. Called again with the `known` ones it gave before, it says how long each
// used the processor since. How many.
int ReadHangThreads(HangThread* threads, int most, int known);

// Copies the registers and the stack of the thread with this number, and gives where it is as its first frame. False when
// it is gone, is this thread itself, or cannot be looked at.
bool CopyThread(HangThread* thread);
// The rest of the frames of the thread that was copied last.
void WalkCopy(const HangModule* modules, int count, HangThread* thread);

}  // namespace gta6d
