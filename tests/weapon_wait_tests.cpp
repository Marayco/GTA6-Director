#include "core/weapon_wait.h"

#include <initializer_list>

#include "check.h"

using namespace gta6d;

namespace {

using Do = WeaponWait::Do;

constexpr unsigned kRifle = 0x298D4E30, kGrenade = 0xC24E18BF, kBomb = 0x25EAE03C, kPistol = 0x1B06D571;
constexpr int kFoot = WeaponWait::kNoSeat, kDriver = -1, kPassenger = 0;
constexpr uint64_t kTick = 16;

// Somebody's hand in the game, as it was seen: on a driver's seat it takes no rifle and says nothing, what it takes on a
// seat is there at once, and on foot a weapon comes once the world has run a moment. Around it the ticks of plugin/arms.cpp.
struct Hand {
  WeaponWait wait;
  bool world_runs = false;      // the film plays
  bool awaited = false;
  uint64_t now = 1000000;       // the time of the PC, which goes on in a pause
  unsigned wish = 0, in = 0, comes = 0;
  int seat = kFoot;
  uint64_t comes_in = 0, runs_until = 0, looked_at = 0;
  int runs = 0, emptied = 0, told = 0;

  bool Takes(unsigned weapon) const { return !(seat == kDriver && weapon == kRifle); }
  void Tell() {
    ++told;
    if (!Takes(wish)) return;
    if (seat != kFoot) in = wish;
    else if (comes != wish) comes = wish, comes_in = 300;
  }
  void Wants(unsigned weapon, int on) {
    const bool another = weapon != wish;
    wish = weapon;
    seat = on;
    wait.Asks(wish, seat);
    if (another) {
      Tell();
      wait.Told(now);
    }
  }
  void Goes(uint64_t ms) {
    for (const uint64_t until = now + ms; now < until; now += kTick) {
      wait.Asks(wish, seat);
      if (now - looked_at >= 200) {
        looked_at = now;
        switch (wait.Look(now, in == wish, true)) {
          case Do::Nothing: break;
          case Do::Tell: Tell(); break;
          case Do::Empty:
            in = 0;
            ++emptied;
            break;
        }
      }
      const bool goes = world_runs || now < runs_until;
      if (!goes && wait.Runs(now, false, awaited)) {
        ++runs;
        runs_until = now + 500;
      }
      if (goes && comes != 0) {
        comes_in = comes_in > kTick ? comes_in - kTick : 0;
        if (comes_in == 0) in = comes, comes = 0;
      }
    }
  }
};

// Paused on a seat with a weapon the game never puts in the hand there, the world runs once and stands for good, and the
// hand is empty, not with what was in it before. Fails if it runs on (a paused film's street moved for 25 s, and again
// each 5 s for two minutes).
void APausedSeatStandsStill() {
  Hand hand;
  hand.in = kPistol;
  hand.Wants(kRifle, kDriver);
  hand.Goes(180000);
  CHECK(hand.runs == 1 && hand.emptied == 1 && hand.in == 0);
}

// Each change of weapon has its one time at the most, also back to one that was refused before; what the seat takes is there.
void EachChangeHasItsTime() {
  Hand hand;
  for (const unsigned weapon : {kRifle, kGrenade, kBomb, kRifle, kPistol}) {
    hand.runs = 0;
    hand.Wants(weapon, kDriver);
    hand.Goes(20000);
    CHECK(hand.runs <= 1 && hand.in == (weapon == kRifle ? 0 : weapon));
  }
}

// Being given and then told is one weapon: no time for each.
void GivenAndToldIsOne() {
  WeaponWait wait;
  int runs = 0;
  wait.Asks(kRifle, kDriver);
  for (uint64_t now = 1000; now < 3000; now += kTick) runs += wait.Runs(now, true, false) ? 1 : 0;
  CHECK(runs == 1);
  wait.Told(3000);
  for (uint64_t now = 3000; now < 9000; now += kTick) runs += wait.Runs(now, false, false) ? 1 : 0;
  CHECK(runs == 1);
}

// On foot it comes within the few times the world may run; one that never comes ends too.
void OnFootAFewTimes() {
  Hand hand;
  hand.Wants(kRifle, kFoot);
  hand.Goes(3000);
  CHECK(hand.in == kRifle && hand.runs >= 1 && hand.runs <= WeaponWait::kRunsOnFoot);
  WeaponWait never;
  never.Asks(kRifle, kFoot);
  never.Told(1000);
  int runs = 0;
  for (uint64_t now = 1000; now < 200000; now += kTick) runs += never.Runs(now, false, false) ? 1 : 0;
  CHECK(runs == WeaponWait::kRunsOnFoot);
}

// While a place is read in, or a picture waits, one on foot is waited for as long as it takes (3 to 18 s were seen); on a
// seat only for as long as it is being given: what is refused there would hold up an export.
void APictureWaits() {
  WeaponWait wait;
  wait.Asks(kRifle, kFoot);
  wait.Told(1000);
  for (uint64_t now = 1000; now < 19000; now += kTick) CHECK(wait.Runs(now, false, true));
  CHECK(wait.ran() == 0);   // and has its times afterwards
  wait.Asks(kRifle, kDriver);
  for (uint64_t now = 19000; now < 20000; now += kTick) CHECK(wait.Runs(now, true, true));
  wait.Told(20000);
  int runs = 0;
  for (uint64_t now = 20000; now < 60000; now += kTick) runs += wait.Runs(now, false, true) ? 1 : 0;
  CHECK(runs == 1);
}

// The actor drives, where the game takes no rifle, and is on foot after that: it has the rifle again, soon, however long it
// sat, with the film paused at both moments (a click on the timeline) and as it plays. Fails if the refusal, or the wait of
// the seat that is over, goes on after it.
void OutOfTheSeatItHasTheRifle() {
  for (const bool plays : {false, true}) {
    for (const uint64_t sat : {200ull, 1000ull, 3000ull, 30000ull, 200000ull}) {
      Hand hand;
      hand.world_runs = plays;
      hand.Wants(kRifle, kDriver);
      hand.Goes(sat);
      CHECK(hand.in == 0);
      hand.runs = 0;
      hand.Wants(kRifle, kFoot);
      hand.Goes(1500);
      CHECK(hand.in == kRifle && hand.runs <= WeaponWait::kRunsOnFoot);
      hand.runs = 0;
      hand.Goes(60000);
      CHECK(hand.in == kRifle && hand.runs == 0);
      // And in again, and out again.
      hand.Wants(kRifle, kDriver);
      hand.in = 0;   // the game takes it from them as they get in
      hand.Goes(sat);
      hand.Wants(kRifle, kFoot);
      hand.Goes(1500);
      CHECK(hand.in == kRifle);
    }
  }
}

// A passenger fires from the seat: there the game takes the rifle. It is in the hand from the start to the last shot, the
// world runs for nothing, and one the game put away in between is told again.
void APassengerFires() {
  for (const bool plays : {false, true}) {
    Hand hand;
    hand.world_runs = plays;
    hand.Wants(kRifle, kPassenger);
    CHECK(hand.in == kRifle);
    for (int shot = 0; shot < 60; ++shot) {
      hand.Goes(500);
      CHECK(hand.in == kRifle);
    }
    CHECK(hand.emptied == 0 && hand.told == 1 && hand.runs <= 1);
    hand.in = 0;
    hand.Goes(400);
    CHECK(hand.in == kRifle && hand.emptied == 0);
  }
}

// From the driver's seat to the passenger's: what the one refused the other takes, at once.
void AnotherSeatIsANewWait() {
  Hand hand;
  hand.Wants(kRifle, kDriver);
  hand.Goes(10000);
  CHECK(hand.in == 0);
  hand.Wants(kRifle, kPassenger);
  hand.Goes(400);
  CHECK(hand.in == kRifle);
}

}  // namespace

int main() {
  APausedSeatStandsStill();
  EachChangeHasItsTime();
  GivenAndToldIsOne();
  OnFootAFewTimes();
  APictureWaits();
  OutOfTheSeatItHasTheRifle();
  APassengerFires();
  AnotherSeatIsANewWait();
  return test::Finish("weapon_wait_tests");
}
