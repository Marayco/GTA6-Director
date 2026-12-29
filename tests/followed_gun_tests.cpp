// The gun of the people a recording follows (core/followed_gun.h): the other lead beside the person, and who else is armed.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/followed_gun.h"
#include "core/gun_place.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/walk_plan.h"
#include "core/weapon_moves.h"

using namespace gta6d;

namespace {

constexpr char kJason[] = "player_story000_01";
constexpr char kLucia[] = "player_story000_00";
constexpr char kStreet[] = "a_f_y_aa_hiphop_casual_mixed_mid_00";
constexpr uint32_t kRifle = 0x1B06D571u;
constexpr uint32_t kPistol = 0x7F0243FEu;

bool Near(double a, double b) { return std::fabs(a - b) < 1e-3; }

GunSample Tick(double seconds, uint32_t weapon, bool aiming = false, bool shooting = false) {
  GunSample tick;
  tick.seconds = seconds;
  tick.weapon = weapon;
  tick.aiming = aiming || shooting;
  tick.shooting = shooting;
  tick.has_at = tick.aiming;
  tick.at[0] = tick.has_at ? 5.0f : 0.0f;
  return tick;
}

void OnlyFirearmsAreAimed() {
  for (const WeaponGroup kind : {WeaponGroup::Pistols, WeaponGroup::Revolvers, WeaponGroup::Smgs, WeaponGroup::AssaultRifles, WeaponGroup::Rifles,
                                 WeaponGroup::Snipers, WeaponGroup::Shotguns, WeaponGroup::MachineGuns, WeaponGroup::Heavy}) {
    CHECK(Fires(kind));
  }
  for (const WeaponGroup kind : {WeaponGroup::Melee, WeaponGroup::Thrown, WeaponGroup::Other}) CHECK(!Fires(kind));
}

// A hand that is up at the head with a phone in it, the rifle on the back, is no aim of the rifle; nor is it with the gun in the left
// hand. Fails while the weapon counts wherever it is.
void OnlyWhatIsInTheRightHandIsAimed() {
  CHECK(MayAim(WeaponGroup::Rifles, kAtTheRightHand) && MayAim(WeaponGroup::Pistols, kAtTheRightHand));
  CHECK(!MayAim(WeaponGroup::Rifles, kOnTheBack) && !MayAim(WeaponGroup::Rifles, kOnTheBody[0]) && !MayAim(WeaponGroup::Pistols, kAtTheLeftHand));
  CHECK(!MayAim(WeaponGroup::Thrown, kAtTheRightHand));
}

void TheAimGoesTheWayTheyFace() {
  const float feet[3] = {10, 2, 10};
  const AimLine ahead = AimLineOf(feet, 0);
  CHECK(Near(ahead.from[0], 10) && Near(ahead.from[2], 10 - kPastTheWeapon) && Near(ahead.from[1], 2 + kWeaponChestHeight));
  CHECK(Near(ahead.to[0], 10) && Near(ahead.to[2], 10 - kFollowedAim) && Near(ahead.to[1], 2 + kWeaponChestHeight));
  const AimLine left = AimLineOf(feet, 1.5707963f);
  CHECK(Near(left.to[0], 10 - kFollowedAim) && Near(left.to[2], 10));
}

void FromASeatTheAimGoesAlongTheArm() {
  const float chest[3] = {10, 2, 10}, out[3] = {10.6f, 2.2f, 10}, lap[3] = {10.1f, 1.7f, 9.9f};
  const AimLine side = AimLineFromSeat(chest, out, 0);
  CHECK(Near(side.from[0], 10 + kPastTheWeapon) && Near(side.to[0], 10 + kFollowedAim) && Near(side.to[1], 2) && Near(side.to[2], 10));
  const AimLine ahead = AimLineFromSeat(chest, lap, 0);
  CHECK(Near(ahead.to[0], 10) && Near(ahead.to[2], 10 - kFollowedAim));
}

GunSample InASeat(double seconds, uint32_t weapon, bool shooting = false) {
  GunSample tick = Tick(seconds, weapon, false, shooting);
  tick.aiming = false;
  tick.seat = true;
  return tick;
}

// Shots out of a vehicle are kept each with its weapon, and nothing else is: what is in the hand there the movement has, and
// before and after the ride it is what it was. Fails if they are lost, or if one drawn in the seat is held on foot.
void ShotsOutOfAVehicleHaveTheirWeapon() {
  constexpr uint32_t kMolotov = 0x517AB3F0u;
  std::vector<GunSample> ticks;
  for (int i = 0; i < 30; ++i) ticks.push_back(Tick(i / 30.0, kRifle, i >= 10 && i < 20));
  const std::vector<GunSample> on_foot = ticks;
  for (int i = 30; i < 60; ++i) ticks.push_back(InASeat(i / 30.0, 0));
  for (int i = 60; i < 90; ++i) ticks.push_back(InASeat(i / 30.0, kPistol, i == 70 || i == 80));
  for (int i = 90; i < 120; ++i) ticks.push_back(InASeat(i / 30.0, i < 100 ? kMolotov : 0, i == 105));
  for (int i = 120; i < 150; ++i) ticks.push_back(InASeat(i / 30.0, 0, i == 140));   // nothing it could be of
  const Gunplay gun = GunplayOf(ticks, 30, {});
  CHECK(gun.shots.size() == 3 && gun.aims.size() == 1 && gun.held.size() == 1 && gun.held[0].weapon == kRifle);
  if (gun.shots.size() != 3) return;
  CHECK(gun.shots[0].frame == 70 && gun.shots[0].weapon == kPistol && gun.shots[1].frame == 80 && gun.shots[1].weapon == kPistol);
  CHECK(gun.shots[2].frame == 105 && gun.shots[2].weapon == kMolotov && gun.shots[2].at[0] == 5);
  const Gunplay before = GunplayOf(on_foot, 30, {});
  CHECK(before.held.size() == 1 && before.aims.size() == 1 && before.aims[0].from == gun.aims[0].from && before.aims[0].until == gun.aims[0].until);
  // All of it in a seat: the shots, and nothing in the hand.
  const Gunplay ride = GunplayOf({ticks.begin() + 60, ticks.begin() + 90}, 30, {});
  CHECK(ride.shots.size() == 2 && ride.held.empty() && ride.aims.empty() && !ride.empty());
  CHECK(GunplayOf({ticks.begin() + 60, ticks.begin() + 70}, 30, {}).empty());
}

// Of somebody of the street only what tells of a weapon is kept, with the empty hand it was drawn from.
void SomebodyWithoutAWeaponHasOneTick() {
  std::vector<GunSample> kept;
  const auto see = [&](const GunSample& tick, bool every) {
    if (TellsOfAGun(kept, tick, every)) kept.push_back(tick);
  };
  for (int i = 0; i < 100; ++i) see(Tick(i / 30.0, i % 2 ? kUnarmedWeapon : 0), false);
  CHECK(kept.size() == 1);
  for (int i = 100; i < 130; ++i) see(Tick(i / 30.0, kPistol), false);
  CHECK(kept.size() == 31);
  for (int i = 130; i < 160; ++i) see(Tick(i / 30.0, kUnarmedWeapon), false);
  CHECK(kept.size() == 32);
  const Gunplay gun = GunplayOf(kept, 30, {});
  CHECK(gun.held.size() == 3 && gun.held[0].weapon == 0 && gun.held[1].frame == 100 && gun.held[1].weapon == kPistol && gun.held[2].frame == 130);
  // A lead's are all kept.
  kept.clear();
  for (int i = 0; i < 100; ++i) see(Tick(i / 30.0, 0), true);
  CHECK(kept.size() == 100);
}

// Far off in a vehicle somebody is read in every third tick, which one is told by the vehicle, and out of sight in every tenth. What is
// in their hand is looked at as often as in anybody's, or whenever they are read. Fails if a look falls into a tick they are not read
// in: for two of three the first look at them was the last, and a gun they drew later was in no film.
void WhoIsReadRarelyIsLookedAtAsWell() {
  constexpr uint64_t kTicks = 600;
  for (const uint64_t every : {uint64_t{1}, uint64_t{3}, uint64_t{10}}) {
    for (size_t i = 0; i < kHandLooks; ++i) {
      for (uint64_t turn = 0; turn < every; ++turn) {
        uint64_t reads = 0, looks = 0;
        for (uint64_t tick = 0; tick < kTicks; ++tick) {
          if ((tick + turn) % every != 0) continue;
          ++reads;
          looks += LooksAtTheHand(tick, i, every);
        }
        CHECK(looks == std::min(reads, kTicks / kHandLooks));
      }
    }
  }
}

void AHandThatSwingsUpIsNoAim() {
  std::vector<GunSample> ticks;
  for (int i = 0; i < 300; ++i) {
    const bool swings = i < 90 && i % 20 < 6;              // a run, the hand up for a fifth of a second each time
    const bool aims = i >= 120 && i < 150;                 // a second
    const bool shoots = i >= 200 && i < 203;               // up only for the shot
    ticks.push_back(Tick(i / 30.0, kPistol, swings || aims || shoots, i == 201));
  }
  DropShortAims(&ticks);
  const Gunplay gun = GunplayOf(ticks, 30, {});
  CHECK(gun.aims.size() == 2 && gun.shots.size() == 1);
  CHECK(gun.aims.size() == 2 && gun.aims[0].from == 120 && gun.aims[0].until == 149 && gun.aims[1].from == 200 && gun.aims[1].until == 202);
}

// A lead who was played for a while keeps the gun of that part, and has their own before and after it.
void ALeadPlayedForAWhileHasOneGunAllAlong() {
  std::vector<GunSample> played, followed;
  for (int i = 0; i < 300; ++i) {
    if (i >= 100 && i < 200) played.push_back(Tick(i / 30.0, kRifle, false, i == 150));
    if (i <= 100 || i >= 199) followed.push_back(Tick(i / 30.0 + 0.0005, kPistol, false, i == 50 || i == 100 || i == 250));
  }
  const std::vector<GunSample> all = JoinedGun(played, followed);
  CHECK(all.size() == 300);
  for (size_t i = 1; i < all.size(); ++i) CHECK(all[i].seconds > all[i - 1].seconds);
  const Gunplay gun = GunplayOf(all, 30, {});
  CHECK(gun.held.size() == 3 && gun.held[0].weapon == kPistol && gun.held[1].weapon == kRifle && gun.held[2].weapon == kPistol);
  CHECK(gun.shots.size() == 3 && gun.shots[0].frame == 50 && gun.shots[1].frame == 150 && gun.shots[2].frame == 250);
  CHECK(JoinedGun({}, followed).size() == followed.size() && JoinedGun(played, {}).size() == played.size());
}

// In the film: the other lead, whom nobody played, holds, aims and fires; the passer-by with nothing in the hand is as before.
void TheOtherLeadHasTheirGunInTheFilm() {
  Document doc(GameFilm());
  Recording recording;
  recording.seconds = 8;
  const auto person = [](int key, const char* kit, const char* name, bool with, float x) {
    OtherTrack track;
    track.key = key;
    track.kit = kit;
    track.name = name;
    track.with = with;
    for (int i = 0; i <= 8 * 30; ++i) {
      OtherSample one;
      one.body.seconds = i / 30.0;
      one.body.place = {x, 2, 200};
      track.samples.push_back(one);
    }
    return track;
  };
  OtherTrack jason = person(0, kJason, "Jason", true, 104), stranger = person(1, kStreet, "Passer-by", false, 108);
  recording.body_key = 4;
  for (const OtherSample& sample : jason.samples) {
    recording.body.push_back(sample.body);
    recording.body.back().place[0] = 100;
  }
  std::vector<GunSample> nobody_played;
  for (int i = 0; i <= 8 * 30; ++i) {
    const GunSample tick = Tick(i / 30.0, i >= 60 ? kRifle : kUnarmedWeapon, i >= 90 && i <= 120, i == 100);
    if (TellsOfAGun(nobody_played, tick, true)) nobody_played.push_back(tick);
  }
  jason.gun = JoinedGun({}, nobody_played);
  recording.others = {jason, stranger};
  const Recorded made = AddRecordedWalk(&doc, 0, kLucia, "Lucia", "", recording, MeasuredGaits());
  const int fps = doc.film().fps;
  int seen = 0;
  for (const Item& item : doc.shot().items) {
    if (item.name == "Jason") {
      ++seen;
      CHECK(item.id == made.Of(0) && item.gun.held.size() == 2 && item.gun.held[1].frame == 2 * fps && item.gun.held[1].weapon == kRifle);
      CHECK(item.gun.aims.size() == 1 && item.gun.aims[0].from == 3 * fps && item.gun.shots.size() == 1);
    } else if (item.name == "Passer-by" || item.name == "Lucia") {
      ++seen;
      CHECK(item.gun.empty());
    }
  }
  CHECK(seen == 3);
}

// Five armed people in cars and twenty on foot, all aiming, each looked at now and then and nobody shooting: of the first twelve on
// foot every tick is read, whoever sits before them in the list. Fails when those in the seats take five of the twelve places.
void WhoSitsTakesNoPlace() {
  constexpr size_t kMost = 12;
  for (const int sits : {0, 5, 12, 40}) {
    int read = 0, read_in_seats = 0;
    for (int tick = 0; tick < 60; ++tick) {
      ArmedInATick armed(kMost);
      for (int i = 0; i < sits; ++i) read_in_seats += armed.Reads(true, false, false, false) ? 1 : 0;
      for (int i = 0; i < 20; ++i) read += armed.Reads(false, false, false, false) ? 1 : 0;
    }
    CHECK(read == 12 * 60 && read_in_seats == 0);
  }
  // What counts for everybody: a look, a shot, and a lead, who takes no place either.
  ArmedInATick armed(1);
  CHECK(armed.Reads(false, true, false, false) && armed.Reads(true, false, true, false) && armed.Reads(true, false, false, true));
  CHECK(armed.Reads(false, false, false, false) && !armed.Reads(false, false, false, false));
  CHECK(armed.Reads(false, false, true, false) && armed.Reads(false, false, false, true));
  // Twenty guards with the rifle on the back, and somebody behind them in the list with the pistol in the hand: that one is read in
  // each tick. Fails while everybody with a weapon anywhere takes a place.
  ArmedInATick guards(1);
  for (int i = 0; i < 20; ++i) CHECK(!guards.Reads(false, false, false, false, false));
  CHECK(guards.Reads(false, false, true, false, false) && guards.Reads(false, false, false, true, false) && guards.Reads(false, false, false, false));
}

// Twenty who aim at once and twelve lines in a tick: each is followed at least every second tick, so the aim of the last of them
// begins and is at somebody as that of the first is. Fails when the lines are those of the first twelve.
void EverybodysLineHasItsTurn() {
  constexpr size_t kMost = 12, kAll = 20;
  std::vector<AimLineAsked> asked(kAll);
  std::vector<int> waits(kAll, 0);
  int longest = 0;
  for (int tick = 0; tick < 300; ++tick) {
    const std::vector<size_t> now = LinesToFollow(asked, kMost);
    CHECK(now.size() == kMost);
    std::vector<bool> served(kAll, false);
    for (const size_t i : now) {
      CHECK(i < kAll && !served[i]);
      served[i] = true;
      asked[i].last = tick / 60.0;
    }
    for (size_t i = 0; i < kAll; ++i) {
      waits[i] = served[i] ? 0 : waits[i] + 1;
      longest = std::max(longest, waits[i]);
    }
  }
  CHECK(longest == 1);
  // Fewer than there are lines for: all of them.
  asked.resize(5);
  CHECK(LinesToFollow(asked, kMost).size() == 5 && LinesToFollow({}, kMost).empty());
}

// Who shoots goes first, for the line of a shot cannot be asked later; and with more who keep shooting than there are lines, one who
// only aims still has theirs about once a second.
void AShotsLineGoesFirst() {
  constexpr size_t kMost = 3;
  std::vector<AimLineAsked> asked(8);
  for (size_t i = 0; i < asked.size(); ++i) asked[i].last = 9.9 - 0.02 * static_cast<double>(i);
  asked[1].shoots = asked[2].shoots = true;
  const std::vector<size_t> first = LinesToFollow(asked, kMost);
  CHECK(std::count(first.begin(), first.end(), size_t{1}) == 1 && std::count(first.begin(), first.end(), size_t{2}) == 1);
  CHECK(std::count(first.begin(), first.end(), size_t{7}) == 1);
  std::vector<AimLineAsked> loud(8);
  for (size_t i = 0; i < loud.size(); ++i) loud[i] = {0.0, i != 4};
  double last = 0, longest = 0;
  for (int tick = 1; tick < 600; ++tick) {
    const double now = tick / 60.0;
    for (const size_t i : LinesToFollow(loud, kMost)) {
      if (i == 4) longest = std::max(longest, now - last), last = now;
      loud[i].last = now;
    }
  }
  CHECK(last > 8 && longest < kShotsLineFirst + 0.1);
}

// Somebody at (0, 0, 0) who faces ahead with the weapon up, not played: the line meets the world far away, or the one of
// the number `target` five metres off.
GunSample Guessed(int i, int target = -1, bool shooting = false) {
  GunSample tick = Tick(i / 30.0, kRifle, true, shooting);
  tick.guessed = tick.has_from = true;
  tick.target = target;
  tick.at[0] = 0;
  tick.at[1] = kWeaponChestHeight;
  tick.at[2] = target >= 0 ? -5.0f : -kFollowedAim;
  return tick;
}

void OneWhoCrossesTheLineIsNoTarget() {
  // Six seconds straight ahead, somebody on the line for three ticks of it, as it begins, within it or as it ends.
  for (const int crosses : {0, 20, 177}) {
    std::vector<GunSample> ticks;
    for (int i = 0; i < 180; ++i) ticks.push_back(Guessed(i, i >= crosses && i < crosses + 3 ? 0 : -1, i == 100));
    const Gunplay gun = GunplayOf(ticks, 30, {7});
    CHECK(gun.aims.size() == 1 && gun.aims[0].from == 0 && gun.aims[0].until == 179);
    CHECK(gun.aims.size() == 1 && gun.aims[0].target == 0 && Near(gun.aims[0].at[2], -kFollowedAim));
    CHECK(gun.shots.size() == 1 && gun.shots[0].target == 0 && Near(gun.shots[0].at[2], -kFollowedAim));
    // The same aim of one who was played is at that person, as the game says.
    for (GunSample& tick : ticks) tick.guessed = false;
    const Gunplay read = GunplayOf(ticks, 30, {7});
    CHECK(read.aims.size() == 1 && read.aims[0].target == 7);
  }
  // In a slow turn somebody is met once: every stretch of it is at a place.
  std::vector<GunSample> turning;
  for (int i = 0; i < 180; ++i) {
    turning.push_back(Guessed(i, i == 40 ? 0 : -1));
    const AimLine line = AimLineOf(turning.back().from, static_cast<float>(i) / 180.0f * 1.57f);
    for (int k = 0; k < 3; ++k) turning.back().at[k] = line.to[k];
  }
  const Gunplay turned = GunplayOf(turning, 30, {7});
  CHECK(turned.aims.size() > 2);
  for (const GunAim& aim : turned.aims) CHECK(aim.target == 0);
}

void WhoIsOnTheLineMostOfTheTimeIsTheTarget() {
  const auto met = [](int ticks_on_them, bool two) {
    std::vector<GunSample> ticks;
    for (int i = 0; i < 90; ++i) ticks.push_back(Guessed(i, i < ticks_on_them ? (two ? i % 2 : 0) : -1));
    const Gunplay gun = GunplayOf(ticks, 30, {7, 8});
    return gun.aims.size() == 1 ? gun.aims[0].target : -1;
  };
  CHECK(met(60, false) == 7 && met(46, false) == 7);
  CHECK(met(45, false) == 0 && met(30, false) == 0);
  CHECK(met(90, true) == 0);   // two, each half of it
  // Somebody the film has not is nobody.
  std::vector<GunSample> ticks;
  for (int i = 0; i < 90; ++i) ticks.push_back(Guessed(i, i < 10 ? 0 : 1));
  const Gunplay gun = GunplayOf(ticks, 30, {7, 0});
  CHECK(gun.aims.size() == 1 && gun.aims[0].target == 0);
}

// Played for a part of one long aim: that part is at whom the game said, the rest is judged by itself.
void AnAimPlayedInPartIsTwo() {
  std::vector<GunSample> ticks;
  for (int i = 0; i < 180; ++i) {
    ticks.push_back(Guessed(i, i >= 55 && i < 63 ? 0 : -1));
    ticks.back().guessed = i >= 60;
  }
  const Gunplay gun = GunplayOf(ticks, 30, {7});
  CHECK(gun.aims.size() == 2);
  CHECK(gun.aims.size() == 2 && gun.aims[0].from == 0 && gun.aims[0].until == 59 && gun.aims[0].target == 7);
  CHECK(gun.aims.size() == 2 && gun.aims[1].from == 60 && gun.aims[1].until == 179 && gun.aims[1].target == 0 && AimGoesOn(gun, 0, 1));
}

// Jason stands beside the person with his weapon up from second 1 to 3, the passer-by on the line for the ticks `met` of
// it; he fires at the tick `shot` (-1: never). The passer-by dies at second 6: who is said to have killed them.
struct Death {
  bool by_jason = false;
  bool by_nobody = false;
};
Death WhoKilled(int met_from, int met_until, int shot, bool played) {
  Document doc(GameFilm());
  Recording recording;
  recording.seconds = 8;
  const auto person = [](int key, const char* kit, const char* name, bool with, float x) {
    OtherTrack track;
    track.key = key;
    track.kit = kit;
    track.name = name;
    track.with = with;
    for (int i = 0; i <= 8 * 30; ++i) {
      OtherSample one;
      one.body.seconds = i / 30.0;
      one.body.place = {x, 2, 200};
      track.samples.push_back(one);
    }
    return track;
  };
  OtherTrack jason = person(0, kJason, "Jason", true, 104), stranger = person(1, kStreet, "Passer-by", false, 108);
  recording.body_key = 4;
  for (const OtherSample& sample : jason.samples) {
    recording.body.push_back(sample.body);
    recording.body.back().place[0] = 100;
  }
  for (int i = 0; i <= 8 * 30; ++i) {
    GunSample tick = Tick(i / 30.0, kRifle, i >= 30 && i <= 90, i == shot);
    if (i >= met_from && i < met_until) tick.target = 1;
    tick.guessed = !played;
    jason.gun.push_back(tick);
  }
  stranger.died = 6;
  recording.others = {jason, stranger};
  const Recorded made = AddRecordedWalk(&doc, 0, kLucia, "Lucia", "", recording, MeasuredGaits());
  Death death;
  for (const Item& item : doc.shot().items) {
    if (item.id != made.Of(1)) continue;
    CHECK(item.dies_at == 6 * doc.film().fps);
    death.by_jason = item.killed_by == made.Of(0);
    death.by_nobody = item.killed_by == 0;
  }
  return death;
}

void AnAimAloneKillsNobody() {
  CHECK(WhoKilled(40, 42, -1, false).by_nobody);    // crossed the line
  CHECK(WhoKilled(30, 91, -1, false).by_nobody);    // on it all along, and never shot at
  CHECK(WhoKilled(40, 42, 60, false).by_nobody);    // the shot went by them
  CHECK(WhoKilled(200, 202, 201, false).by_nobody);   // shot at when they were dead
  CHECK(WhoKilled(40, 42, 41, false).by_nobody);    // shot at long before
  CHECK(WhoKilled(170, 172, 171, false).by_jason);  // shot at
  CHECK(WhoKilled(40, 42, -1, true).by_nobody);     // nor does the aim of one who is played
  CHECK(WhoKilled(170, 180, 175, true).by_jason);
}

}  // namespace

int main() {
  OnlyFirearmsAreAimed();
  OnlyWhatIsInTheRightHandIsAimed();
  TheAimGoesTheWayTheyFace();
  FromASeatTheAimGoesAlongTheArm();
  ShotsOutOfAVehicleHaveTheirWeapon();
  SomebodyWithoutAWeaponHasOneTick();
  WhoIsReadRarelyIsLookedAtAsWell();
  AHandThatSwingsUpIsNoAim();
  ALeadPlayedForAWhileHasOneGunAllAlong();
  TheOtherLeadHasTheirGunInTheFilm();
  WhoSitsTakesNoPlace();
  EverybodysLineHasItsTurn();
  AShotsLineGoesFirst();
  OneWhoCrossesTheLineIsNoTarget();
  WhoIsOnTheLineMostOfTheTimeIsTheTarget();
  AnAimPlayedInPartIsTwo();
  AnAimAloneKillsNobody();
  return test::Finish("followed_gun_tests");
}
