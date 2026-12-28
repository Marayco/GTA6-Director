#pragma once

// Says in the log where the game's threads are when it stands still (core/hang_watch.h has the times and the text).
//
// A thread of its own: the notices' watch, which looks at the scripts too, waits for the game's next picture and takes
// memory, and would stand with the game. This one takes nothing while the game stands. It looks twice a second how long ago
// the scripts ran (plugin/script_tick.h), and asks the game's window for an answer only when they do not.

namespace gta6d::hang_watch {

// Starts it, in the supported build. After the script tick's Install. Until the scripts ran for the first time the game is
// loading, and nothing is written.
void Init(bool supported_build);
// Writes the stacks once now, though the game runs: to see that it can (`tick stacks`). False when the watch is not there.
bool WriteNow();
// Ends it. The first thing on the way out: the scripts and the window may stand for long then. False when it did not end in
// time: its code is still running, so the plugin must stay mapped.
bool Shutdown();

}  // namespace gta6d::hang_watch
