#include "core/asks_at_once.h"

#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

struct Ask {
  uint64_t given_at = 0;
};
using Asks = std::vector<Ask>;
constexpr uint64_t kNow = 50000;

void AFewNewOnesAreAllThereIsRoomFor() {
  CHECK(!AsksFull(Asks{}, kNow, kPeopleAsked));
  CHECK(!AsksFull(Asks{{kNow}, {kNow}}, kNow, kPeopleAsked));
  CHECK(AsksFull(Asks{{kNow}, {kNow}, {kNow}}, kNow, kPeopleAsked));
  CHECK(AsksFull(Asks{{0}, {0}, {0}}, kNow, kPeopleAsked));   // not handed to the game yet: they count, however long
}

// Fails if three slow ones hold up everybody behind them again.
void ASlowOneHoldsNobodyUp() {
  const uint64_t slow = kNow - kAskCountsMs;
  CHECK(AsksFull(Asks{{slow + 1}, {slow + 1}, {slow + 1}}, kNow, kPeopleAsked));
  CHECK(!AsksFull(Asks{{slow}, {slow}, {slow}}, kNow, kPeopleAsked));
  CHECK(!AsksFull(Asks{{slow}, {slow}, {slow}, {kNow}, {kNow}}, kNow, kPeopleAsked));
  CHECK(AsksFull(Asks{{slow}, {kNow}, {kNow}, {kNow}}, kNow, kPeopleAsked));
}

// All of them slow: one more each time there is room, up to the end and never past it, with a place left for a vehicle.
void ThereIsAnEndToIt() {
  Asks asks;
  for (uint64_t now = kNow; now < kNow + 60000; now += 33) {
    while (!AsksFull(asks, now, kPeopleAsked)) asks.push_back({now});
  }
  CHECK(asks.size() == kPeopleAsked.most);
  CHECK(!AsksFull(asks, kNow + 60000, kEveryAsk));
  asks.push_back({kNow});
  CHECK(AsksFull(asks, kNow + 60000, kEveryAsk));
}

}  // namespace

int main() {
  AFewNewOnesAreAllThereIsRoomFor();
  ASlowOneHoldsNobodyUp();
  ThereIsAnEndToIt();
  return test::Finish("asks_at_once_tests");
}
