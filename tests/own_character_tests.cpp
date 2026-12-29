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

// Given back shortly after a vehicle of the film blew up the character is not hurt either, by the later of that and the last throw.
// Fails if only throws count, or if a video begins to wait for vehicles that blew up.
void ABlastOfAVehicleHurtsNobodyEither() {
  const auto unhurt = [](double threw_at, double blew_up_at, double now) { return now < UnhurtUntil(threw_at, blew_up_at); };
  CHECK(!unhurt(-1, -1, 0) && !unhurt(-1, -1, 103));
  CHECK(unhurt(-1, 100, 103) && unhurt(-1, 100, 119.9) && !unhurt(-1, 100, 120));
  CHECK(unhurt(90, 100, 119.9) && !unhurt(90, 100, 120));
  CHECK(unhurt(100, 90, 119.9) && !unhurt(100, 90, 120));
  CHECK(unhurt(100, -1, 119.9) && !unhurt(100, -1, 120));
  CHECK(ThrowsOutFor(-1, 103) == 0 && ThrowsOutFor(90, 103) == 7 && ThrowsOutFor(90, 111) == 0);
}

}  // namespace

int main() {
  ADyingCharacterIsLeftToTheGame();
  ABlastOfAVehicleHurtsNobodyEither();
  return test::Finish("own_character_tests");
}
