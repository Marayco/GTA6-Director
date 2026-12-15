#pragma once

// The natives the `native` debug command will not call by hand.
//
// The game's VI_*_ASYNC natives start a task that the game goes on working at for several frames:
// they want the calling program's own token, the task's block pinned while it runs, its state read
// until it has ended, and the block let go again (src/plugin/spawn.cpp does all of that). Called
// bare from the command line the native answers with a task and the game goes down a moment later
// inside its own code (2026-12-15: VI_GIVE_ITEM_TO_PED_ASYNC).

#include <cstdint>

namespace gta6d {

// Why this native is not to be called by hand, or null for one that may be.
const char* NativeNeedsItsSequence(uint64_t id);

}  // namespace gta6d
