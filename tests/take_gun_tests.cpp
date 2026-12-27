#include <string>
#include <vector>

#include "check.h"
#include "core/actor_copy.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/gunplay.h"
#include "core/take_gun.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr uint32_t kPistol = 0x5875B5DCu;
constexpr uint32_t kRifle = 0x77080F3Eu;
constexpr int kFps = 60;

// A take of `seconds` in which the person went a metre a second along x.
Walk ATake(const char* name, int start, float seconds) {
  Walk walk;
  walk.start = start;
  walk.name = name;
  BodyKey first, last;
  last.seconds = seconds;
  last.place = {seconds, 0, 0};
  walk.take = {first, last};
  return walk;
}

Item AnActor() {
  Item actor;
  actor.id = 5;
  actor.kind = ItemKind::Actor;
  actor.name = "Extra";
  actor.marked = true;
  return actor;
}

// The samples of a take of 4 s: the pistol drawn 1 s in, an aim at the person 3 from 2 s to 3 s with a shot at 2.5 s, and a
// shot at a wall at 3.5 s.
std::vector<GunSample> Samples() {
  std::vector<GunSample> out;
  for (int i = 0; i <= 120; ++i) {
    GunSample sample;
    sample.seconds = i / 30.0;
    sample.weapon = i < 30 ? kUnarmedWeapon : kPistol;
    sample.aiming = i >= 60 && i <= 90;
    sample.shooting = i == 75 || i == 105;
    if (sample.aiming) sample.target = 3;
    if (sample.aiming || sample.shooting) {
      sample.has_at = true;
      sample.at[0] = 9;
      sample.at[2] = -4;
    }
    out.push_back(sample);
  }
  return out;
}

Gunplay Taken() { return GunplayOf(Samples(), kFps, {0, 0, 0, 7}); }

uint32_t Holds(const Gunplay& gun, int frame) { return HeldAt(gun, frame, nullptr); }

std::vector<int> ShotFrames(const Gunplay& gun) {
  std::vector<int> out;
  for (const GunShot& shot : gun.shots) out.push_back(shot.frame);
  return out;
}

// Each weapon another than the one before, the aims apart, all of it in order.
bool InOrder(const Gunplay& gun) {
  for (size_t i = 1; i < gun.held.size(); ++i) {
    if (gun.held[i].frame <= gun.held[i - 1].frame || gun.held[i].weapon == gun.held[i - 1].weapon) return false;
  }
  for (size_t i = 0; i < gun.aims.size(); ++i) {
    if (gun.aims[i].until < gun.aims[i].from || (i > 0 && gun.aims[i].from <= gun.aims[i - 1].until)) return false;
  }
  for (size_t i = 1; i < gun.shots.size(); ++i) {
    if (gun.shots[i].frame < gun.shots[i - 1].frame) return false;
  }
  return true;
}

void ATakeBringsItsGun() {
  Item actor = AnActor();
  CHECK(PlaceTake(&actor, ATake("Take 1", 100, 4), Taken(), kFps, MeasuredGaits()) == 0);
  const Gunplay& gun = actor.gun;
  CHECK(actor.walks.size() == 1 && actor.walks[0].start == 100);
  CHECK(Holds(gun, 50) == 0 && Holds(gun, 100) == 0 && Holds(gun, 159) == 0 && Holds(gun, 160) == kPistol && Holds(gun, 339) == kPistol);
  CHECK(Holds(gun, 500) == kPistol);
  CHECK(gun.aims.size() == 2 && gun.aims[0].from == 220 && gun.aims[0].until == 280 && gun.aims[0].target == 7);
  CHECK(ShotFrames(gun) == (std::vector<int>{250, 310}));
  CHECK(gun.shots.size() == 2 && gun.shots[0].target == 7 && gun.shots[1].target == 0 && gun.shots[1].at[0] == 9 && gun.shots[1].at[2] == -4);
  CHECK(InOrder(gun));
  // Saved and opened again it is the same.
  Film film = GameFilm();
  film.shots.front().items.push_back(actor);
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &read, &error));
  const Gunplay& back = read.shots.front().items.back().gun;
  CHECK(back.held.size() == gun.held.size() && back.aims.size() == gun.aims.size() && ShotFrames(back) == ShotFrames(gun));
}

void ItsWeaponIsInTheHandBeforeATakeThatBeginsWithIt() {
  Gunplay taken;
  taken.held = {{0, kPistol}};
  // An actor that only stands until then.
  Item stands = AnActor();
  PlaceTake(&stands, ATake("Take 1", 100, 4), taken, kFps, MeasuredGaits());
  CHECK(Holds(stands.gun, 0) == kPistol && Holds(stands.gun, 100) == kPistol && Holds(stands.gun, 600) == kPistol);
  // One with an earlier take without a weapon keeps its hands empty in that.
  Item walked = AnActor();
  PlaceTake(&walked, ATake("Take 1", 0, 1), {}, kFps, MeasuredGaits());
  CHECK(walked.gun.empty());
  PlaceTake(&walked, ATake("Take 2", 100, 4), taken, kFps, MeasuredGaits());
  CHECK(Holds(walked.gun, 0) == 0 && Holds(walked.gun, 99) == 0 && Holds(walked.gun, 100) == kPistol);
  // One that was given a weapon has that one outside the take.
  Item given = AnActor();
  given.weapon = "Weapons/rifle/Wortham W-14/0x77080f3e";
  PlaceTake(&given, ATake("Take 1", 100, 4), taken, kFps, MeasuredGaits());
  CHECK(Holds(given.gun, 0) == kRifle && Holds(given.gun, 100) == kPistol && Holds(given.gun, 339) == kPistol && Holds(given.gun, 340) == kRifle);
  // And all along when the person had nothing in the hand.
  Item empty_handed = AnActor();
  empty_handed.weapon = given.weapon;
  PlaceTake(&empty_handed, ATake("Take 1", 100, 4), {}, kFps, MeasuredGaits());
  CHECK(empty_handed.gun.empty());
}

void AGunIsReplacedInTheStretchAlone() {
  Gunplay gun;
  gun.held = {{0, kRifle}, {200, 0}, {300, kRifle}, {500, 0}};
  gun.aims = {{10, 20, 0, {1, 1, 1}}, {90, 150, 4, {}}, {200, 210, 4, {}}, {330, 400, 4, {}}, {600, 610, 4, {}}};
  gun.shots = {{99, 4, {}}, {100, 4, {}}, {339, 4, {}}, {340, 4, {}}, {605, 4, {}}};
  Gunplay placed = gun;
  PlaceGun(&placed, Taken(), 100, 240);
  CHECK(InOrder(placed));
  CHECK(Holds(placed, 99) == kRifle && Holds(placed, 100) == 0 && Holds(placed, 160) == kPistol && Holds(placed, 339) == kPistol);
  CHECK(Holds(placed, 340) == kRifle && Holds(placed, 499) == kRifle && Holds(placed, 500) == 0);
  CHECK(ShotFrames(placed) == (std::vector<int>{99, 250, 310, 340, 605}));
  CHECK(placed.aims.size() == 6);
  CHECK(placed.aims.size() == 6 && placed.aims[1].from == 90 && placed.aims[1].until == 99 && placed.aims[2].from == 220 && placed.aims[2].target == 7);
  CHECK(placed.aims.size() == 6 && placed.aims[4].from == 340 && placed.aims[4].until == 400 && placed.aims[5].from == 600);
  // One aim over the whole of it is kept on both sides.
  Gunplay long_aim;
  long_aim.held = {{0, kRifle}};
  long_aim.aims = {{50, 400, 4, {}}};
  PlaceGun(&long_aim, {}, 100, 240);
  CHECK(long_aim.aims.size() == 2 && long_aim.aims[0].until == 99 && long_aim.aims[1].from == 340 && long_aim.aims[1].until == 400);
  CHECK(Holds(long_aim, 99) == kRifle && Holds(long_aim, 100) == 0 && Holds(long_aim, 339) == 0 && Holds(long_aim, 340) == kRifle);
  // What was taken in the very last frame stays inside the stretch.
  Gunplay last;
  last.held = {{0, kPistol}};
  last.shots = {{240, 7, {}}};
  Gunplay ends;
  PlaceGun(&ends, last, 100, 240);
  CHECK(ShotFrames(ends) == std::vector<int>{339});
}

void AGunGoesWithItsTakes() {
  // A take put before another pushes it along, and what the actor did in that one with it.
  Item actor = AnActor();
  PlaceTake(&actor, ATake("Take 1", 100, 4), Taken(), kFps, MeasuredGaits());
  Gunplay first;
  first.held = {{0, kRifle}};
  first.shots = {{30, 0, {1, 2, 3}}};
  CHECK(PlaceTake(&actor, ATake("Take 2", 0, 3), first, kFps, MeasuredGaits()) == 0);
  CHECK(actor.walks.size() == 2 && actor.walks[1].start == 180);
  CHECK(ShotFrames(actor.gun) == (std::vector<int>{30, 330, 390}) && InOrder(actor.gun));
  CHECK(Holds(actor.gun, 0) == kRifle && Holds(actor.gun, 179) == kRifle && Holds(actor.gun, 200) == 0 && Holds(actor.gun, 240) == kPistol);
  // A take that found the place taken begins later, and so does its gun.
  Item later = AnActor();
  PlaceTake(&later, ATake("Take 1", 0, 4), {}, kFps, MeasuredGaits());
  PlaceTake(&later, ATake("Take 2", 100, 4), Taken(), kFps, MeasuredGaits());
  CHECK(later.walks.size() == 2 && later.walks[1].start == 240 && ShotFrames(later.gun) == (std::vector<int>{390, 450}));
  // Moved on the timeline, step by step and past the other one.
  std::vector<Walk> was = actor.walks;
  std::vector<Walk> now = was;
  now[1].start = 200;
  CarryGun(&actor.gun, was, now, kFps);
  CHECK(ShotFrames(actor.gun) == (std::vector<int>{30, 350, 410}) && Holds(actor.gun, 259) == 0 && Holds(actor.gun, 260) == kPistol);
  std::vector<Walk> swapped = {now[1], now[0]};
  swapped[0].start = 0;
  swapped[1].start = 240;
  CarryGun(&actor.gun, now, swapped, kFps);
  CHECK(ShotFrames(actor.gun) == (std::vector<int>{150, 210, 270}) && InOrder(actor.gun));
  CHECK(Holds(actor.gun, 0) == 0 && Holds(actor.gun, 60) == kPistol && Holds(actor.gun, 239) == kPistol && Holds(actor.gun, 240) == kRifle);
  // Nothing moved, nothing changed; and a walk drawn beside the takes moves none of it.
  std::vector<Walk> drawn = swapped;
  Walk way;
  way.start = 500;
  way.points = {{3, 0, 0}};
  drawn.push_back(way);
  CarryGun(&actor.gun, swapped, drawn, kFps);
  CHECK(ShotFrames(actor.gun) == (std::vector<int>{150, 210, 270}));
  // Removed, its aims and shots go, and the other's stay.
  CarryGun(&actor.gun, drawn, {drawn[1], drawn[2]}, kFps);
  CHECK(ShotFrames(actor.gun) == std::vector<int>{270} && actor.gun.aims.empty() && Holds(actor.gun, 300) == kRifle);
  CarryGun(&actor.gun, {drawn[1], drawn[2]}, {}, kFps);
  CHECK(actor.gun.aims.empty() && actor.gun.shots.empty() && Holds(actor.gun, 300) == 0);
}

void AGunGoesWithAllTheActorDoes() {
  Item actor = AnActor();
  PlaceTake(&actor, ATake("Take 1", 100, 4), Taken(), kFps, MeasuredGaits());
  std::vector<Walk> was = actor.walks;
  CHECK(ShiftPerformances(&actor, 50) == 50);
  CarryGun(&actor.gun, was, actor.walks, kFps);
  CHECK(actor.walks[0].start == 150 && ShotFrames(actor.gun) == (std::vector<int>{300, 360}) && Holds(actor.gun, 210) == kPistol && Holds(actor.gun, 209) == 0);
  was = actor.walks;
  CHECK(ShiftPerformances(&actor, -1000) == -150);
  CarryGun(&actor.gun, was, actor.walks, kFps);
  CHECK(actor.walks[0].start == 0 && ShotFrames(actor.gun) == (std::vector<int>{150, 210}) && Holds(actor.gun, 60) == kPistol && Holds(actor.gun, 59) == 0);
}

}  // namespace

int main() {
  ATakeBringsItsGun();
  ItsWeaponIsInTheHandBeforeATakeThatBeginsWithIt();
  AGunIsReplacedInTheStretchAlone();
  AGunGoesWithItsTakes();
  AGunGoesWithAllTheActorDoes();
  return test::Finish("take_gun_tests");
}
