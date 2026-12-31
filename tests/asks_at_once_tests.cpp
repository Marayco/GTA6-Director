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

// Fails if what hangs on a body waits again for as long as the game takes for its two slowest people.
void WhatIsWornGoesBehindThem() {
  const uint64_t slow = kNow - kAskCountsMs;
  CHECK(!AsksFull(Asks{{kNow}}, kNow, kWornAsked));
  CHECK(AsksFull(Asks{{kNow}, {kNow}}, kNow, kWornAsked));
  CHECK(!AsksFull(Asks{{slow}, {slow}}, kNow, kWornAsked));
  CHECK(!AsksFull(Asks{{slow}, {slow}, {slow}, {kNow}}, kNow, kWornAsked));
  // All of them slow: a person and a vehicle have their places after it.
  Asks asks(kWornAsked.most - 1, Ask{slow});
  CHECK(!AsksFull(asks, kNow, kWornAsked));
  asks.push_back({slow});
  CHECK(AsksFull(asks, kNow, kWornAsked) && !AsksFull(asks, kNow, kPeopleAsked));
  asks.push_back({slow});
  CHECK(!AsksFull(asks, kNow, kEveryAsk));
}

// Fails if a fast PC gives the game less time than a slow one.
void AFastPcWaitsAsLong() {
  CHECK(!AskGivenUp(144 * 17, 17000));
  CHECK(!AskGivenUp(144 * 89, 89000));
  CHECK(AskGivenUp(144 * 90, 90000));
  CHECK(!AskGivenUp(15 * 90, 90000));    // few frames, as the desktop is used: it is given them all
  CHECK(AskGivenUp(15 * 160, 160000));
}

}  // namespace

int main() {
  AFewNewOnesAreAllThereIsRoomFor();
  ASlowOneHoldsNobodyUp();
  ThereIsAnEndToIt();
  WhatIsWornGoesBehindThem();
  AFastPcWaitsAsLong();
  return test::Finish("asks_at_once_tests");
}
