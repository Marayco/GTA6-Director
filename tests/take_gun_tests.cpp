#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/actor_copy.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/gun_place.h"
#include "core/gunplay.h"
#include "core/recording.h"
#include "core/take_gun.h"
#include "core/trim.h"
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

// Each weapon another than the one before, or elsewhere on them, the aims apart, all of it in order.
bool InOrder(const Gunplay& gun) {
  for (size_t i = 1; i < gun.held.size(); ++i) {
    if (gun.held[i].frame <= gun.held[i - 1].frame) return false;
    if (gun.held[i].weapon == gun.held[i - 1].weapon && gun.held[i].place == gun.held[i - 1].place) return false;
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

// Which weapons were picked up stays with the gun: saved, moved, cut, and with a take of another. Fails when it is lost.
void WhatWasPickedUpIsKept() {
  Gunplay taken = Taken();
  taken.picked_up = {kPistol};
  Item actor = AnActor();
  actor.gun.held = {{0, kRifle}};
  actor.gun.picked_up = {kRifle};
  PlaceTake(&actor, ATake("Take 1", 100, 4), taken, kFps, MeasuredGaits());
  CHECK((actor.gun.picked_up == std::vector<uint32_t>{kRifle, kPistol}));
  PlaceTake(&actor, ATake("Take 2", 400, 4), taken, kFps, MeasuredGaits());
  CHECK((actor.gun.picked_up == std::vector<uint32_t>{kRifle, kPistol}));
  Film film = GameFilm();
  film.shots.front().items.push_back(actor);
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &read, &error) && read.shots.front().items.back().gun.picked_up == actor.gun.picked_up);
  const std::vector<Walk> was = actor.walks;
  CHECK(ShiftWithGun(&actor, 30, kFps) == 30 && actor.gun.picked_up.size() == 2);
  TrimGun(&actor, was, 50, 300, kFps);
  CHECK(actor.gun.picked_up.size() == 2);
  // A film that has none does not speak of it.
  film.shots.front().items.back().gun.picked_up.clear();
  CHECK(FilmToText(film).find("picked_up") == std::string::npos);
}

// So does the setup of a weapon with a suppressor (core/gun_setups.h), the later take's where both have one. Fails when it is lost.
void ItsSuppressorIsKept() {
  Gunplay taken = Taken();
  taken.setups = {{kPistol, 0xF54DC2EAu}};
  Item actor = AnActor();
  actor.gun.held = {{0, kRifle}};
  actor.gun.setups = {{kRifle, 5}, {kPistol, 6}};
  const auto has = [](const Gunplay& gun) { return gun.setups.size() == 2 && SetupOf(gun, kRifle) == 5 && SetupOf(gun, kPistol) == 0xF54DC2EAu; };
  PlaceTake(&actor, ATake("Take 1", 100, 4), taken, kFps, MeasuredGaits());
  CHECK(has(actor.gun));
  Film film = GameFilm();
  film.shots.front().items.push_back(actor);
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &read, &error) && has(read.shots.front().items.back().gun));
  const std::vector<Walk> was = actor.walks;
  CHECK(ShiftWithGun(&actor, 30, kFps) == 30 && has(actor.gun));
  TrimGun(&actor, was, 50, 300, kFps);
  CHECK(has(actor.gun));
  film.shots.front().items.back().gun.setups.clear();
  CHECK(FilmToText(film).find("setups") == std::string::npos);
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
  const auto with = [](const Gunplay& has, const Gunplay& taken) {
    Item actor = AnActor();
    actor.gun = has;
    PlaceTake(&actor, ATake("Take 1", 100, 4), taken, kFps, MeasuredGaits());
    return actor.gun;
  };
  const Gunplay placed = with(gun, Taken());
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
  long_aim = with(long_aim, {});
  CHECK(long_aim.aims.size() == 2 && long_aim.aims[0].until == 99 && long_aim.aims[1].from == 340 && long_aim.aims[1].until == 400);
  CHECK(Holds(long_aim, 99) == kRifle && Holds(long_aim, 100) == 0 && Holds(long_aim, 339) == 0 && Holds(long_aim, 340) == kRifle);
  // What was taken in the very last frame stays inside the stretch.
  Gunplay last;
  last.held = {{0, kPistol}};
  last.shots = {{240, 7, {}}};
  CHECK(ShotFrames(with({}, last)) == std::vector<int>{339});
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

constexpr char kGivenRifle[] = "Weapons/rifle/Wortham W-14/0x77080f3e";

bool HeldIs(const Gunplay& gun, const std::vector<std::pair<int, uint32_t>>& held) {
  if (gun.held.size() != held.size()) return false;
  for (size_t i = 0; i < held.size(); ++i) {
    if (gun.held[i].frame != held[i].first || gun.held[i].weapon != held[i].second) return false;
  }
  return true;
}

bool SameGun(const Gunplay& a, const Gunplay& b) {
  if (a.held.size() != b.held.size() || a.aims.size() != b.aims.size() || ShotFrames(a) != ShotFrames(b)) return false;
  for (size_t i = 0; i < a.held.size(); ++i) {
    if (a.held[i].frame != b.held[i].frame || a.held[i].weapon != b.held[i].weapon || a.held[i].place != b.held[i].place) return false;
  }
  for (size_t i = 0; i < a.aims.size(); ++i) {
    if (a.aims[i].from != b.aims[i].from || a.aims[i].until != b.aims[i].until || a.aims[i].target != b.aims[i].target) return false;
  }
  return true;
}

// The walks of an actor become `now`, settled, as a drag of the timeline does it.
void SetWalks(Item* actor, std::vector<Walk> now) {
  SettleWalks(&now, MarkOf(*actor), MarkHeading(*actor), kFps, MeasuredGaits());
  CarryGun(&actor->gun, actor->walks, now, kFps, actor);
  actor->walks = std::move(now);
}
void MoveWalk(Item* actor, size_t index, int start) {
  std::vector<Walk> now = actor->walks;
  now[index].start = start;
  SetWalks(actor, std::move(now));
}

// A weapon held all along, aimed and fired once.
Gunplay Holding(uint32_t weapon) {
  Gunplay gun;
  gun.held = {{0, weapon}};
  gun.aims = {{10, 20, 0, {1, 1, 1}}};
  gun.shots = {{15, 0, {1, 1, 1}}};
  return gun;
}

void TheGivenWeaponCountsAgainWithoutTakes() {
  for (const char* given : {"", kGivenRifle}) {
    Item actor = AnActor();
    actor.weapon = given;
    PlaceTake(&actor, ATake("Take 1", 100, 4), Taken(), kFps, MeasuredGaits());
    CHECK(!actor.gun.empty());
    SetWalks(&actor, {});
    CHECK(actor.gun.empty());
    // Two of them, removed one after the other, once they were moved.
    PlaceTake(&actor, ATake("Take 1", 100, 4), Taken(), kFps, MeasuredGaits());
    PlaceTake(&actor, ATake("Take 2", 500, 2), Holding(kRifle), kFps, MeasuredGaits());
    MoveWalk(&actor, 0, 180);
    SetWalks(&actor, {actor.walks[1]});
    CHECK(ShotFrames(actor.gun) == std::vector<int>{515} && Holds(actor.gun, 510) == kRifle);
    SetWalks(&actor, {});
    CHECK(actor.gun.empty());
  }
}

void ADragPastAnotherTakeKeepsTheHandBetween() {
  Item actor = AnActor();
  actor.weapon = kGivenRifle;
  PlaceTake(&actor, ATake("Take 1", 100, 4), Holding(kPistol), kFps, MeasuredGaits());
  PlaceTake(&actor, ATake("Take 2", 500, 2), Holding(kPistol), kFps, MeasuredGaits());
  const std::vector<std::pair<int, uint32_t>> apart = {{0, kRifle}, {100, kPistol}, {340, kRifle}, {500, kPistol}, {620, kRifle}};
  CHECK(HeldIs(actor.gun, apart));
  const Gunplay before = actor.gun;
  for (int start = 499; start >= 340; --start) MoveWalk(&actor, 1, start);
  CHECK(HeldIs(actor.gun, {{0, kRifle}, {100, kPistol}, {460, kRifle}}));
  for (int start = 341; start <= 500; ++start) MoveWalk(&actor, 1, start);
  CHECK(HeldIs(actor.gun, apart) && SameGun(actor.gun, before));
  // The first one to the film's start and against the other, and back.
  for (int start = 99; start >= 0; --start) MoveWalk(&actor, 0, start);
  for (int start = 1; start <= 260; ++start) MoveWalk(&actor, 0, start);
  for (int start = 259; start >= 100; --start) MoveWalk(&actor, 0, start);
  CHECK(SameGun(actor.gun, before));
}

// Takes moved about at random, one at a time, pushing each other along: each keeps its own gun, the hand has the given weapon
// between them, and back in their places all is as it was.
void RandomMovesLoseNothing() {
  std::mt19937 random(7);
  const auto up_to = [&random](int most) { return static_cast<int>(random() % static_cast<unsigned>(most + 1)); };
  int lost = 0, wrong = 0, mixed = 0;
  for (int round = 0; round < 300; ++round) {
    Item actor = AnActor();
    const int gives = round % 3;   // nothing, the rifle, empty hands
    if (gives == 1) actor.weapon = kGivenRifle;
    if (gives == 2) actor.weapon = "none";
    const int count = 1 + up_to(3);
    int at = up_to(60);
    for (int i = 0; i < count; ++i) {
      const std::string name = "Take " + std::to_string(i + 1);
      const Gunplay gun = i == 0 || up_to(3) > 0 ? (up_to(1) ? Taken() : Holding(up_to(1) ? kPistol : kRifle)) : Gunplay{};
      const int index = PlaceTake(&actor, ATake(name.c_str(), at, 4), gun, kFps, MeasuredGaits());
      at = actor.walks[static_cast<size_t>(index)].start + 240 + (up_to(2) ? up_to(200) : 0);
    }
    const std::vector<Walk> walks = actor.walks;
    const Gunplay before = actor.gun;
    std::vector<std::vector<uint32_t>> hands;
    for (const Walk& walk : walks) {
      hands.emplace_back();
      for (int frame = 0; frame < 240; frame += 20) hands.back().push_back(Holds(before, walk.start + frame));
    }
    for (int step = 0; step < 60; ++step) {
      const size_t index = static_cast<size_t>(up_to(count - 1));
      MoveWalk(&actor, index, std::max(0, actor.walks[index].start + (up_to(3) ? up_to(80) - 40 : up_to(1200) - 600)));
      mixed += InOrder(actor.gun) && actor.gun.shots.size() == before.shots.size() && actor.gun.aims.size() == before.aims.size() ? 0 : 1;
      std::vector<bool> taken(4000, false);
      for (const Walk& walk : actor.walks) {
        const size_t which = static_cast<size_t>(std::atoi(walk.name.c_str() + 5) - 1);
        for (int frame = 0; frame < 240; frame += 20) wrong += Holds(actor.gun, walk.start + frame) == hands[which][static_cast<size_t>(frame / 20)] ? 0 : 1;
        for (int frame = walk.start; frame < walk.start + 240 && frame < 4000; ++frame) taken[static_cast<size_t>(frame)] = true;
      }
      for (int frame = 0; gives != 0 && frame < 4000; frame += 7) {
        if (!taken[static_cast<size_t>(frame)] && Holds(actor.gun, frame) != (gives == 1 ? kRifle : 0)) ++wrong;
      }
    }
    SetWalks(&actor, walks);
    lost += SameGun(actor.gun, before) ? 0 : 1;
  }
  CHECK(mixed == 0);
  CHECK(wrong == 0);
  CHECK(lost == 0);
}

void AChosenWeaponIsHeldOutsideTheTakes() {
  Item actor = AnActor();
  PlaceTake(&actor, ATake("Take 1", 100, 4), Holding(kPistol), kFps, MeasuredGaits());
  PlaceTake(&actor, ATake("Take 2", 500, 2), Holding(kPistol), kFps, MeasuredGaits());
  CHECK(HeldIs(actor.gun, {{0, kPistol}}));
  const Gunplay left = actor.gun;
  GiveWeapon(&actor, kGivenRifle, kFps);
  CHECK(actor.weapon == kGivenRifle);
  CHECK(HeldIs(actor.gun, {{0, kRifle}, {100, kPistol}, {340, kRifle}, {500, kPistol}, {620, kRifle}}));
  CHECK(ShotFrames(actor.gun) == (std::vector<int>{115, 515}) && actor.gun.aims.size() == 2);
  GiveWeapon(&actor, "none", kFps);
  CHECK(HeldIs(actor.gun, {{0, 0}, {100, kPistol}, {340, 0}, {500, kPistol}, {620, 0}}));
  GiveWeapon(&actor, "", kFps);
  CHECK(SameGun(actor.gun, left));
  // With no take, and with no gun, the weapon alone says it; shots of no take are fired with it.
  Item alone = AnActor();
  GiveWeapon(&alone, kGivenRifle, kFps);
  CHECK(alone.weapon == kGivenRifle && alone.gun.empty());
  alone.gun.held = {{0, 0}, {50, kPistol}};
  GiveWeapon(&alone, kGivenRifle, kFps);
  CHECK(alone.gun.empty());
  alone.gun = Holding(kPistol);
  GiveWeapon(&alone, kGivenRifle, kFps);
  CHECK(HeldIs(alone.gun, {{0, kRifle}}) && ShotFrames(alone.gun) == std::vector<int>{15});
}

void WhatAGunSaysOutsideTheTakesStays() {
  // A change between two takes stays at its frame, and one at a take's end goes with it.
  Item actor = AnActor();
  actor.walks = {ATake("Take 1", 100, 4), ATake("Take 2", 700, 2)};
  actor.gun.held = {{0, kPistol}, {340, kRifle}, {500, 0}, {700, kPistol}};
  actor.gun.aims = {{600, 610, 0, {1, 1, 1}}};
  actor.gun.shots = {{650, 0, {1, 1, 1}}};
  MoveWalk(&actor, 0, 120);
  CHECK(HeldIs(actor.gun, {{0, kPistol}, {360, kRifle}, {500, 0}, {700, kPistol}}));
  MoveWalk(&actor, 1, 800);
  CHECK(HeldIs(actor.gun, {{0, kPistol}, {360, kRifle}, {500, 0}, {800, kPistol}}));
  CHECK(ShotFrames(actor.gun) == std::vector<int>{650} && actor.gun.aims.size() == 1 && actor.gun.aims[0].from == 600);
  // Shots of no take keep the weapon they are fired with.
  actor.gun.held = {{0, kPistol}, {360, kRifle}, {800, kPistol}};
  SetWalks(&actor, {});
  CHECK(HeldIs(actor.gun, {{0, kRifle}}) && ShotFrames(actor.gun) == std::vector<int>{650});
  // An aim of no take goes on after a take put over its middle, or its first half.
  Item aims = AnActor();
  aims.gun.held = {{0, kRifle}};
  aims.gun.aims = {{300, 400, 0, {1, 1, 1}}};
  PlaceTake(&aims, ATake("Take 1", 100, 4), Holding(kPistol), kFps, MeasuredGaits());
  MoveWalk(&aims, 0, 0);
  CHECK(InOrder(aims.gun) && aims.gun.aims.size() == 2 && aims.gun.aims[1].from == 340 && aims.gun.aims[1].until == 400);
  CHECK(Holds(aims.gun, 239) == kPistol && Holds(aims.gun, 240) == kRifle);
}

void ADrawnWalkPushesTheGunAlong() {
  Item actor = AnActor();
  PlaceTake(&actor, ATake("Take 1", 100, 4), Holding(kPistol), kFps, MeasuredGaits());
  Walk way;
  way.start = 50;
  way.points = {{0, 0, 6}};
  std::vector<Walk> now = actor.walks;
  CHECK(PlaceWalk(&now, way, MarkOf(actor), MarkHeading(actor), kFps, MeasuredGaits()) == 0);
  const int start = now[1].start;
  CHECK(start > 100);
  CarryGun(&actor.gun, actor.walks, now, kFps, &actor);
  CHECK(ShotFrames(actor.gun) == std::vector<int>{start + 15} && actor.gun.aims.size() == 1 && actor.gun.aims[0].from == start + 10);
  CHECK(HeldIs(actor.gun, {{0, 0}, {start, kPistol}}));
}

// Without the actor the gun tells what is held outside the takes.
void TheGunAloneTellsWhatIsHeldBetween() {
  Item actor = AnActor();
  actor.weapon = kGivenRifle;
  PlaceTake(&actor, ATake("Take 1", 100, 4), Holding(kPistol), kFps, MeasuredGaits());
  PlaceTake(&actor, ATake("Take 2", 500, 2), Holding(kPistol), kFps, MeasuredGaits());
  const Gunplay before = actor.gun;
  std::vector<Walk> touching = actor.walks;
  touching[1].start = 340;
  CarryGun(&actor.gun, actor.walks, touching, kFps);
  CHECK(HeldIs(actor.gun, {{0, kRifle}, {100, kPistol}, {460, kRifle}}));
  CarryGun(&actor.gun, touching, actor.walks, kFps);
  CHECK(SameGun(actor.gun, before));
}

// The actor of a recording that stops while the person aims and fires: its last tick is one frame after the last of its block.
Item RecordedToTheLast() {
  Recording recording;
  recording.seconds = 4;
  for (int i = 0; i <= 120; ++i) {
    BodySample body;
    body.seconds = i / 30.0;
    body.place = {static_cast<float>(body.seconds), 0, 0};
    recording.body.push_back(body);
    GunSample sample;
    sample.seconds = body.seconds;
    sample.weapon = kPistol;
    sample.aiming = i >= 90;
    sample.shooting = i == 100 || i == 120;
    sample.has_at = true;
    sample.at[0] = 9;
    recording.gun.push_back(sample);
  }
  Document doc(GameFilm());
  doc.EditFilm("fps")->fps = kFps;
  const int item = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits()).item;
  for (const Item& one : doc.shot().items) {
    if (one.id == item) return one;
  }
  return Item{};
}

void TheLastMomentGoesWithItsTake() {
  const Item was = RecordedToTheLast();
  CHECK(was.walks.size() == 1 && was.gun.aims.size() == 1 && was.gun.aims[0].from == 180 && was.gun.aims[0].until == 240);
  CHECK(ShotFrames(was.gun) == (std::vector<int>{200, 240}));
  Item moved = was;
  for (int start = 1; start <= 100; ++start) MoveWalk(&moved, 0, start);
  CHECK(moved.gun.aims.size() == 1 && moved.gun.aims[0].from == 280 && moved.gun.aims[0].until == 340);
  CHECK(ShotFrames(moved.gun) == (std::vector<int>{300, 340}));
  MoveWalk(&moved, 0, 0);
  CHECK(SameGun(moved.gun, was.gun));
  Item removed = was;
  SetWalks(&removed, {});
  CHECK(removed.gun.empty());
  // Another walk that begins there has that frame.
  Item followed = was;
  PlaceTake(&followed, ATake("Take 1", 240, 2), Holding(kRifle), kFps, MeasuredGaits());
  CHECK(Holds(followed.gun, 239) == kPistol && Holds(followed.gun, 240) == kRifle && InOrder(followed.gun));
  CHECK(ShotFrames(followed.gun) == (std::vector<int>{200, 239, 255}));
  MoveWalk(&followed, 1, 400);
  CHECK(ShotFrames(followed.gun) == (std::vector<int>{200, 239, 415}) && followed.gun.aims.size() == 2 && followed.gun.aims[0].until == 239);
}

Walk ADrawnWalk(int start, float to) {
  Walk walk;
  walk.start = start;
  walk.name = "Walk";
  walk.points = {{to, 0, 6}};
  return walk;
}
void DrawWalk(Item* actor, const Walk& walk) {
  std::vector<Walk> now = actor->walks;
  PlaceWalk(&now, walk, MarkOf(*actor), MarkHeading(*actor), kFps, MeasuredGaits());
  CarryGun(&actor->gun, actor->walks, now, kFps, actor);
  actor->walks = std::move(now);
}

// A walk drawn directly behind a recording has none of its last moment, wherever the two go then.
void TheLastMomentStaysWithItsTakeBeforeAWalk() {
  for (const char* given : {"", kGivenRifle}) {
    Item actor = RecordedToTheLast();
    actor.weapon = given;
    DrawWalk(&actor, ADrawnWalk(200, 9));
    CHECK(actor.walks.size() == 2 && actor.walks[1].start == 240);
    CHECK(ShotFrames(actor.gun) == (std::vector<int>{200, 240}));
    Item behind = actor;
    MoveWalk(&behind, 0, 800);
    CHECK(behind.walks.size() == 2 && behind.walks[1].start == 800);
    CHECK(behind.gun.aims.size() == 1 && behind.gun.aims[0].from == 980 && behind.gun.aims[0].until == 1040);
    CHECK(ShotFrames(behind.gun) == (std::vector<int>{1000, 1040}));
    SetWalks(&actor, {actor.walks[1]});
    CHECK(actor.gun.empty());
  }
  // As a film has it in which the take behind it was recorded without its gun.
  Item film = RecordedToTheLast();
  film.walks.push_back(ATake("Take 1", 240, 2));
  Item moved = film;
  MoveWalk(&moved, 1, 400);
  CHECK(SameGun(moved.gun, film.gun));
  SetWalks(&film, {film.walks[1]});
  CHECK(film.gun.aims.empty() && film.gun.shots.empty() && HeldIs(film.gun, {{0, kPistol}}));
}

Clip AClip(int start, int length) {
  Clip clip;
  clip.start = start;
  clip.length = length;
  return clip;
}

// All an actor does moved in time, and back: its gun is what it was, however far it went.
void AllMovedAndBackIsAsItWas() {
  std::vector<Item> actors;
  for (const char* given : {"", kGivenRifle, "none"}) {
    Item one = AnActor();
    one.weapon = given;
    PlaceTake(&one, ATake("Take 1", 100, 4), Holding(kPistol), kFps, MeasuredGaits());
    actors.push_back(one);
    Item clip = one;   // a performance before the take, put there after it
    clip.clips = {AClip(0, 60)};
    actors.push_back(clip);
    Item first = AnActor();   // and one that was there before
    first.weapon = given;
    first.clips = {AClip(20, 60)};
    PlaceTake(&first, ATake("Take 1", 100, 4), Holding(kPistol), kFps, MeasuredGaits());
    actors.push_back(first);
    first.clips.clear();
    actors.push_back(first);
    Item two = one;
    PlaceTake(&two, ATake("Take 2", 500, 2), Taken(), kFps, MeasuredGaits());
    actors.push_back(two);
    DrawWalk(&two, ADrawnWalk(30, 1));
    actors.push_back(two);
    Item recorded = RecordedToTheLast();
    recorded.weapon = given;
    actors.push_back(recorded);
    DrawWalk(&recorded, ADrawnWalk(240, 9));
    actors.push_back(recorded);
    recorded.walks[0].start = 100;   // moved without its gun
    recorded.walks[1].start = 500;
    actors.push_back(recorded);
    recorded.walks.clear();
    recorded.clips = {AClip(30, 60)};
    recorded.gun.held = {{0, kPistol}, {90, 0}, {130, kRifle}};
    actors.push_back(recorded);
  }
  int other = 0, apart = 0;
  for (const Item& was : actors) {
    for (int by : {1, 7, 40, 59, 60, 99, 100, 101, 200, 239, 240, 241, 700, 5000}) {
      Item late = was;
      CHECK(ShiftWithGun(&late, by, kFps) == by);
      if (!was.gun.shots.empty() && late.gun.shots.size() == was.gun.shots.size()) {
        for (size_t i = 0; i < was.gun.shots.size(); ++i) apart += late.gun.shots[i].frame == was.gun.shots[i].frame + by ? 0 : 1;
      } else {
        ++apart;
      }
      Item steps = was;
      for (int i = 0; i < by && by < 300; ++i) ShiftWithGun(&steps, 1, kFps);
      other += by >= 300 || SameGun(steps.gun, late.gun) ? 0 : 1;
      ShiftWithGun(&late, -by, kFps);
      other += SameGun(late.gun, was.gun) ? 0 : 1;
      Item early = was;
      const int went = ShiftWithGun(&early, -by, kFps);
      CHECK(went <= 0 && went >= -by && early.gun.shots.front().frame >= 0);
      ShiftWithGun(&early, -went, kFps);
      other += SameGun(early.gun, was.gun) ? 0 : 1;
    }
  }
  CHECK(other == 0);
  CHECK(apart == 0);
  // The performances may be handed over moved already.
  Item clip = AnActor();
  PlaceTake(&clip, ATake("Take 1", 100, 4), Holding(kPistol), kFps, MeasuredGaits());
  clip.clips = {AClip(0, 60)};
  const Gunplay before = clip.gun;
  for (int by : {200, -200}) {
    const std::vector<Walk> walks = clip.walks;
    ShiftPerformances(&clip, by);
    CarryGun(&clip.gun, walks, clip.walks, kFps, &clip);
    CHECK(HeldIs(clip.gun, {{0, kPistol}}));
  }
  CHECK(SameGun(clip.gun, before));
}

// A walk drawn before a take and removed again leaves the hand before the take as it was.
void AWalkRemovedBeforeATakeLeavesNothing() {
  for (int start : {0, 50}) {
    Item actor = AnActor();
    PlaceTake(&actor, ATake("Take 1", 600, 4), Holding(kPistol), kFps, MeasuredGaits());
    const Gunplay before = actor.gun;
    DrawWalk(&actor, ADrawnWalk(start, 1));
    CHECK(actor.walks.size() == 2 && actor.walks[1].start == 600);
    CHECK(HeldIs(actor.gun, {{0, 0}, {600, kPistol}}));
    SetWalks(&actor, {actor.walks[1]});
    CHECK(SameGun(actor.gun, before));
    DrawWalk(&actor, ADrawnWalk(595, 1));
    CHECK(actor.walks[1].start > 600);
    SetWalks(&actor, {actor.walks[1]});
    MoveWalk(&actor, 0, 600);
    CHECK(SameGun(actor.gun, before));
  }
}

// An actor with its given weapon in a take recorded without one: another take put beside it and removed leaves that as it was.
void ATakeWithoutAGunFollowsTheGivenWeaponAgain() {
  Item actor = AnActor();
  actor.weapon = kGivenRifle;
  PlaceTake(&actor, ATake("Take 1", 100, 4), {}, kFps, MeasuredGaits());
  CHECK(actor.gun.empty());
  PlaceTake(&actor, ATake("Take 2", 500, 2), Holding(kPistol), kFps, MeasuredGaits());
  CHECK(HeldIs(actor.gun, {{0, kRifle}, {500, kPistol}, {620, kRifle}}));
  SetWalks(&actor, {actor.walks[0]});
  CHECK(actor.gun.empty());
}

// The weapon that is chosen already is given again where the gun says something else.
void TheSameWeaponCanBeGivenAgain() {
  Item actor = RecordedToTheLast();
  actor.weapon = kGivenRifle;   // chosen while the recording's gun went before it
  CHECK(WouldGive(actor, kGivenRifle, kFps));
  GiveWeapon(&actor, kGivenRifle, kFps);
  CHECK(HeldIs(actor.gun, {{0, kPistol}, {240, kRifle}}) && ShotFrames(actor.gun) == (std::vector<int>{200, 240}));
  CHECK(!WouldGive(actor, kGivenRifle, kFps) && WouldGive(actor, "none", kFps) && WouldGive(actor, "", kFps));
  // Left with a weapon and nothing else by a take that is gone.
  Item left = AnActor();
  left.weapon = kGivenRifle;
  left.gun.held = {{0, kRifle}};
  CHECK(WouldGive(left, kGivenRifle, kFps));
  GiveWeapon(&left, kGivenRifle, kFps);
  CHECK(left.gun.empty() && !WouldGive(left, kGivenRifle, kFps));
  Item plain = AnActor();
  CHECK(!WouldGive(plain, "", kFps) && WouldGive(plain, "none", kFps));
}

// A film trimmed: a take cut at its end leaves what it left before, one that is gone leaves neither its gun nor its last moment.
void ATrimmedTakeKeepsItsGun() {
  const auto trim = [](const Item& actor, int first, int last) {
    Shot shot;
    shot.length = 2000;
    shot.items = {actor};
    CHECK(TrimShot(&shot, first, last, kFps, MeasuredGaits()));
    return shot.items[0];
  };
  Item actor = AnActor();
  actor.weapon = kGivenRifle;
  PlaceTake(&actor, ATake("Take 1", 100, 4), Holding(kPistol), kFps, MeasuredGaits());
  Item cut = trim(actor, 0, 199);
  CHECK(cut.walks.size() == 1 && Holds(cut.gun, 99) == kRifle && Holds(cut.gun, 199) == kPistol);
  MoveWalk(&cut, 0, 20);
  CHECK(HeldIs(cut.gun, {{0, kRifle}, {20, kPistol}, {120, kRifle}}));
  // From inside it to inside it, and one cut where the take ends.
  cut = trim(actor, 150, 249);
  CHECK(HeldIs(cut.gun, {{0, kPistol}, {100, kRifle}}) && cut.gun.shots.empty());
  cut = trim(actor, 0, 339);
  CHECK(HeldIs(cut.gun, {{0, kRifle}, {100, kPistol}, {340, kRifle}}));
  // After it, and before it.
  CHECK(trim(actor, 400, 1000).gun.empty());
  CHECK(trim(actor, 340, 1000).gun.empty());
  CHECK(trim(actor, 0, 80).gun.empty());
  // Nothing given: what the take left in the hand stays in it.
  Item recorded = RecordedToTheLast();
  cut = trim(recorded, 240, 600);
  CHECK(cut.walks.empty() && cut.gun.aims.empty() && cut.gun.shots.empty() && HeldIs(cut.gun, {{0, kPistol}}));
  // Cut inside the last aim it goes on to the cut, and all of the take keeps the last moment.
  cut = trim(recorded, 60, 219);
  CHECK(cut.gun.aims.size() == 1 && cut.gun.aims[0].from == 120 && cut.gun.aims[0].until == 159 && ShotFrames(cut.gun) == std::vector<int>{140});
  cut = trim(recorded, 60, 600);
  CHECK(cut.gun.aims.size() == 1 && cut.gun.aims[0].until == 180 && ShotFrames(cut.gun) == (std::vector<int>{140, 180}));
}

// An actor taken into a film of another frame rate: each take still has its own gun, from its first frame to its last.
void AGunKeepsToItsTakesAtAnotherFrameRate() {
  std::mt19937 random(5);
  int wrong = 0;
  for (int i = 0; i < 1200; ++i) {
    const int rates[] = {24, 25, 30, 60};
    const int from = rates[random() % 4], to = rates[random() % 4];
    const float seconds = static_cast<float>(60 + random() % 400) / 60.0f;
    Item actor = AnActor();
    actor.weapon = kGivenRifle;
    const int index = PlaceTake(&actor, ATake("Take 1", static_cast<int>(random() % 300), seconds), Holding(kPistol), from, MeasuredGaits());
    const int second = PlaceTake(&actor, ATake("Take 2", actor.walks[static_cast<size_t>(index)].start + 700, seconds), Holding(kPistol), from, MeasuredGaits());
    ToFrameRate(&actor, from, to);
    const auto end = [&](int walk) {
      return actor.walks[static_cast<size_t>(walk)].start + static_cast<int>(std::ceil(static_cast<double>(seconds) * to - 1e-9));
    };
    const int a = actor.walks[static_cast<size_t>(index)].start, b = actor.walks[static_cast<size_t>(second)].start;
    std::vector<std::pair<int, uint32_t>> held = {{0, kRifle}, {a, kPistol}, {end(index), kRifle}, {b, kPistol}, {end(second), kRifle}};
    if (a == 0) held.erase(held.begin());
    wrong += HeldIs(actor.gun, held) ? 0 : 1;
    GiveWeapon(&actor, "", to);
    wrong += HeldIs(actor.gun, {{0, kPistol}}) ? 0 : 1;
  }
  CHECK(wrong == 0);
  // The last moment is still the frame after its block.
  Item recorded = RecordedToTheLast();
  recorded.walks[0].start = 0;
  MoveWalk(&recorded, 0, 1);
  ToFrameRate(&recorded, 60, 24);
  const int end = recorded.walks[0].start + 96;
  CHECK(recorded.gun.aims.size() == 1 && recorded.gun.aims[0].until == end && ShotFrames(recorded.gun).back() == end);
  SetWalks(&recorded, {});
  CHECK(recorded.gun.aims.empty() && recorded.gun.shots.empty());
}

// A throw in a take goes where the take goes, with what was thrown, in a film that did not keep that with it as well; so it
// does at another frame rate and on a copy of the actor.
void AThrowGoesWithItsTake() {
  constexpr uint32_t kMolotov = 0x517AB3F0u;
  Gunplay thrown;
  thrown.held = {{0, kMolotov}, {90, 0}, {150, kMolotov}};
  thrown.shots = {{90, 0, {4, 5, 6}}};
  thrown.shots[0].landed.after = 1.5f;
  thrown.shots[0].landed.blast = 3;
  Item actor = AnActor();
  PlaceTake(&actor, ATake("one", 60, 4), thrown, kFps, MeasuredGaits());
  CHECK(actor.gun.shots.size() == 1);
  if (actor.gun.shots.size() != 1) return;
  CHECK(actor.gun.shots[0].frame == 150 && LeftTheHand(actor.gun, actor.gun.shots[0], kFps) == kMolotov);
  const std::vector<Walk> was = actor.walks;
  actor.walks[0].start += 30;
  CarryGun(&actor.gun, was, actor.walks, kFps, &actor);
  CHECK(actor.gun.shots.size() == 1 && actor.gun.shots[0].frame == 180 && actor.gun.shots[0].weapon == kMolotov && actor.gun.shots[0].at[2] == 6);
  CHECK(HeldAt(actor.gun, 179, nullptr) == kMolotov && HeldAt(actor.gun, 180, nullptr) == 0);
  CHECK(ShiftWithGun(&actor, -10, kFps) == -10 && actor.gun.shots[0].frame == 170 && actor.gun.shots[0].weapon == kMolotov);
  const std::vector<Walk> at_60 = actor.walks;
  actor.walks[0].start /= 2;
  GunToFrameRate(&actor.gun, at_60, actor.walks, kFps, kFps / 2);
  CHECK(actor.gun.shots.size() == 1 && actor.gun.shots[0].frame == 85 && actor.gun.shots[0].weapon == kMolotov);
  CHECK(actor.gun.shots[0].landed.after == 1.5f && actor.gun.shots[0].landed.blast == 3);
}

// The reloads go with the shots. Fails if they stay, or if one is taken past the film's start.
void AReloadGoesWithTheActor() {
  Item actor = AnActor();
  Gunplay taken = Taken();
  taken.reloads = {5, 90};
  PlaceTake(&actor, ATake("Take 1", 100, 4), taken, kFps, MeasuredGaits());
  CHECK((actor.gun.reloads == std::vector<int>{105, 190}));
  const int shot = actor.gun.shots.front().frame;
  CHECK(ShiftWithGun(&actor, 30, kFps) == 30 && (actor.gun.reloads == std::vector<int>{135, 220}) && actor.gun.shots.front().frame == shot + 30);
  actor.gun.reloads.insert(actor.gun.reloads.begin(), 20);
  CHECK(ShiftWithGun(&actor, -100, kFps) == -20 && (actor.gun.reloads == std::vector<int>{0, 115, 200}));
}

// Where on them their weapon was goes with a take wherever that goes, as the weapon does: placed, moved about, cut at both ends, at
// another frame rate, saved and opened, and with another weapon given beside it. Fails while only the weapon is taken along: the
// rifle on the back was in the right hand again after any of these.
void WhereAGunHangsGoesWithItsTake() {
  Gunplay taken;
  taken.held = {{0, kRifle, kOnTheBack}, {60, kRifle, kAtTheRightHand}, {120, kRifle, 2}, {180, kPistol, kAtTheRightHand}, {200, kRifle, kOnTheBack}};
  using Held = std::vector<GunHeld>;
  const auto held_is = [](const Gunplay& gun, const Held& wants) {
    Gunplay other = gun;
    other.held = wants;
    return SameGun(gun, other);
  };
  const auto from = [&](int start) {
    Held out;
    for (GunHeld one : taken.held) {
      one.frame += start;
      out.push_back(one);
    }
    return out;
  };
  Item actor = AnActor();
  actor.weapon = kGivenRifle;   // the very same rifle, in the right hand outside the take
  PlaceTake(&actor, ATake("Take 1", 100, 4), taken, kFps, MeasuredGaits());
  Held wants = from(100);
  wants.insert(wants.begin(), {0, kRifle, kAtTheRightHand});
  wants.push_back({340, kRifle, kAtTheRightHand});
  CHECK(held_is(actor.gun, wants) && InOrder(actor.gun));
  const Gunplay placed = actor.gun;
  // Moved, to the film's start and back.
  MoveWalk(&actor, 0, 40);
  CHECK(HoldAt(actor.gun, 50)->place == kOnTheBack && HoldAt(actor.gun, 110)->place == kAtTheRightHand && HoldAt(actor.gun, 170)->place == 2);
  MoveWalk(&actor, 0, 0);
  Held at_start = from(0);
  at_start.push_back({240, kRifle, kAtTheRightHand});
  CHECK(held_is(actor.gun, at_start));
  MoveWalk(&actor, 0, 100);
  CHECK(SameGun(actor.gun, placed));
  // With nothing given it stays where the take left it, and is there before the take began.
  Item own = AnActor();
  PlaceTake(&own, ATake("Take 1", 100, 4), taken, kFps, MeasuredGaits());
  Held alone = from(100);
  alone.front().frame = 0;
  CHECK(held_is(own.gun, alone));
  // A second take beside it, over it, and gone again.
  Gunplay second;
  second.held = {{0, kPistol, kAtTheLeftHand}};
  PlaceTake(&own, ATake("Take 2", 500, 2), second, kFps, MeasuredGaits());
  CHECK(HoldAt(own.gun, 499)->place == kOnTheBack && HoldAt(own.gun, 500)->place == kAtTheLeftHand);
  CHECK(HoldAt(own.gun, 700)->place == kAtTheLeftHand);
  SetWalks(&own, {own.walks[0]});
  CHECK(held_is(own.gun, alone));
  // Saved and opened again.
  Film film = GameFilm(), read;
  film.shots.front().items.push_back(actor);
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &read, &error) && SameGun(read.shots.front().items.back().gun, placed));
  // Cut inside it.
  Shot shot;
  shot.length = 2000;
  shot.items = {actor};
  CHECK(TrimShot(&shot, 130, 290, kFps, MeasuredGaits()));
  const Gunplay& cut = shot.items[0].gun;
  CHECK(HoldAt(cut, 0)->place == kOnTheBack && HoldAt(cut, 29)->place == kOnTheBack && HoldAt(cut, 30)->place == kAtTheRightHand);
  CHECK(HoldAt(cut, 90)->place == 2 && HoldAt(cut, 150)->weapon == kPistol);
  // Half the frames.
  Item half = actor;
  ToFrameRate(&half, 60, 30);
  CHECK(HoldAt(half.gun, 49)->place == kAtTheRightHand && HoldAt(half.gun, 50)->place == kOnTheBack);
  CHECK(HoldAt(half.gun, 80)->place == kAtTheRightHand);
  CHECK(HoldAt(half.gun, 111)->place == 2 && HoldAt(half.gun, 141)->weapon == kPistol && HoldAt(half.gun, 151)->place == kOnTheBack);
  // The rifle given again: outside the take it is in the right hand, and in it where it was.
  CHECK(!WouldGive(actor, kGivenRifle, kFps));
  GiveWeapon(&own, kGivenRifle, kFps);
  CHECK(HoldAt(own.gun, 50)->place == kAtTheRightHand && HoldAt(own.gun, 130)->place == kOnTheBack);
  CHECK(HoldAt(own.gun, 400)->place == kAtTheRightHand);
}

}  // namespace

int main() {
  WhereAGunHangsGoesWithItsTake();
  AReloadGoesWithTheActor();
  AThrowGoesWithItsTake();
  ATakeBringsItsGun();
  ItsWeaponIsInTheHandBeforeATakeThatBeginsWithIt();
  AGunIsReplacedInTheStretchAlone();
  AGunGoesWithItsTakes();
  AGunGoesWithAllTheActorDoes();
  TheGivenWeaponCountsAgainWithoutTakes();
  ADragPastAnotherTakeKeepsTheHandBetween();
  RandomMovesLoseNothing();
  TheLastMomentGoesWithItsTake();
  AChosenWeaponIsHeldOutsideTheTakes();
  WhatAGunSaysOutsideTheTakesStays();
  ADrawnWalkPushesTheGunAlong();
  TheGunAloneTellsWhatIsHeldBetween();
  TheLastMomentStaysWithItsTakeBeforeAWalk();
  AllMovedAndBackIsAsItWas();
  AWalkRemovedBeforeATakeLeavesNothing();
  WhatWasPickedUpIsKept();
  ItsSuppressorIsKept();
  ATakeWithoutAGunFollowsTheGivenWeaponAgain();
  TheSameWeaponCanBeGivenAgain();
  ATrimmedTakeKeepsItsGun();
  AGunKeepsToItsTakesAtAnotherFrameRate();
  return test::Finish("take_gun_tests");
}
