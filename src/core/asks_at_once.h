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

}  // namespace gta6d
