#include "core/weapon_wait.h"

#include <initializer_list>
#include <string>
#include <vector>

#include "check.h"
#include "core/gun_place.h"
#include "core/gun_waits.h"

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
  bool settles = false;         // ... by a picture in a world that stands for good, not by one of a video that runs
  bool held = false;            // paused as it played: nothing runs for it
  bool hands_free = true;
  uint64_t now = 1000000;       // the time of the PC, which goes on in a pause
  uint64_t tick = kTick;        // of it from one of the game's frames to the next
  double step = 0.001 * kTick;  // seconds the world goes on by in one, while it runs
  double world = 0;             // its time so far
  unsigned wish = 0, in = 0, comes = 0;
  int seat = kFoot;
  double takes = 0.3;           // seconds of the world until a weapon is in the hand on foot
  double seat_takes = 0;        // ... and on a seat
  bool no_rifle = true;         // the driver's seat takes none
  bool from_empty = false;      // a seat takes one in an empty hand alone
  int lost = 0;                 // so many times it is told for nothing
  double comes_in = 0, left = 0;
  uint64_t looked_at = 0;
  int runs = 0, emptied = 0, told = 0;

  bool Takes(unsigned weapon) const { return !(seat == kDriver && weapon == kRifle && no_rifle) && !(seat != kFoot && from_empty && in != 0); }
  void Tell() {
    ++told;
    if (lost > 0) {
      --lost;
      return;
    }
    if (!Takes(wish)) return;
    if (seat != kFoot && seat_takes == 0) in = wish;
    else if (comes != wish) comes = wish, comes_in = seat != kFoot ? seat_takes : takes;
  }
  void Wants(unsigned weapon, int on) {
    const bool another = weapon != wish;
    wish = weapon;
    seat = on;
    wait.Asks(wish, seat);
    if (another) {
      comes = 0;
      Tell();
      wait.Told(now, world);
    }
  }
  // A picture begins and waits for what is not in the hand: until it is made. The time that took, in ms.
  uint64_t Pictured() {
    const uint64_t from = now;
    awaited = settles = true;
    wait.Anew(now, world);
    do Goes(tick);
    while ((left > 0 || wait.Owes(now)) && now - from < 60000);
    awaited = settles = false;
    return now - from;
  }
  // A scene, or whatever else has the hands, takes the weapon out of them.
  void Taken() {
    hands_free = false;
    in = comes = 0;
  }
  void Goes(uint64_t ms) {
    for (const uint64_t until = now + ms; now < until; now += tick) {
      wait.Asks(wish, seat);
      if (!hands_free) wait.HandsTaken();
      if (hands_free && now - looked_at >= 200) {
        looked_at = now;
        switch (wait.Look(now, world, in == wish, true)) {
          case Do::Nothing: break;
          case Do::Tell: Tell(); break;
          case Do::Empty:
            in = comes = 0;
            ++emptied;
            break;
        }
      }
      if (!world_runs && !held && left <= 0) {
        left = wait.Runs(now, world, false, awaited, !awaited || settles);
        if (left > 0) ++runs;
      }
      const double goes = world_runs ? step : left > 0 ? 1.0 / 30 : 0;   // a world that stands runs in steps of a thirtieth
      left -= goes;
      world += goes;
      if (goes > 0 && comes != 0) {
        comes_in -= goes;
        if (comes_in <= 0) in = comes, comes = 0;
      }
    }
  }
};

// Paused on a seat with a weapon the game never puts in the hand there, the world runs twice at the most and stands for good,
// and the hand is empty, not with what was in it before. Fails if it runs on (a paused film's street moved for 25 s, and again
// each 5 s for two minutes).
void APausedSeatStandsStill() {
  Hand hand;
  hand.in = kPistol;
  hand.Wants(kRifle, kDriver);
  hand.Goes(180000);
  CHECK(hand.runs <= 2 && hand.emptied == 1 && hand.in == 0);
}

// Each change of weapon has its two times at the most, also back to one that was refused before; what the seat takes is there.
void EachChangeHasItsTime() {
  Hand hand;
  for (const unsigned weapon : {kRifle, kGrenade, kBomb, kRifle, kPistol}) {
    hand.runs = 0;
    hand.Wants(weapon, kDriver);
    hand.Goes(20000);
    CHECK(hand.runs <= (weapon == kRifle ? 2 : 1) && hand.in == (weapon == kRifle ? 0 : weapon));
  }
}

// Being given and then told is one weapon: no time for each.
void GivenAndToldIsOne() {
  WeaponWait wait;
  int runs = 0;
  wait.Asks(kRifle, kDriver);
  for (uint64_t now = 1000; now < 3000; now += kTick) runs += wait.Runs(now, 0, true, false, true) > 0 ? 1 : 0;
  CHECK(runs == 1);
  wait.Told(3000, 0);
  for (uint64_t now = 3000; now < 9000; now += kTick) runs += wait.Runs(now, 0, false, false, true) > 0 ? 1 : 0;
  CHECK(runs == 1);
}

// On foot it comes within the few times the world may run; one that never comes ends too.
void OnFootAFewTimes() {
  Hand hand;
  hand.Wants(kRifle, kFoot);
  hand.Goes(3000);
  CHECK(hand.in == kRifle && hand.runs >= 1 && hand.runs <= WeaponWait::kRunsOnFoot);
  Hand never;
  never.takes = 1e9;
  never.Wants(kRifle, kFoot);
  never.Goes(200000);
  CHECK(never.in == 0 && never.runs == WeaponWait::kRunsOnFoot);
}

// While a place is read in, or a picture waits, one on foot is waited for as long as it takes (3 to 18 s were seen); on a
// seat only for as long as it is being given: what is refused there would hold up an export.
void APictureWaits() {
  WeaponWait wait;
  wait.Asks(kRifle, kFoot);
  wait.Told(1000, 0);
  for (uint64_t now = 1000; now < 19000; now += kTick) CHECK(wait.Runs(now, 0, false, true, false) > 0);
  CHECK(wait.ran() == 0);   // and has its times afterwards
  wait.Asks(kRifle, kDriver);
  for (uint64_t now = 19000; now < 20000; now += kTick) CHECK(wait.Runs(now, 0, true, true, false) > 0);
  wait.Told(20000, 0);
  int runs = 0;
  for (uint64_t now = 20000; now < 60000; now += kTick) runs += wait.Runs(now, 0, false, true, false) > 0 ? 1 : 0;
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

// A scene's clip takes the weapon out of the hands, and out of the clip it is back in them: each time, however often, in a
// paused film, on foot and on a passenger's seat. Fails if the times the world may run are those of the whole session.
void PutAwayAndBackEachTime() {
  for (const int seat : {kFoot, kPassenger}) {
    for (const uint64_t tick : {8ull, 16ull, 33ull}) {
      Hand hand;
      hand.tick = tick;
      hand.seat_takes = 0.3;
      hand.Wants(kRifle, seat);
      hand.Goes(6000);
      CHECK(hand.in == kRifle);
      for (int round = 0; round < 12; ++round) {
        // Soon after each other too: fails if it is told again only so long after the last time.
        const bool soon = round >= 6;
        hand.Taken();
        hand.Goes(soon ? 1000 : 6000);
        hand.hands_free = true;
        hand.runs = 0;
        hand.Goes(soon ? 1500 : 6000);
        CHECK(hand.in == kRifle && hand.runs >= 1);
      }
    }
  }
}

// One the game itself puts away again and again, with nothing else at the hands, does not run a paused world for ever.
void WhatTheGamePutsAwayEnds() {
  Hand hand;
  hand.Wants(kRifle, kFoot);
  for (int i = 0; i < 60; ++i) {
    hand.Goes(6000);
    hand.in = hand.comes = 0;
  }
  CHECK(hand.runs <= WeaponWait::kRunsOnFoot);
}

// A video is made picture by picture: 160 ms of the clock for 33 ms of the world. What the seat takes in 0.9 s of the world
// is waited for that long, and is not taken out of the hand on its way. Fails if the clock alone is asked.
void AVideoGoesByTheWorld() {
  for (const uint64_t tick : {33ull, 160ull, 800ull}) {
    Hand hand;
    hand.world_runs = true;
    hand.tick = tick;
    hand.step = 1.0 / 30;
    hand.no_rifle = false;
    hand.seat_takes = 0.9;
    hand.in = kGrenade;
    hand.Wants(kRifle, kDriver);
    const double from = hand.world;
    while (hand.in != kRifle && hand.world - from < 5) hand.Goes(tick);
    CHECK(hand.emptied == 0 && hand.world - from < 1.0);
    // One the seat never takes is out of the hand after a second of the world, and a second and a half of the clock.
    hand.no_rifle = true;
    hand.in = kGrenade;
    hand.wait.Asks(kGrenade, kDriver);
    hand.wish = kGrenade;
    hand.Wants(kRifle, kDriver);
    const double again = hand.world;
    while (hand.in != 0 && hand.world - again < 5) hand.Goes(tick);
    CHECK(hand.emptied == 1 && hand.world - again >= 0.95 && hand.world - again < 1.8);
  }
}

// The seat takes the rifle, but slower than one time of the world, or in an empty hand alone: it is told a second time soon
// after the hand was emptied, and there it is, paused and as the film plays.
void ASlowSeatHasItTheSecondTime() {
  for (const bool plays : {false, true}) {
    for (const bool from_empty : {false, true}) {
      Hand hand;
      hand.world_runs = plays;
      hand.no_rifle = false;
      hand.from_empty = from_empty;
      hand.seat_takes = from_empty ? 0.2 : 0.9;
      hand.in = kGrenade;
      hand.Wants(kRifle, kDriver);
      hand.Goes(3500);
      CHECK(hand.in == kRifle && hand.runs <= 2);
      hand.runs = 0;
      hand.Goes(120000);
      CHECK(hand.in == kRifle && hand.runs == 0);
    }
  }
}

// The clock of a PC that has not been on for long.
void SoonAfterTheStart() {
  WeaponWait wait;
  wait.Asks(kRifle, kDriver);
  wait.Told(100, 0);
  for (uint64_t now = 100; now < 1700; now += kTick) wait.Runs(now, 0.5, false, false, true);
  CHECK(wait.Look(1700, 0.5, false, true) == Do::Empty);
  int told = 0;
  for (uint64_t now = 1900; now < 2700; now += 200) told += wait.Look(now, 0.5, false, true) == Do::Tell ? 1 : 0;
  CHECK(told == 1);
}

// On foot, told for nothing the first time (it was dropped with what he did): the second time has its time of the world, on
// a fast PC too, where the times before it are over in no time. Fails if all are spent before the game is told again.
void TheSecondTellingHasItsTime() {
  for (const uint64_t tick : {4ull, 7ull, 8ull, 16ull, 33ull}) {
    Hand hand;
    hand.tick = tick;
    hand.lost = 1;
    hand.Wants(kRifle, kFoot);
    hand.Goes(4000);
    CHECK(hand.in == kRifle && hand.runs <= WeaponWait::kRunsOnFoot);
  }
}

// It did not come in a pause, and minutes later a still is taken, or a video begins: for that it is waited for again, as
// long as for one just told, and once. Fails if the time the world stood counts.
void APictureBeginsTheWaitAnew() {
  Hand hand;
  hand.takes = 4;
  hand.Wants(kRifle, kFoot);
  hand.Goes(300000);
  CHECK(hand.in == 0);
  hand.awaited = true;
  hand.wait.Anew(hand.now, hand.world);
  hand.Goes(8000);
  CHECK(hand.in == kRifle);
  // One that never comes holds no picture up for ever.
  Hand never;
  never.takes = 1e9;
  never.Wants(kRifle, kFoot);
  never.Goes(300000);
  never.awaited = true;
  never.wait.Anew(never.now, never.world);
  never.Goes(WeaponWait::kStillComesMs + 1000);
  never.runs = 0;
  never.Goes(300000);
  CHECK(never.runs == 0);
  // What is in the hand has nothing to wait for.
  WeaponWait had;
  had.Asks(kRifle, kFoot);
  had.Told(1000, 0);
  had.Look(2000, 1, true, true);
  had.Anew(3000, 1);
  CHECK(had.told_at() == 0 && had.Runs(3000, 1, false, true, true) == 0 && !had.Owes(3000));
}

// A still soon after a click: the slow rifle of a driver is in the hand before it is made, whenever in the wait it is asked
// for. Fails if a seat is waited for no longer than its one time of the world.
void AStillWaitsForTheSeat() {
  for (const uint64_t after : {16ull, 300ull, 1000ull, 1550ull, 1700ull, 1900ull, 2500ull}) {
    for (const uint64_t tick : {7ull, 16ull, 33ull}) {
      Hand hand;
      hand.tick = tick;
      hand.no_rifle = false;
      hand.seat_takes = 0.9;
      hand.in = kGrenade;
      hand.Wants(kRifle, kDriver);
      hand.Goes(after);
      const uint64_t took = hand.Pictured();
      CHECK(hand.in == kRifle && took < 5000);
      CHECK(hand.Pictured() <= tick);
    }
  }
  // What the seat never takes holds it up once and for some seconds, and the hand is empty in it, not with what was in it.
  Hand hand;
  hand.in = kGrenade;
  hand.Wants(kRifle, kDriver);
  hand.Goes(300);
  const uint64_t took = hand.Pictured();
  CHECK(hand.in == 0 && took < 5000 && hand.emptied == 1);
  for (int i = 0; i < 5; ++i) CHECK(hand.Pictured() <= kTick);
  // One that is not on them at all is not waited for.
  WeaponWait gone;
  gone.Asks(kRifle, kDriver);
  gone.Told(1000, 0);
  CHECK(gone.Owes(1000));
  gone.Look(1200, 0, false, false);
  CHECK(!gone.Owes(1200));
}

// The rifle a driver's seat refuses is drawn again in the pass for a long video's sound, and minutes later the video waits for its
// view once more: seconds, whether or not the wait is begun anew. Fails if a weapon the world runs for no more is waited for.
void RefusedMinutesBeforeThePicture() {
  for (const bool anew : {true, false}) {
    Hand hand;
    hand.world_runs = true;
    hand.Wants(kRifle, kDriver);
    hand.Goes(WeaponWait::kStillComesMs + 10000);
    CHECK(hand.in == 0 && hand.wait.told_at() != 0);
    hand.world_runs = false;
    hand.awaited = hand.settles = true;
    if (anew) hand.wait.Anew(hand.now, hand.world);
    const uint64_t from = hand.now;
    do hand.Goes(kTick);
    while ((hand.left > 0 || hand.wait.Owes(hand.now)) && hand.now - from < 60000);
    CHECK(hand.now - from < 5000);
  }
  // The place was read in for more than two minutes before the world stood for good.
  Hand hand;
  hand.awaited = true;
  hand.Wants(kRifle, kDriver);
  hand.Goes(1000);
  CHECK(hand.wait.Owes(hand.now));
  hand.Goes(WeaponWait::kStillComesMs + 10000);
  hand.settles = true;
  hand.Goes(kTick);
  CHECK(!hand.wait.Owes(hand.now));
}

// A video of a world the person stood: nothing of the world's time goes by in it, and the seat's refusal is seen by the
// clock. Fails if one that is awaited is never taken for standing: the grenade stayed in the hand to the end of the video.
void AVideoOfAWorldThatStands() {
  Hand hand;
  hand.awaited = hand.settles = true;
  hand.in = kGrenade;
  hand.Wants(kRifle, kDriver);
  hand.Goes(2000);
  CHECK(hand.emptied == 1 && hand.in == 0);
}

// Paused as it played, a moment after the weapon changed, and minutes later a click further on in the same ride: from there it
// is waited for as if it was told then. Fails if the time in the pause counts.
void AfterAHeldPause() {
  for (const bool takes : {true, false}) {
    Hand hand;
    hand.no_rifle = !takes;
    hand.seat_takes = 0.9;
    hand.in = kGrenade;
    hand.world_runs = true;
    hand.Wants(kRifle, kDriver);
    hand.Goes(300);
    hand.world_runs = false;
    hand.held = true;
    hand.Goes(180000);
    CHECK(hand.in == kGrenade && hand.runs == 0);
    hand.held = false;
    hand.wait.Anew(hand.now, hand.world);
    hand.Goes(4000);
    CHECK(hand.in == (takes ? kRifle : 0u) && hand.runs >= 1 && hand.runs <= 2);
  }
}

// A click, and Play a moment later: the world runs again, and the rifle that needs a second of it is not taken out of the hand
// just before it comes. Fails if a world that stood is taken to stand on.
void PlayedSoonAfterAClick() {
  for (const uint64_t paused : {700ull, 1200ull, 1400ull}) {
    Hand hand;
    hand.no_rifle = false;
    hand.seat_takes = 0.9;
    hand.in = kGrenade;
    hand.Wants(kRifle, kDriver);
    hand.Goes(paused);
    CHECK(hand.in == kGrenade);
    hand.world_runs = true;
    hand.Goes(600);
    CHECK(hand.in == kRifle && hand.emptied == 0);
  }
}

// Somebody whom the game wants the rifle in the hand of from the moment it was told, and who has it on the back from `back` ms on and
// in the hand from `right` ms on, looked at as plugin/arms.cpp does.
struct Slow {
  WeaponWait wait;
  uint64_t right = ~0ull, back = ~0ull;
  uint64_t began = 1000000, now = 1000000, looked_at = 0;
  int told = 0, emptied = 0;
  double says = -1;   // the seconds of the line in the log that it is in the hand

  Slow(uint64_t in_the_hand, uint64_t on_the_back, int seat = kFoot) : right(in_the_hand), back(on_the_back) {
    wait.Asks(kRifle, seat);
    wait.Told(now, 0);
  }
  double world() const { return static_cast<double>(now - began) / 1000; }
  GunAnswers has() const {
    GunAnswers answers;
    answers.right = now - began >= right ? kRifle : kUnarmedWeapon;
    if (answers.right != kRifle && now - began >= back) answers.body[kBack] = kRifle;
    answers.wanted = kRifle;
    return answers;
  }
  void Goes(uint64_t ms) {
    for (const uint64_t until = now + ms; now < until; now += kTick) {
      if (now - looked_at < 50) continue;
      looked_at = now;
      const bool come = HasCome(has(), kRifle);
      const uint64_t first = wait.first_told();
      const Do now_do = wait.Look(now, world(), come, !come);
      told += now_do == Do::Tell ? 1 : 0;
      emptied += now_do == Do::Empty ? 1 : 0;
      if (come && first != 0) says = static_cast<double>(now - first) / 1000;
      CHECK(come == (InTheRightHand(has()) == kRifle) && (wait.told_at() == 0) == come && wait.in_the_hand() == come);
    }
  }
};

// Told to be in the hand it is told again until it is in that: not once the game only wants it there, nor once it was given and hangs on
// the back. Fails with the old questions: the first took the wanted one for held, and the hand stayed empty; the second the one
// on the back, where the game puts an actor's rifle and shows it to nobody.
void ToldUntilItIsInTheHand() {
  const auto told = [](uint64_t right, uint64_t back) {
    Slow one(right, back);
    one.Goes(26000);
    return one.told;
  };
  CHECK(told(100, ~0ull) == 0 && told(1000, ~0ull) == 1 && told(1000, 0) == 1);
  CHECK(told(~0ull, ~0ull) == 6 && told(~0ull, 0) == 6 && told(~0ull, 1000) == 6);
}

// The log says when it came, by the first telling: told at 0 and in the hand at 3.8 s it is 3.8 s, though a picture has begun to
// wait for it anew at 2 s. It said 0.0 s of a rifle that took 38.
void TheLogSaysWhenItCame() {
  for (const uint64_t comes : {3800ull, 38000ull}) {
    Slow one(comes, 0);
    one.Goes(2000);
    one.wait.Anew(one.now, one.world());
    one.Goes(comes);
    CHECK(one.says >= static_cast<double>(comes) / 1000 && one.says < static_cast<double>(comes) / 1000 + 0.1);
  }
}

// 38 s of a rifle that is wanted at once and is nowhere, as after a film was opened: it is not in the hand for so long, on foot and
// on a passenger's seat, and is told again by the times there are.
void ThirtyEightSecondsOfNothing() {
  Slow walks(38000, ~0ull), sits(38000, ~0ull, kPassenger);
  for (int i = 0; i < 379; ++i) {
    walks.Goes(96);
    sits.Goes(96);
    CHECK(!walks.wait.in_the_hand() && walks.says < 0 && !sits.wait.in_the_hand() && sits.says < 0);
  }
  CHECK(walks.told == 8 && walks.emptied == 0);   // 0.4 s after the first time, and then every 5 s
  CHECK(sits.told == 8 && sits.emptied == 1);     // soon after the hand was emptied, and then every 5 s
  walks.Goes(2000);
  sits.Goes(2000);
  CHECK(walks.wait.in_the_hand() && walks.says > 37.9 && walks.says < 38.2 && sits.wait.in_the_hand() && sits.says > 37.9);
}

// A picture begins once it is there, however long that takes, up to two minutes. One that did not come by then holds no other picture
// up, nor the film that is played, until it was in the hand once more.
void APictureBeginsWithTheWeaponInTheHand() {
  const auto waits = [](Slow* one, bool being_given = false) {   // seconds
    const uint64_t from = one->now;
    one->wait.Anew(one->now, one->world());
    while (one->wait.Awaited(one->now, being_given, true) && one->now - from < 300000) {
      CHECK(!one->wait.in_the_hand());
      one->Goes(kTick);
    }
    return static_cast<double>(one->now - from) / 1000;
  };
  Slow late(38000, 0);
  late.Goes(1000);
  const double took = waits(&late);
  CHECK(took > 36.9 && took < 37.2 && late.wait.in_the_hand());
  CHECK(waits(&late) == 0);
  Slow never(400000, 0);
  const double most = waits(&never);
  CHECK(most > 119.9 && most < 120.2);
  CHECK(waits(&never) == 0 && waits(&never, true) == 0 && !never.wait.Awaited(never.now, false, false));
  never.Goes(300000);
  CHECK(never.wait.in_the_hand());
  never.right = 1000000;   // put away by the game, and told again
  never.Goes(6000);
  CHECK(never.wait.told_at() != 0 && waits(&never) > 100);
  // Nothing is waited for that is not to be in a hand, and what is only given to them yet is.
  WeaponWait none;
  none.Asks(0, kFoot);
  CHECK(!none.Awaited(1000, true, true));
  none.Asks(kRifle, kFoot);
  CHECK(none.Awaited(1000, true, true) && none.Awaited(1000, true, false) && !none.Awaited(1000, false, true));
  // A driver whom the game gives no rifle there is waited for as long as there is something to try.
  Hand drives;
  drives.awaited = drives.settles = true;
  drives.Wants(kRifle, kDriver);
  const uint64_t from = drives.now;
  while (drives.wait.Awaited(drives.now, false, true) && drives.now - from < 60000) drives.Goes(kTick);
  CHECK(drives.now - from < 5000 && drives.in == 0);
}

// A paused film's world runs a few times for one that is only wanted, and then stands, as for one that never comes: the right question
// lets it wait, and no longer than its rules say.
void APausedWorldRunsNoMoreForIt() {
  Slow one(~0ull, 0);
  int runs = 0;
  for (uint64_t ms = 0; ms < 200000; ms += kTick) {
    one.Goes(kTick);
    runs += one.wait.Runs(one.now, 0, false, false, true) > 0 ? 1 : 0;
  }
  CHECK(runs == WeaponWait::kRunsOnFoot);
}

using Begins = PlayWaits::Begins;

// A film that is played from the editor stands at its first moment until the weapons are there, for 3 s at the most, and goes on
// without the one that did not come. Fails when it plays at once, and when it waits for as long as a picture.
void PlayWaitsALittle() {
  const auto plays = [](double comes, double* took, std::vector<int>* missing) {
    PlayWaits waits;
    int stood = 0;
    for (int i = 0; i < 600; ++i) {
      const double now = 50 + i / 60.0;
      GunsNow guns;
      (i / 60.0 >= comes ? guns.there : guns.to_come).push_back(4);
      guns.there.push_back(9);
      if (waits.Waits(i == 0 ? Begins::Played : Begins::Not, guns, true, now)) ++stood;
    }
    *took = waits.took();
    *missing = waits.missing();
    return stood / 60.0;
  };
  double took = 0;
  std::vector<int> missing;
  CHECK(plays(0, &took, &missing) == 0 && took == 0 && missing.empty());
  const double one = plays(1.5, &took, &missing);
  CHECK(one > 1.45 && one < 1.55 && took > 1.45 && took < 1.55 && missing.empty());
  const double never = plays(1e9, &took, &missing);
  CHECK(never > 2.95 && never < 3.05 && took > 2.95 && took < 3.05 && missing == std::vector<int>{4});
}

// ... and at the first moment of each round. Whose weapon did not come in the 3 s is not waited for in the rounds after that, or
// a loop would stand for 3 s in each; once it was there it is, and so it is when the film is played anew.
void ALoopBeginsWithTheWeaponToo() {
  PlayWaits waits;
  double now = 10;
  const auto stands = [&](Begins begins, const GunsNow& guns) {   // ticks
    int ticks = 0;
    for (; waits.Waits(ticks == 0 ? begins : Begins::Not, guns, true, now) && ticks < 600; ++ticks) now += 1 / 60.0;
    now += 5;
    return ticks;
  };
  const GunsNow there{{}, {4, 9}}, one{{4}, {9}}, both{{4, 9}, {}};
  CHECK(stands(Begins::Played, there) == 0 && stands(Begins::Not, one) == 0);   // in the middle of the film nothing waits
  const int first = stands(Begins::Round, one);
  CHECK(first >= 179 && first <= 181 && waits.missing() == std::vector<int>{4});
  CHECK(stands(Begins::Round, one) == 0 && stands(Begins::Round, one) == 0);
  CHECK(stands(Begins::Round, both) >= 179 && waits.missing() == std::vector<int>{9});   // another one is waited for, once
  CHECK(stands(Begins::Not, there) == 0 && stands(Begins::Round, one) >= 179);
  CHECK(stands(Begins::Round, one) == 0 && stands(Begins::Played, one) >= 179);
  waits.Waits(Begins::Played, both, true, now);
  waits.Stops();   // paused
  CHECK(stands(Begins::Not, both) == 0);
}

// Played from its end it begins at its first moment, where nobody has looked at the hands yet: it stands for the tick that takes.
void PlayedFromElsewhereItLooksFirst() {
  PlayWaits waits;
  CHECK(waits.Waits(Begins::Played, {}, false, 1.0) && !waits.Waits(Begins::Not, {}, true, 1.02) && waits.missing().empty());
  CHECK(waits.Waits(Begins::Played, {}, false, 2.0) && waits.Waits(Begins::Not, {{4}, {}}, true, 2.02));
  CHECK(!waits.Waits(Begins::Not, {{}, {4}}, true, 2.3));
  CHECK(waits.Waits(Begins::Played, {}, false, 3.0) && !waits.Waits(Begins::Not, {}, false, 6.1));   // nobody looks at all
}

struct Comes {
  double here = 0, dressed = 0;   // seconds after Play
};
// The inside of a building the film's camera is in, there so many seconds after Play.
struct Room {
  uint64_t name = 0;
  double here = 0;
};
// The seconds a film stands that is played with these people and vehicles on their way, a tenth of a second at a time.
double StandsFor(PlayWaitsForTheScene* waits, const std::vector<Comes>& people, const std::vector<Comes>& vehicles, double at = 0,
                 const Room& room = {}, uint64_t film = 7) {
  static double clock = 100;
  const double began = clock;
  const auto now = [&] {
    ArrivalNow comes;
    for (const Comes& one : people) {
      ++comes.people;
      comes.people_here += clock - began >= one.here;
      comes.people_dressed += clock - began >= one.dressed;
    }
    for (const Comes& one : vehicles) {
      ++comes.vehicles;
      comes.vehicles_here += clock - began >= one.dressed;
    }
    comes.inside = room.name;
    comes.room = room.name != 0 && clock - began < room.here;
    return comes;
  };
  for (bool played = true; waits->Waits(played, now(), true, film, at, clock) && clock - began < 1000; played = false) clock += 0.1;
  return clock - began;
}
constexpr double kNever = 1e9;

// A film played 33 s after it was opened on a slow disk (2026-12-29): two people more after 18 s, then nobody for 47 s, the last ones
// after 90 s and the last car's look after 99 s. Fails when it plays without them, as it did: 17 of 19 came in during the play.
void PlayWaitsForWhoIsStillLoading() {
  std::vector<Comes> people = {{-15, -14}, {-15, -14}, {18, 18.5}, {18, 18.5}}, vehicles = {{-15, -13}, {-14, -12}, {65, 67.5}};
  for (int i = 0; i < 4; ++i) people.push_back({67.5, 68});
  for (int i = 0; i < 5; ++i) people.push_back({72 + i * 0.8, 73 + i * 0.8});
  for (int i = 0; i < 6; ++i) people.push_back({90.0, 90.5});
  for (int i = 0; i < 18; ++i) vehicles.push_back({66.0 + i, 82.0 + i});
  PlayWaitsForTheScene waits;
  const double stood = StandsFor(&waits, people, vehicles);
  CHECK(stood > 98.9 && stood < 99.3 && !waits.on());
  CHECK(StandsFor(&waits, {{-1, -1}}, {{-1, -1}}) == 0);   // with everybody there it goes at once
  CHECK(StandsFor(&waits, {}, {}) == 0);
}

// Whoever never comes ends the wait a minute after the last one did, and is not waited for at the next play; a scene that comes and
// comes ends it after two.
void ThatWaitEnds() {
  PlayWaitsForTheScene waits;
  const double one = StandsFor(&waits, {{5, 6}, {kNever, kNever}}, {{4, 4}});
  CHECK(one > 65.9 && one < 66.3);
  CHECK(StandsFor(&waits, {{-1, -1}, {kNever, kNever}}, {{-1, -1}}) == 0);
  CHECK(StandsFor(&waits, {{-1, -1}, {kNever, kNever}}, {{-1, -1}}, 300) == 0);
  const double another = StandsFor(&waits, {{-1, -1}, {kNever, kNever}}, {{3, 3}}, 300);   // the car can still come
  CHECK(another > 2.9 && another < 3.3);
  CHECK(StandsFor(&waits, {{-1, -1}, {-1, -1}}, {}) == 0);
  CHECK(StandsFor(&waits, {{-1, -1}, {2, 2}}, {}) > 1.9);   // all were there since: they are waited for again
  // Nobody came for a minute, and then they do: played again it waits for the rest, though fewer are missing than when it went without
  // them; and with as many missing as then it goes.
  PlayWaitsForTheScene slow;
  const double vain = StandsFor(&slow, {{70, 71}, {75, 76}, {80, 81}}, {{90, 90}});
  CHECK(vain > 59.9 && vain < 60.3);
  CHECK(StandsFor(&slow, {{60, 60}, {60, 60}, {60, 60}}, {{60, 60}}) == 0);
  const double rest = StandsFor(&slow, {{-1, -1}, {4, 5}, {8, 9}}, {{12, 12}});
  CHECK(rest > 11.9 && rest < 12.3);
  std::vector<Comes> many;
  for (int i = 0; i < 100; ++i) many.push_back({i * 10.0, i * 10.0});
  const double most = StandsFor(&waits, many, {});
  CHECK(most > 119.9 && most < 120.3);
}

// The hall of a bank came 135 s after the camera was there (2026-12-29), with everybody in it long before. A film played in it stands
// until it is there, for two minutes at the most with its people and cars together. Fails when it goes as nobody comes for a minute, and
// when an inside has two minutes of its own.
void PlayWaitsForTheInsideItsCameraIsIn() {
  const std::vector<Comes> all = {{-1, -1}, {-1, -1}}, soon = {{4, 5}, {-1, -1}};
  const auto about = [](double stood, double seconds) { return stood > seconds - 0.1 && stood < seconds + 0.3; };
  PlayWaitsForTheScene waits;
  CHECK(StandsFor(&waits, all, all, 0, {5, 0}) == 0 && !waits.room());   // it is in
  CHECK(about(StandsFor(&waits, all, all, 0, {5, 1.5}), 1.5) && waits.room());
  CHECK(about(StandsFor(&waits, all, all, 0, {5, 85}), 85) && about(StandsFor(&waits, soon, all, 0, {5, 85}), 85));
  CHECK(about(StandsFor(&waits, soon, all, 0, {5, 2}), 5));              // the last of them ends it, whoever that is
  // It never comes: two minutes once in a film, wherever in it that is, and again only once it was there.
  CHECK(about(StandsFor(&waits, soon, all, 0, {5, kNever}), 120));
  CHECK(StandsFor(&waits, all, all, 0, {5, kNever}) == 0 && StandsFor(&waits, all, all, 900, {5, kNever}) == 0);
  CHECK(waits.without(5) && !waits.without(6));
  CHECK(about(StandsFor(&waits, soon, all, 0, {5, kNever}), 5));         // its people are waited for as ever
  CHECK(about(StandsFor(&waits, all, all, 0, {6, 20}), 20));             // another one
  CHECK(StandsFor(&waits, all, all, 0, {5, 0}) == 0 && about(StandsFor(&waits, all, all, 0, {5, 30}), 30));
  CHECK(about(StandsFor(&waits, all, all, 0, {5, kNever}), 120) && about(StandsFor(&waits, all, all, 0, {5, 40}, 8), 40));   // another film
  // Its people take 100 s and the inside for ever: two minutes for both.
  std::vector<Comes> slow;
  for (int i = 1; i <= 10; ++i) slow.push_back({i * 10.0, i * 10.0});
  PlayWaitsForTheScene both;
  CHECK(about(StandsFor(&both, slow, {}, 0, {5, kNever}), 120));
  // Nobody comes for a minute, and it stands on for the inside: who comes after that is waited for as well.
  PlayWaitsForTheScene late;
  CHECK(about(StandsFor(&late, {{70, 71}, {75, 76}, {95, 96}}, {}, 0, {5, 80}), 96));
  // Somebody never comes: with the inside there the minute without anybody ends it, as it does in the street.
  PlayWaitsForTheScene never;
  CHECK(about(StandsFor(&never, {{5, 6}, {kNever, kNever}}, {}, 0, {5, 30}), 66));
  // Somebody was given up in a play before. That a car comes while the inside is on its way does not have them waited for again.
  PlayWaitsForTheScene given_up;
  const std::vector<Comes> without = {{kNever, kNever}};
  CHECK(about(StandsFor(&given_up, without, all, 0, {5, 0}), 60));
  CHECK(about(StandsFor(&given_up, without, {{3, 3}, {-1, -1}}, 480, {5, 30}), 30) && about(StandsFor(&given_up, without, all, 960, {5, 0}), 0));
  // The person pauses it and plays on.
  ArrivalNow comes;
  comes.inside = 5;
  comes.room = true;
  PlayWaitsForTheScene paused;
  CHECK(paused.Waits(true, comes, true, 7, 0, 1) && paused.Waits(false, comes, true, 7, 0, 5));
  paused.Stops();
  CHECK(!paused.Waits(true, comes, true, 7, 0, 9) && !paused.Waits(false, comes, true, 7, 0, 10));
  CHECK(!paused.Waits(false, comes, true, 7, 0, 11));   // it goes round
  paused.Stops();
  CHECK(paused.Waits(true, comes, true, 7, 480, 20));
}

// What is known of an inside between two plays. The hall came 15 s after the film had gone on without it, and the game let it go again as
// the camera left the bank: the next Play there waits for it. The person did not want to wait for it: each pause after that goes on from
// where it was held, and Play from another moment waits. Its piece of the map came as the film ran: it is waited for after all, and has
// what is left of the two minutes.
void AnInsideBetweenTwoPlays() {
  const std::vector<Comes> all = {{-1, -1}, {-1, -1}};
  const auto about = [](double stood, double seconds) { return stood > seconds - 0.1 && stood < seconds + 0.3; };
  PlayWaitsForTheScene waits;
  CHECK(about(StandsFor(&waits, all, all, 0, {5, kNever}), 120) && waits.without(5));
  waits.Seen(6);
  CHECK(waits.without(5) && StandsFor(&waits, all, all, 0, {5, 30}) == 0);
  waits.Seen(5);
  CHECK(!waits.without(5) && about(StandsFor(&waits, all, all, 0, {5, 30}), 30));

  ArrivalNow comes;
  comes.inside = 5;
  comes.room = true;
  PlayWaitsForTheScene paused;
  CHECK(paused.Waits(true, comes, true, 7, 0, 1) && !paused.by_hand() && !paused.without(5));
  paused.Stops();
  CHECK(paused.without(5));
  CHECK(!paused.Waits(true, comes, true, 7, 0, 3) && paused.by_hand());
  paused.Stops();   // it is paused as it runs
  CHECK(paused.without(5) && paused.Waits(true, comes, true, 7, 480, 20) && !paused.by_hand());
  comes.room = false;   // it is in
  CHECK(!paused.Waits(false, comes, true, 7, 480, 25) && !paused.without(5));
  paused.Stops();
  CHECK(!paused.without(5));

  // The wait was ended before the piece of the map was in, and with it the number.
  PlayWaitsForTheScene early;
  ArrivalNow piece;
  piece.room = true;
  CHECK(early.Waits(true, piece, true, 7, 0, 1));
  early.Stops();
  piece.inside = 5;
  CHECK(!early.Waits(true, piece, true, 7, 0, 3) && early.without(5) && !early.gave_up(5));
  early.PlayedOn();
  CHECK(!early.by_hand());
  early.Refuses(6);
  CHECK(early.without(6) && !early.gave_up(6));

  PlayWaitsForTheScene late;
  std::vector<Comes> slow;
  for (int i = 1; i <= 10; ++i) slow.push_back({i * 10.0, i * 10.0});
  CHECK(about(StandsFor(&late, slow, {}), 100));
  late.ComesAfterAll();
  CHECK(about(StandsFor(&late, all, all, 60, {5, kNever}), 20) && late.without(5));
  CHECK(about(StandsFor(&late, all, all, 60, {6, kNever}), 120));   // another play has all of them
  late.ComesAfterAll();
  late.Stops();
  CHECK(about(StandsFor(&late, all, all, 60, {8, kNever}), 120));
}

// A freeze of the shot from its frame 300 on. The person ended the wait in it and goes to another frame of it: its people are the same
// there, and the film goes on as it always did. Its camera goes on through the freeze, so that the inside may be another.
void AWaitEndedInAFreeze() {
  using Moment = PlayWaitsForTheScene::Moment;
  ArrivalNow comes;
  comes.people = 1;
  PlayWaitsForTheScene street;
  CHECK(street.Waits(true, comes, true, 7, Moment(350, 300), 1));
  street.Stops();
  CHECK(!street.Waits(true, comes, true, 7, Moment(320, 300), 5));
  street.Stops();
  CHECK(street.Waits(true, comes, true, 7, Moment(200, 200), 9));
  comes.inside = 5;
  comes.room = true;
  PlayWaitsForTheScene bank;
  CHECK(bank.Waits(true, comes, true, 7, Moment(350, 300), 1));
  bank.Stops();
  CHECK(bank.Waits(true, comes, true, 7, Moment(320, 300), 5));
  bank.Stops();
  CHECK(!bank.Waits(true, comes, true, 7, Moment(320, 300), 9));
}

// Paused in that wait and played again it goes, and when it is played from elsewhere it waits. A film that goes round or goes on from
// a pause was not played, and nothing waits.
void ThePersonEndsThatWait() {
  ArrivalNow comes;
  comes.people = 3;
  PlayWaitsForTheScene waits;
  CHECK(!waits.Waits(false, comes, true, 7, 0, 1) && !waits.on());
  CHECK(waits.Waits(true, comes, true, 7, 0, 2) && waits.Waits(false, comes, true, 7, 0, 5) && waits.took() == 3);
  waits.Stops();
  waits.Stops();
  CHECK(!waits.on() && !waits.Waits(true, comes, true, 7, 0, 9) && !waits.Waits(false, comes, true, 7, 0, 10));
  waits.Stops();
  CHECK(waits.Waits(true, comes, true, 7, 0, 20));
  waits.Stops();
  CHECK(waits.Waits(true, comes, true, 7, 480, 30));
  waits.Stops();
  CHECK(waits.Waits(true, comes, true, 8, 480, 40));   // another film
  comes.people = 0;   // given up
  CHECK(!waits.Waits(false, comes, true, 8, 480, 41));
  CHECK(waits.Waits(true, comes, false, 8, 0, 50) && !waits.Waits(false, comes, true, 8, 0, 50.1));   // nobody has looked there yet
}

// How many shots of a play went as bullets out of an empty hand is said once, at its end or at that of a round.
void TheShotsOfAPlayAreCounted() {
  ShotsOfAPlay shots;
  for (int i = 0; i < 48; ++i) {
    shots.Fired(i >= 45);
    CHECK(shots.Says(true, false).empty());
  }
  CHECK(shots.Says(false, false) == "45 of the 48 shots of this play went as bullets out of an empty hand");
  CHECK(shots.Says(false, false).empty());
  shots.Fired(true);
  CHECK(shots.Says(true, true).empty());   // all by the gun: nothing to say
  shots.Fired(false);
  CHECK(shots.Says(true, true) == "1 of the 1 shots of this play went as bullets out of an empty hand" && shots.Says(true, true).empty());
}

// Somebody who drops their gun in each round of a loop, as a fall or a scene has it, is given it in each. Fails while the gives are
// those of the whole film: from the fifth round on they had none.
void WhatIsLostIsGivenEachTime() {
  WeaponGives gives;
  uint64_t now = 100;
  for (int round = 0; round < 10; ++round) {
    CHECK(gives.May());
    gives.Given();
    CHECK(gives.count() == 1);
    for (int i = 0; i < 20; ++i, now += 200) CHECK(!gives.Look(now, true));
    // Away for a moment only, as one hand gives it to the other: not lost.
    CHECK(!gives.Look(now, false) && !gives.Look(now + 200, false) && !gives.Look(now + 400, true));
    now += 600;
    CHECK(!gives.Look(now, false));
    CHECK(!gives.Look(now + 400, false) && gives.Look(now + 600, false));
    now += 5000;
  }
}

// One the game never puts on them, or takes from them at once, is asked for four times and no more, however long the film plays.
void WhatNeverStaysIsGivenUp() {
  for (const int looks : {0, 1, 4}) {
    WeaponGives gives;
    int given = 0;
    uint64_t now = 100;
    for (int i = 0; i < 100; ++i, now += 1500) {
      if (gives.May()) {
        gives.Given();
        ++given;
      }
      for (int k = 0; k < looks; ++k) gives.Look(now + 200ull * static_cast<unsigned>(k), true);
      gives.Look(now + 1000, false);
    }
    CHECK(given == WeaponGives::kMost && !gives.May());
  }
}

// A film paused as it played is held as the game had it: only a weapon the person chose since then may run its world.
void ChosenInAPause() {
  ChosenWeapon chosen;
  CHECK(!chosen.InTheHold(false, "rifle") && !chosen.InTheHold(true, "rifle") && !chosen.InTheHold(true, "rifle"));
  CHECK(chosen.InTheHold(true, "pistol") && chosen.InTheHold(true, "pistol"));
  CHECK(!chosen.InTheHold(true, ""));
  CHECK(chosen.InTheHold(true, "rifle"));   // as it was before, by an undo: the pistol is in the hand
  CHECK(!chosen.InTheHold(false, "rifle") && !chosen.InTheHold(true, "rifle"));   // and nobody touched it in the next one
  CHECK(!chosen.InTheHold(false, "pistol") && !chosen.InTheHold(true, "pistol"));
  ChosenWeapon added;   // an actor put in the film in the pause
  CHECK(added.InTheHold(true, "rifle"));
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
  PutAwayAndBackEachTime();
  WhatTheGamePutsAwayEnds();
  AVideoGoesByTheWorld();
  ASlowSeatHasItTheSecondTime();
  SoonAfterTheStart();
  TheSecondTellingHasItsTime();
  APictureBeginsTheWaitAnew();
  AStillWaitsForTheSeat();
  RefusedMinutesBeforeThePicture();
  AVideoOfAWorldThatStands();
  AfterAHeldPause();
  PlayedSoonAfterAClick();
  ChosenInAPause();
  ToldUntilItIsInTheHand();
  TheLogSaysWhenItCame();
  ThirtyEightSecondsOfNothing();
  APictureBeginsWithTheWeaponInTheHand();
  APausedWorldRunsNoMoreForIt();
  PlayWaitsALittle();
  ALoopBeginsWithTheWeaponToo();
  PlayedFromElsewhereItLooksFirst();
  PlayWaitsForWhoIsStillLoading();
  ThatWaitEnds();
  PlayWaitsForTheInsideItsCameraIsIn();
  AnInsideBetweenTwoPlays();
  AWaitEndedInAFreeze();
  ThePersonEndsThatWait();
  TheShotsOfAPlayAreCounted();
  WhatIsLostIsGivenEachTime();
  WhatNeverStaysIsGivenUp();
  return test::Finish("weapon_wait_tests");
}
