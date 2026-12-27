// The gun of the people a recording follows (core/followed_gun.h): the other lead beside the person, and who else is armed.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/followed_gun.h"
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

void TheAimGoesTheWayTheyFace() {
  const float feet[3] = {10, 2, 10};
  const AimLine ahead = AimLineOf(feet, 0);
  CHECK(Near(ahead.from[0], 10) && Near(ahead.from[2], 10 - kPastTheWeapon) && Near(ahead.from[1], 2 + kWeaponChestHeight));
  CHECK(Near(ahead.to[0], 10) && Near(ahead.to[2], 10 - kFollowedAim) && Near(ahead.to[1], 2 + kWeaponChestHeight));
  const AimLine left = AimLineOf(feet, 1.5707963f);
  CHECK(Near(left.to[0], 10 - kFollowedAim) && Near(left.to[2], 10));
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

}  // namespace

int main() {
  OnlyFirearmsAreAimed();
  TheAimGoesTheWayTheyFace();
  SomebodyWithoutAWeaponHasOneTick();
  AHandThatSwingsUpIsNoAim();
  ALeadPlayedForAWhileHasOneGunAllAlong();
  TheOtherLeadHasTheirGunInTheFilm();
  return test::Finish("followed_gun_tests");
}
