#include "core/limp_watch.h"

#include "check.h"

using namespace gta6d;

namespace {

void TestNobodyLimpIsLeft() {
  LimpWatch watch;
  for (int i = 0; i < 100; ++i) {
    const LimpWatch::Step step = watch.Tick(false);
    CHECK(!step.began && !step.ask && !step.looked);
  }
  CHECK(!watch.limp() && watch.times() == 0 && watch.asks() == 0);
}

// Asked at once, and looked at some ticks later, once.
void TestOneWhoComesOutOfIt() {
  LimpWatch watch;
  const LimpWatch::Step first = watch.Tick(true);
  CHECK(first.began && first.ask && !first.looked && watch.limp());
  int looks = 0;
  for (int i = 1; i <= 100; ++i) {
    const LimpWatch::Step step = watch.Tick(false);
    CHECK(!step.began && !step.ask && step.looked == (i == LimpWatch::kLookAfter));
    looks += step.looked;
  }
  CHECK(looks == 1 && !watch.limp() && watch.times() == 1 && watch.asks() == 1);
}

// One the asks do not help is asked for again now and then, and each is looked at: it shows in the count of the asks, where
// the times stay at one.
void TestOneWhoStaysLimp() {
  LimpWatch watch;
  int asks = 0, looks = 0;
  for (int i = 0; i < 3 * LimpWatch::kAskAgain; ++i) {
    const LimpWatch::Step step = watch.Tick(true);
    CHECK(step.began == (i == 0) && step.ask == (i % LimpWatch::kAskAgain == 0) && step.looked == (i % LimpWatch::kAskAgain == LimpWatch::kLookAfter));
    asks += step.ask;
    looks += step.looked;
  }
  CHECK(asks == 3 && looks == 3 && watch.limp() && watch.times() == 1 && watch.asks() == 3);
}

// Out and limp again right away: not asked every tick, but as soon as the last ask was looked at.
void TestOneWhoGoesInAndOut() {
  LimpWatch watch;
  int asks = 0, looks = 0;
  for (int i = 0; i < 30; ++i) {
    const LimpWatch::Step step = watch.Tick(i % 2 == 0);
    asks += step.ask;
    looks += step.looked;
  }
  CHECK(asks == 5 && looks == 5 && watch.times() == 15);
  LimpWatch again;
  again.Tick(true);
  for (int i = 0; i < 2; ++i) again.Tick(false);
  for (int i = 3; i < 6; ++i) CHECK(again.Tick(true).ask == (i == LimpWatch::kLookAfter));
}

void TestOneLetGo() {
  LimpWatch watch;
  watch.Tick(true);
  watch.LetGo();
  CHECK(!watch.limp() && watch.times() == 1);
  for (int i = 0; i < 10; ++i) CHECK(!watch.Tick(false).looked);
  const LimpWatch::Step step = watch.Tick(true);
  CHECK(step.began && step.ask && watch.times() == 2 && watch.asks() == 2);
}

}  // namespace

int main() {
  TestNobodyLimpIsLeft();
  TestOneWhoComesOutOfIt();
  TestOneWhoStaysLimp();
  TestOneWhoGoesInAndOut();
  TestOneLetGo();
  return test::Finish("limp_watch_tests");
}
