#pragma once

// A read of the game's frame that found none, tried again for so long and no longer.
//
// With little memory free the game may draw nothing for ten seconds and more, and an export waits that out. But the game
// can also go on drawing while no read ever comes back (the editor's drawing was switched off after a fault): each wait
// was then over at once, a new one began, and the export never ended.

namespace gta6d {

// `read` until it succeeds, for `most` seconds in all. After one that failed `again(left)` waits for the game to draw,
// at most that many seconds, and says whether to read once more. `now`: a clock in seconds.
template <typename Read, typename Again, typename Now>
bool ReadAgainWithin(double most, Read&& read, Again&& again, Now&& now) {
  const double end = now() + most;
  while (!read()) {
    const double left = end - now();
    if (left <= 0 || !again(left)) return false;
  }
  return true;
}

}  // namespace gta6d
