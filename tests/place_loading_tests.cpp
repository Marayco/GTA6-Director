// Whether the game still loads a place, by what it reads (core/place_loading.h).

#include "core/place_loading.h"

#include <algorithm>
#include <cmath>

#include "check.h"

using namespace gta6d;

namespace {

#define CHECK_NEAR(a, b, within) CHECK(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= (within))

// Looks at it every 0.1 s, `rate` reads a second meanwhile.
struct Game {
  PlaceLoading loading;
  double now = 100.0, reads = 5000.0;
  void Goes(double seconds, double rate, bool rests = true) {
    for (double t = 0; t < seconds - 1e-6; t += 0.1) {
      now += 0.1;
      reads += rate * 0.1;
      loading.See(now, static_cast<uint64_t>(reads), rests);
    }
  }
  // A second of a place that loads: 400 to 1200 reads, never two of them alike.
  void ReadsAPlace() { Goes(1.0, 800 + 400 * std::sin(2.1 * read_a_place++)); }
  int read_a_place = 0;
  void Lands() { loading.Landed(now); }
  double calm() const { return loading.CalmFor(now); }
  bool loads() const { return loading.Loads(now); }
};

void NotKnowingIsNoCalm() {
  Game game;
  CHECK(game.calm() == 0.0);
  game.loading.See(game.now, 5000);
  CHECK(game.calm() == 0.0 && !game.loads());
  game.Goes(4.0, 14);
  CHECK(game.calm() > 3.5 && game.calm() < 4.5 && !game.loads());
}

void APlaceLoads() {
  Game game;
  game.Goes(5.0, 14);
  game.Goes(20.0, 500);
  CHECK(game.loads() && game.calm() < 1.1);
  // A second with fewer reads in the middle of it is not its end.
  game.Goes(1.0, 100);
  CHECK(game.loads());
  game.Goes(5.0, 700);
  CHECK(game.loads() && game.calm() < 1.1);
  game.Goes(4.0, 14);
  CHECK(!game.loads() && game.calm() > 2.5);
}

// A piece that comes late is waited for, but the person is not told of a place being loaded.
void APieceNowAndThen() {
  Game game;
  game.Goes(30.0, 14);
  game.Goes(1.5, 460);
  CHECK(!game.loads() && game.calm() < 1.6);
  game.Goes(4.0, 14);
  CHECK(!game.loads() && game.calm() > 2.5);
  game.Goes(1.5, 460);
  CHECK(!game.loads());
}

void ACounterThatStartsAnew() {
  Game game;
  game.Goes(3.0, 14);
  game.loading.See(game.now + 1.0, 3);
  CHECK(game.loading.rate() == 0.0);
}

// A process that something else reads in all the time, 300 a second (2026-12-28: no place was ever there on that PC, and
// each of its exports waited to the end of its patience).
void AProcessThatReadsAllTheTime() {
  Game game;
  game.Goes(5.0, 300);
  CHECK(game.calm() >= 3.0 && !game.loads());
  CHECK_NEAR(game.loading.usual(), 300, 5);
  // The next place is loaded in 5 s: seen as before, and over 3 s after.
  game.Lands();
  game.Goes(5.0, 1200);
  CHECK(game.loads() && game.calm() < 1.1);
  game.Goes(4.2, 300);
  CHECK(!game.loads() && game.calm() >= 3.0);
  // One loaded slowly, only 150 more a second than usual, is one too.
  game.Lands();
  game.Goes(20.0, 450);
  CHECK(game.loads() && game.calm() < 1.1);
  // Nothing reads quite evenly: a sixth more or less from second to second is no loading, a place on top of it is.
  Game uneven;
  const auto second = [&](double more) { uneven.Goes(1.0, more + 300 + 50 * std::sin(2.1 * uneven.read_a_place++)); };
  for (int i = 0; i < 6; ++i) second(0);
  CHECK(uneven.calm() >= 3.0);
  for (int i = 0; i < 100; ++i) {
    second(0);
    CHECK(uneven.calm() >= 3.0);
  }
  uneven.Lands();
  for (int i = 0; i < 20; ++i) second(i % 2 ? 400 : 1100);
  CHECK(uneven.loads() && uneven.calm() < 1.1);
  for (int i = 0; i < 5; ++i) second(0);
  CHECK(!uneven.loads() && uneven.calm() >= 3.0);
  // On a PC that reads as little as others all is as it was: 200 a second are some.
  Game other;
  other.Goes(10.0, 20);
  CHECK(other.loading.limit() == PlaceLoading::kBusyReads);
  other.Lands();
  other.Goes(5.0, 1200);
  CHECK(other.loads());
  other.Goes(10.0, 200);
  CHECK(other.loads() && other.calm() < 1.1);
  other.Goes(4.0, 20);
  CHECK(!other.loads() && other.calm() > 2.5);
}

// What is usual is not known yet where the first thing seen is a place that loads.
void TheUsualIsLearnedAfterTheFirstPlace() {
  // It falls slowly: over only when it has levelled out.
  Game game;
  game.Lands();
  for (const double rate : {1200.0, 900.0, 700.0, 500.0}) {
    game.Goes(5.0, rate);
    CHECK(game.calm() < 1.1);
  }
  game.Goes(4.2, 290);
  CHECK(game.calm() >= 3.0 && !game.loads());
  CHECK_NEAR(game.loading.usual(), 290, 5);
  // The very load that was measured, from the plugin's first moment on: 33 s, and at no time was it taken for the usual.
  Game first;
  first.Lands();
  for (int i = 0; i < 33; ++i) {
    first.ReadsAPlace();
    CHECK(first.calm() < 3.0 && first.loading.usual() < 0);
  }
  first.Goes(4.2, 14);
  CHECK(first.calm() >= 3.0 && first.loading.limit() == PlaceLoading::kBusyReads);
  // A small place where much else is read: that goes on evenly, though it is no small part of the most.
  Game level;
  level.Lands();
  level.Goes(4.0, 800);
  level.Goes(10.0, 500);
  CHECK(level.calm() < 1.1);
  level.Goes(8.0, 500);
  CHECK(level.calm() >= 3.0);
  // Neither calm nor level: a minute after the landing it is taken for what it is here.
  Game wild;
  wild.Lands();
  for (int i = 0; i < 31; ++i) {
    wild.Goes(1.0, 400);
    wild.Goes(1.0, 700);
    if (i < 28) CHECK(wild.calm() < 2.5);
  }
  wild.Goes(5.0, 500);
  CHECK(wild.calm() >= 3.0);
}

// The usual is the last minute's, and that of a camera at rest: what a flight reads is its own.
void TheUsualFollowsWhatIsThere() {
  Game game;
  game.Goes(10.0, 20);
  game.Goes(40.0, 600, false);
  CHECK(game.loading.limit() == PlaceLoading::kBusyReads && game.loads());
  // Something begins to read, and stops again.
  game.Goes(80.0, 600);
  CHECK(game.calm() >= 3.0);
  CHECK_NEAR(game.loading.limit(), 750, 10);
  game.Goes(5.0, 20);
  CHECK(game.loading.limit() == PlaceLoading::kBusyReads);
}

// The second settling of a view, when its place is there: the ticks in which it was found to be, and the runs for it.
struct Second {
  PlaceComes place;
  double now = 50;
  int found = 0, runs = 0, unsure = 0;
  // `calm_from`: since when nothing much is read, as of `now`; far ahead for never.
  void Goes(double seconds, double calm_from, bool may = true) {
    const double end = now + seconds;
    while (now < end - 1e-6) {
      now += 1.0 / 30;
      if (place.waits()) {
        const bool came = place.See(now, std::max(0.0, now - calm_from));
        CHECK(came == place.came());
        found += came ? 1 : 0;
        unsure += place.Unsure(now) ? 1 : 0;
      }
      if (place.there() && may) {
        ++runs;
        place.Ran();
      }
    }
  }
};
constexpr double kNever = 1e9;

void AViewSettlesAgainWhenItsPlaceIsThere() {
  Second view;
  view.Goes(10, 0);
  CHECK(view.found == 0 && !view.place.waits());   // nothing landed
  view.place.Landed(view.now);
  view.Goes(2.8, 0);   // still calm from before: its reads begin a moment later
  CHECK(view.found == 0 && view.place.comes() && view.place.owes());
  view.Goes(5, kNever);
  CHECK(view.found == 0 && view.place.owes());
  view.Goes(5, view.now);
  CHECK(view.found == 1 && view.runs == 1 && !view.place.waits() && !view.place.comes() && !view.place.owes());
  // In a frozen moment the world may not run: it is found there once, and the run is made up for later.
  view.place.Landed(view.now);
  view.Goes(20, view.now, false);
  CHECK(view.found == 2 && view.runs == 1 && !view.place.comes());
  view.Goes(1, 0);
  CHECK(view.found == 2 && view.runs == 2);
  CHECK(view.unsure == 1);   // of the first alone, which was not there after some seconds
}

// No calm at all: once at the latest so long after the landing, and only once.
void AViewSettlesAgainWithoutCalmToo() {
  Second view;
  view.place.Landed(view.now);
  view.Goes(PlaceComes::kMost - 1, kNever);
  CHECK(view.found == 0 && view.runs == 0 && view.place.comes());
  view.Goes(300, kNever);
  CHECK(view.found == 1 && view.runs == 1 && view.unsure == 1);
  CHECK(!view.place.comes() && !view.place.owes());   // no picture waits for it any more
  // It comes in after all: for that the world runs once more.
  view.Goes(100, view.now);
  CHECK(view.found == 2 && view.runs == 2 && !view.place.waits());
}

}  // namespace

int main() {
  NotKnowingIsNoCalm();
  APlaceLoads();
  APieceNowAndThen();
  ACounterThatStartsAnew();
  AProcessThatReadsAllTheTime();
  TheUsualIsLearnedAfterTheFirstPlace();
  TheUsualFollowsWhatIsThere();
  AViewSettlesAgainWhenItsPlaceIsThere();
  AViewSettlesAgainWithoutCalmToo();
  return test::Finish("place_loading_tests");
}
