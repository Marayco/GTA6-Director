#include "core/seat_exit.h"

#include "check.h"

using namespace gta6d;

namespace {

constexpr float kMark[3] = {1, 2, 3};
constexpr float kGround[3] = {1, 2.1f, 3};

// A person as the game has them: out of the seat they lean until the tick after, and what turns or freezes them before that
// leaves them leaning for good.
struct Person {
  bool seated = true;
  bool leans = true;
  bool keeps_tilt = false;
  bool frozen = false;
  float heading = 0;
  int out_for = 0;
  SeatExit exit;

  void TakenOut() { seated = false; }
  void Told(float to) {
    if (leans) keeps_tilt = true;
    heading = to;
  }
  void Face(float to) {
    if (!exit.Turn(to, leans)) Told(to);
  }
  void Frame() {
    if (!seated && ++out_for >= 1) leans = keeps_tilt;
  }
  SeatExit::Now Tick() {
    const SeatExit::Now now = exit.Tick(seated, leans, false);
    if (now.turn) Told(exit.heading());
    if (now.hold) {
      if (leans) keeps_tilt = true;
      frozen = true;
    }
    return now;
  }
};

// Fails if the heading is told in the tick they are taken out in: they would stand on their head.
void UprightBeforeTurnedAndFrozen() {
  Person one;
  CHECK(!one.Tick().over);   // let go in the director's tick, still seated in the next
  one.TakenOut();
  one.Face(2);
  one.exit.Hold(kMark);
  CHECK(one.heading == 0 && !one.keeps_tilt);
  one.Frame();
  SeatExit::Now now = one.Tick();
  CHECK(now.turn && !now.hold && !now.over && one.heading == 2 && !one.frozen);
  one.Frame();
  now = one.Tick();
  CHECK(!now.turn && now.hold && now.over && one.frozen && !one.leans && !one.keeps_tilt);
  CHECK(one.exit.place()[1] == kMark[1]);
}

void ToldLaterItIsToldAtOnce() {
  Person one;
  one.TakenOut();
  one.Face(2);
  one.Frame();
  one.Face(3);   // upright by now
  CHECK(one.heading == 3 && !one.keeps_tilt);
  CHECK(!one.Tick().turn && one.heading == 3);
}

void MovedInBetweenTheyStayThere() {
  SeatExit exit;
  exit.Moved(kGround);   // nobody asked for them to be held yet
  exit.Hold(kMark);
  exit.Moved(kGround);
  CHECK(exit.place()[1] == kGround[1]);
  exit.Loose();
  exit.Tick(false, false, false);
  CHECK(!exit.Tick(false, false, false).hold);
}

void OverWhenTheyNeverComeUpright() {
  SeatExit exit;
  exit.Turn(2, true);
  exit.Hold(kMark);
  for (int i = 1; i < SeatExit::kMostTicks; ++i) CHECK(!exit.Tick(false, true, false).over);
  const SeatExit::Now last = exit.Tick(false, true, false);
  CHECK(last.over && last.turn && last.hold);
}

void SeatedAgainOrDyingTheyAreLeftAlone() {
  SeatExit seated;
  seated.Turn(2, true);
  seated.Hold(kMark);
  for (int i = 1; i < SeatExit::kMostTicks; ++i) CHECK(!seated.Tick(true, true, false).over);
  SeatExit::Now now = seated.Tick(true, true, false);
  CHECK(now.over && !now.turn && !now.hold);
  SeatExit down;
  down.Turn(2, true);
  down.Hold(kMark);
  now = down.Tick(false, true, true);
  CHECK(now.over && !now.turn && !now.hold);
}

}  // namespace

int main() {
  UprightBeforeTurnedAndFrozen();
  ToldLaterItIsToldAtOnce();
  MovedInBetweenTheyStayThere();
  OverWhenTheyNeverComeUpright();
  SeatedAgainOrDyingTheyAreLeftAlone();
  return test::Finish("seat_exit_tests");
}
