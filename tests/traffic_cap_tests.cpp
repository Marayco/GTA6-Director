#include "core/traffic_cap.h"

#include <map>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

void OnlyAnOldZeroIsPutBack() {
  CHECK(HealTrafficCap(0.0f, false) == CapHeal::kBack);
  CHECK(HealTrafficCap(0.0f, true) == CapHeal::kWaits);    // a mission's own, or ours from before it: seen when it is over
  for (const bool mission : {false, true}) {
    CHECK(HealTrafficCap(1.0f, mission) == CapHeal::kLeft);
    CHECK(HealTrafficCap(0.4f, mission) == CapHeal::kLeft);
  }
}

// The game's code as it is in 1.0.2.1, by where it lies from its base.
std::map<uintptr_t, std::vector<uint8_t>> TheGame() {
  return {
      {0x4A7F920, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x83, 0x79, 0x10, 0x00, 0x78, 0x21, 0x48, 0x8D, 0x35, 0xAE, 0x4B,
                   0x05, 0x06, 0x48, 0x89, 0xF1, 0xE8, 0x06, 0x52, 0x58, 0xFB, 0xE8, 0xD1, 0xC1, 0x03, 0x00}},
      {0x4ABBB10, {0xC5, 0xFA, 0x10, 0x05, 0xC0, 0xB3, 0x50, 0x01, 0xE9, 0xE3, 0xD6, 0x64, 0xFE}},
      {0x5FC6ED8, {0x00, 0x00, 0x80, 0x3F}},
      {0x3109200, {0xC5, 0xFA, 0x11, 0x05, 0x14, 0xEB, 0x39, 0x07, 0xC3}},
  };
}

uintptr_t CapIn(const std::map<uintptr_t, std::vector<uint8_t>>& game, uintptr_t handler) {
  constexpr uintptr_t kBase = 0x7FF600000000;
  const uintptr_t cap = TrafficCapFrom(handler ? kBase + handler : 0, [&](uintptr_t at, void* out, size_t bytes) {
    const auto lies = game.find(at - kBase);
    if (lies == game.end() || lies->second.size() < bytes) return false;
    std::memcpy(out, lies->second.data(), bytes);
    return true;
  });
  return cap ? cap - kBase : 0;
}

void WhereTheLimitLies() {
  CHECK(CapIn(TheGame(), 0x4A7F920) == 0xA4A7D1C);
  CHECK(CapIn(TheGame(), 0) == 0);
  CHECK(CapIn(TheGame(), 0x3109200) == 0);   // another native's
}

// One byte of the instructions another, or a piece that cannot be read, and it is left alone.
void AnotherBuildIsLeftAlone() {
  for (const auto& piece : TheGame()) {
    auto game = TheGame();
    game.erase(piece.first);
    CHECK(CapIn(game, 0x4A7F920) == 0);
    game = TheGame();
    game[piece.first][0] ^= 1;
    CHECK(CapIn(game, 0x4A7F920) == 0);
  }
  auto game = TheGame();
  game[0x4A7F920][26] = 0xE9;
  CHECK(CapIn(game, 0x4A7F920) == 0);
  game = TheGame();
  game[0x3109200][8] = 0x90;
  CHECK(CapIn(game, 0x4A7F920) == 0);
}

}  // namespace

int main() {
  OnlyAnOldZeroIsPutBack();
  WhereTheLimitLies();
  AnotherBuildIsLeftAlone();
  return test::Finish("traffic_cap_tests");
}
