#pragma once

// Writes into the log once a minute how much memory the game holds, on the PC and on the graphics card (core/memory_text.h),
// and keeps the last numbers for `health` and the diagnostic. On a thread of its own, which sleeps in between: the script
// tick and the picture have nothing to do with it.

#include "core/memory_text.h"

namespace gta6d::memory_watch {

void Init();
// The last numbers, or nothing known before the first look.
MemoryNow Last();
// Ends it. False when it did not end in time: its code is still running, so the plugin must stay mapped.
bool Shutdown();

}  // namespace gta6d::memory_watch
