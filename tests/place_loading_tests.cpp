// Whether the game still loads a place, by what it reads (core/place_loading.h).

#include "core/place_loading.h"

#include "check.h"

using namespace gta6d;

namespace {

// Looks at it every 0.1 s, `rate` reads a second meanwhile.
struct Game {
  PlaceLoading loading;
  double now = 100.0, reads = 5000.0;
  void Goes(double seconds, double rate) {
    for (double t = 0; t < seconds - 1e-6; t += 0.1) {
      now += 0.1;
      reads += rate * 0.1;
      loading.See(now, static_cast<uint64_t>(reads));
    }
  }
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

}  // namespace

int main() {
  NotKnowingIsNoCalm();
  APlaceLoads();
  APieceNowAndThen();
  ACounterThatStartsAnew();
  return test::Finish("place_loading_tests");
}
