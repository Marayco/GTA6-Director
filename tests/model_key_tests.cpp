// The game's model keys and name hashes (core/model_key.h).

#include "core/model_key.h"

#include "check.h"

using namespace gta6d;

int main() {
  // The player's own model, as Kerosene read it from the game (its README, "Research notes").
  CHECK(ModelKey("player_story000_00") == 0x6B13B6B43F959856ull);
  CHECK(ModelKey("PLAYER_STORY000_00") == 0x6B13B6B43F959856ull);
  CHECK(ModelKey("player_story000_01") != ModelKey("player_story000_00"));
  // MurmurHash3 x64 128 of nothing, seed 0, is 0.
  CHECK(ModelKey("") == 0);
  // Every length of tail goes through its own branch: no two of these may meet.
  const char* text = "abcdefghijklmnopqrstuvwxyz0123456789";
  for (size_t a = 1; a < 36; ++a) {
    for (size_t b = a + 1; b <= 36; ++b) CHECK(ModelKey(std::string_view(text, a)) != ModelKey(std::string_view(text, b)));
  }
  // A model known by its key alone (one of the street's people in none of the director's lists, 2026-12-16):
  // "0x" and sixteen digits are the key; anything else is a name.
  CHECK(ModelKey("0xBADF481359D393AF") == 0xBADF481359D393AFull);
  CHECK(ModelKey("0xbadf481359d393af") == 0xBADF481359D393AFull);
  CHECK(KeyName(0xBADF481359D393AFull) == "0xBADF481359D393AF");
  CHECK(ModelKey(KeyName(0x6B13B6B43F959856ull)) == ModelKey("player_story000_00"));
  CHECK(KeyName(1) == "0x0000000000000001");
  CHECK(ModelKey("0xBADF481359D393A") != 0xBADF481359D393Aull);     // fifteen digits: a name
  CHECK(ModelKey("0xBADF481359D393AG") != 0xBADF481359D393A0ull);   // not a digit: a name
  // The classic 32-bit hash: known values from GTA V's tables.
  CHECK(Joaat("adder") == 0xB779A091u);
  CHECK(Joaat("ADDER") == 0xB779A091u);
  CHECK(Joaat("DEFAULT_SCRIPTED_CAMERA") == 0x19286A9u);
  return test::Finish("model_key_tests");
}
