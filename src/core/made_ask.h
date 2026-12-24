#pragma once

// What becomes of an ask for a person, a vehicle or a prop once the game has ended it (plugin/spawn.cpp).
//
// Whoever asked takes what was made. When nobody does, it is the plugin's all the same, and goes: a person made for a
// hand's prop as the camera went off stood in the street for good, and so did a car the game finished after it had been
// given up.

namespace gta6d {

// An ended ask waits this many frames for whoever asked.
inline constexpr int kUnreadFrames = 900;
// What the game made less than this many frames ago is not taken out yet: it goes on setting a new vehicle up for a while
// (plugin/vehicles.cpp kMatureFrames).
inline constexpr int kNewFrames = 60;

enum class AskEnd {
  kRuns,       // the game is at it
  kWaits,      // ended: for its asker, or until what was made is old enough to go
  kTakenOut,   // nobody wants what was made: out of the game with it
  kForgotten,  // ended with nothing made, and nobody to tell
};

// `runs`: the game has not ended it. `made`: it ended with something in the game. `unread`: frames since it ended.
// `nobody`: there is nobody to take it (it was given up, or the plugin is leaving).
inline AskEnd EndOfAsk(bool runs, bool made, int unread, bool nobody) {
  if (runs) return AskEnd::kRuns;
  if (!made) return nobody || unread > kUnreadFrames ? AskEnd::kForgotten : AskEnd::kWaits;
  return unread > (nobody ? kNewFrames : kUnreadFrames) ? AskEnd::kTakenOut : AskEnd::kWaits;
}

}  // namespace gta6d
