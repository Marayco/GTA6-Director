#pragma once

// Lines in the log about the things around the leads while a recording runs (core/thing_notes.h): what the game does with a crate, a bag
// or a chair as it is taken up, carried, put down, loaded and driven off. For questions only the running game answers: nothing of it is
// in a film, nothing is told to the game, and none of its things is made, moved or taken away. All that is asked for beside a look is a
// reference where nobody has one yet, to tell which of the game's scripts a thing belongs to: at most 100 a recording, and only while the
// game has more than 600 of them free.
//
// On the script thread.

#include <vector>

#include "plugin/body_capture.h"

namespace gta6d::thing_notes {

// Diagnostic toggle: off by default during live recordings unless explicitly enabled via
// SetEnabled(true) or the GTA6D_THING_NOTES=1 environment variable.
void SetEnabled(bool on);
bool Enabled();

// Another recording has begun.
void Reset();
// Each tick of it, after scenery::WhileRecording. `now`: game_clock::FrameSeconds; `seconds`: into the recording; `people`: who is
// followed, the leads among them.
void Tick(double now, double seconds, const std::vector<body_capture::Seen>& people);
// It is over: what it all came to.
void Ended();

}  // namespace gta6d::thing_notes
