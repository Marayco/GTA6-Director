#include "core/own_character.h"

#include "check.h"

using namespace gta6d;

namespace {

// The character is a ghost only while the person wants it hidden, the camera is on and it is neither in a
// film's vehicle nor down. Fails if a dying character is held (the game then stood at "Wasted" for good).
void ADyingCharacterIsLeftToTheGame() {
  CHECK(GhostTheCharacter(true, true, false, false));
  CHECK(!GhostTheCharacter(true, true, false, true));    // down: the game's
  CHECK(!GhostTheCharacter(false, true, false, false));  // the person wants to see it
  CHECK(!GhostTheCharacter(true, false, false, false));  // the person plays
  CHECK(!GhostTheCharacter(true, true, true, false));    // at the wheel of a recorded drive
}

}  // namespace

int main() {
  ADyingCharacterIsLeftToTheGame();
  return test::Finish("own_character_tests");
}
