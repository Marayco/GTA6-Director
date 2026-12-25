#include "check.h"
#include "core/game_start.h"

using namespace gta6d;

int main() {
  // The start file opened first and the game second: the copy is in before a script ever ran.
  CHECK(GameStillStarts(0, false, 0));
  CHECK(GameStillStarts(0, false, 7 * 60000));
  // The first tick ends it for good, however young the game is.
  CHECK(!GameStillStarts(1, false, 30000));
  CHECK(!GameStillStarts(100000, false, 30000));
  // Another copy swapped in while a notice holds the scripts: it sees no tick, and has to look at the notice.
  CHECK(!GameStillStarts(0, true, 5 * 60000));
  // The first copy of all, loaded while a notice is up in a game that runs for long.
  CHECK(!GameStillStarts(0, false, kGameStartsWithinMs));
  CHECK(!GameStillStarts(0, false, 3 * 3600000ull));
  return test::Finish("game_start_tests");
}
