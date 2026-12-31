#pragma once

// How many people and things the game is asked for at once (plugin/spawn.cpp, plugin/actors.cpp).
//
// The game makes a person in a moment, or, while it loads the place around them, in ten seconds to a minute. A few that
// take that long must not hold up everybody behind them: an ask under way for more than a second does not count among
// the few any more, and the next one goes to the game. `most` is the end of it all the same.

#include <cstddef>
#include <cstdint>

namespace gta6d {

inline constexpr uint64_t kAskCountsMs = 1000;

struct AsksAtOnce {
  size_t few;    // that still count
  size_t most;   // under way in all
};
inline constexpr AsksAtOnce kEveryAsk{4, 10};
// Of those, people. One place of each is left for a vehicle or a weapon.
inline constexpr AsksAtOnce kPeopleAsked{kEveryAsk.few - 1, kEveryAsk.most - 1};
// What hangs on somebody's body goes to the game once most of the few are free, and leaves the people a place of the ten too.
inline constexpr AsksAtOnce kWornAsked{kEveryAsk.few / 2, kPeopleAsked.most - 1};

// Higher spawn concurrency while hydrating / syncing a standing scene (before playback starts). Keeps the same
// relative reservation invariants (a slot for vehicles/weapons behind people, and worn items behind both) so
// large multi-actor scenes stream in faster without breaking normal live-play budgets or kEveryAsk tests.
inline constexpr AsksAtOnce kSyncAsk{8, 16};
inline constexpr AsksAtOnce kSyncPeopleAsked{kSyncAsk.few - 1, kSyncAsk.most - 1};
inline constexpr AsksAtOnce kSyncWornAsked{kSyncAsk.few / 2, kSyncPeopleAsked.most - 1};

inline constexpr AsksAtOnce ForSync(bool fast) { return fast ? kSyncAsk : kEveryAsk; }
inline constexpr AsksAtOnce PeopleForSync(bool fast) { return fast ? kSyncPeopleAsked : kPeopleAsked; }
inline constexpr AsksAtOnce WornForSync(bool fast) { return fast ? kSyncWornAsked : kWornAsked; }

// `asks`, each with `given_at`: when the game was asked, in ms, 0 while it was not yet. True when no more go to it now.
template <typename List>
bool AsksFull(const List& asks, uint64_t now, AsksAtOnce limits) {
  if (asks.size() >= limits.most) return true;
  size_t counted = 0;
  for (const auto& ask : asks) {
    if (ask.given_at == 0 || now < ask.given_at + kAskCountsMs) ++counted;
  }
  return counted >= limits.few;
}

// Whether the game has had long enough to make what it was asked for. Counted in its frames, as nothing is made while its scripts
// stand, and on the clock as well: by the frames alone a PC with 144 of them a second gave it 16 s, and a weapon given up so is not
// asked for again.
inline constexpr int kGivenUpFrames = 2400;
inline constexpr uint64_t kGivenUpMs = 90000;
inline constexpr bool AskGivenUp(int frames, uint64_t waited_ms) { return frames >= kGivenUpFrames && waited_ms >= kGivenUpMs; }

}  // namespace gta6d
