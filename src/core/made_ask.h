#pragma once

// What becomes of an ask for a person, a vehicle or a prop once the game has ended it (plugin/spawn.cpp).
//
// Whoever asked takes what was made. When nobody does, it is the plugin's all the same, and goes: a person made for a
// hand's prop as the camera went off stood in the street for good, and so did a car the game finished after it had been
// given up.

#include <cstdint>

namespace gta6d {

// An ended ask waits this many frames for whoever asked.
inline constexpr int kUnreadFrames = 900;
// What the game made less than this many frames ago is not taken out yet: it goes on setting a new vehicle up for a while
// (plugin/vehicles.cpp kMatureFrames).
inline constexpr int kNewFrames = 60;

// How the task of something that is made stands, by the state the game has it in. A weapon by itself it refuses (`by_hash`) ends in
// 7. A person, a vehicle or a prop in such a state is waited for like one that is slow: nobody knows whether it may come yet, with
// the place still loading.
enum class TaskIs { kRuns, kMade, kFailed };
inline bool SeemsRefused(uint32_t state) { return state == 6 || state == 7; }
inline TaskIs MakingIs(uint32_t state, bool by_hash) {
  return state == 5 ? TaskIs::kMade : by_hash && SeemsRefused(state) ? TaskIs::kFailed : TaskIs::kRuns;
}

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

// Until it goes it is held, hidden and met by nothing, from the frame it came in: the film's car may stand on its mark by then, and
// the game wrecks vehicles made inside each other. True in that one frame.
inline bool ToPutAway(bool made, int unread, bool nobody) { return made && nobody && unread == 0; }

// A thing someone in the film has on them, for a picture that waits until it is there (plugin/props.cpp): one the game failed
// to make this often is waited for no more, nor one that could not be fastened to them for this many ticks.
inline constexpr int kThingAsks = 3;
inline constexpr int kFastenedWithin = 150;
// `failed`: asks that ended without it, in a row; `made` and not fastened yet for `loose` ticks (0: it is fastened).
inline bool ThingToCome(bool made, int failed, int loose) {
  return made ? loose > 0 && loose < kFastenedWithin : failed < kThingAsks;
}

}  // namespace gta6d
