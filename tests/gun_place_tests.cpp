// Where a weapon is on somebody (core/gun_place.h): what the recorder keeps of the game's answers, how the film has it, and what the
// game is told of it when the film plays.

#include <cmath>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/gun_place.h"
#include "core/gunplay.h"
#include "core/json.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr uint32_t kRifle = 0x298D4E30u, kPistol = 0x362C337Eu, kGrenade = 0xC24E18BFu;
constexpr int kFps = 60;
constexpr int kHolster = 2;

GunSample Tick(double seconds, uint32_t weapon, int place = kAtTheRightHand, bool shooting = false) {
  GunSample tick;
  tick.seconds = seconds;
  tick.weapon = weapon;
  tick.place = place;
  tick.shooting = tick.has_at = shooting;
  tick.at[0] = shooting ? 5.0f : 0.0f;
  return tick;
}

// Ticks of the game's 60 a second, a weapon at a place from each of these seconds on, up to `until`.
struct From {
  double seconds;
  uint32_t weapon;
  int place;
};
std::vector<GunSample> Ticks(const std::vector<From>& changes, double until) {
  std::vector<GunSample> out;
  size_t at = 0;
  for (int i = 0; i <= static_cast<int>(std::lround(until * 60)); ++i) {
    while (at + 1 < changes.size() && changes[at + 1].seconds <= i / 60.0 + 1e-9) ++at;
    out.push_back(Tick(i / 60.0, changes[at].weapon, changes[at].place));
  }
  return out;
}
Gunplay GunOf(const std::vector<GunSample>& ticks) { return GunplayOf(ticks, kFps, {}); }

Gunplay Reopened(const Gunplay& gun, std::string* text = nullptr) {
  Item actor;
  actor.id = 5;
  actor.kind = ItemKind::Actor;
  actor.name = "Extra";
  actor.gun = gun;
  Film film = GameFilm(), read;
  film.shots.front().items.push_back(actor);
  const std::string written = FilmToText(film);
  if (text) *text = written;
  std::string error;
  CHECK(FilmFromText(written, &read, &error));
  return read.shots.front().items.empty() ? Gunplay{} : read.shots.front().items.back().gun;
}

bool Same(const std::vector<GunHeld>& a, const std::vector<GunHeld>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i].frame != b[i].frame || a[i].weapon != b[i].weapon || a[i].place != b[i].place) return false;
  }
  return true;
}

GunHands Recorded(int dies_at = -1) {
  GunHands hands;
  hands.dies_at = dies_at;
  hands.fps = kFps;
  return hands;
}
uint32_t InTheRightHand(const Gunplay& gun, double frame, const GunHands& hands = Recorded()) {
  const GunWish wish = GunWishAt(gun, frame, hands, false, false);
  return wish.place == kAtTheRightHand ? wish.weapon : 0;
}

// A rifle on the back for 2 s, elsewhere on the body for 2 s and then in the hand is in the right hand of the actor in the last part
// alone, and is the weapon it has in all of them; so too once the film is saved and opened. Fails while the film knows no place: the
// rifle hung on the open right hand all through.
void InTheRightHandOnlyWhereItWas() {
  const Gunplay taken = GunOf(Ticks({{0, kRifle, kOnTheBack}, {2, kRifle, kHolster}, {4, kRifle, kAtTheRightHand}}, 6));
  for (const Gunplay& gun : {taken, Reopened(taken)}) {
    CHECK(gun.held.size() == 3);
    for (const double seconds : {0.0, 1.0, 1.9, 2.1, 3.0, 3.9}) {
      const GunWish wish = GunWishAt(gun, seconds * kFps, Recorded(), false, false);
      CHECK(wish.recorded && wish.weapon == 0 && wish.has == kRifle && wish.carry == kRifle);
      CHECK(HeldAt(gun, seconds * kFps, nullptr) == kRifle);
    }
    for (const double seconds : {4.0, 5.0, 6.0}) CHECK(InTheRightHand(gun, seconds * kFps) == kRifle);
  }
  // An aim and a weapon move are done with the weapon it has. Else the hand is empty of what hung on the body, also of an actor whose
  // body is not the recording's. Fails while place 9 was taken for a rifle carried low, which those were given in the hand.
  GunHands raised = Recorded(), walks;
  raised.raised = true;
  CHECK(InTheRightHand(taken, 60, raised) == kRifle && InTheRightHand(taken, 180, raised) == kRifle);
  CHECK(InTheRightHand(taken, 60, walks) == 0 && InTheRightHand(taken, 180, walks) == 0 && InTheRightHand(taken, 300, walks) == kRifle);
}

// What is off until it was measured is there behind one switch each: a gun of the left hand in the left hand, and the gun that hung
// on the body kept there in place of the one that is drawn next. What was on the back goes into no hand with either.
void TheSwitchesDoWhatTheySay() {
  const Gunplay gun = GunOf(Ticks({{0, kRifle, kOnTheBack}, {2, kRifle, kHolster}, {4, kPistol, 0}, {5, kPistol, kAtTheLeftHand}}, 6));
  const GunWish back = GunWishAt(gun, 60, Recorded(), true, false), left = GunWishAt(gun, 330, Recorded(), true, false);
  CHECK(back.weapon == 0 && left.weapon == kPistol && left.place == kAtTheLeftHand);
  CHECK(GunWishAt(gun, 180, Recorded(), true, false).weapon == 0);
  for (const double frame : {60.0, 180.0}) {
    CHECK(GunWishAt(gun, frame, Recorded(), false, true).carry == kRifle);
    CHECK(GunWishAt(gun, frame, Recorded(), false, false).carry == kPistol);
  }
  CHECK(GunWishAt(gun, 180, Recorded(), false, true).weapon == 0 && GunWishAt(gun, 270, Recorded(), true, true).place == kAtTheRightHand);
  // Left-shoulder aiming keeps the weapon in the left hand when left-hand placement is on.
  GunHands raised = Recorded();
  raised.raised = true;
  const GunWish left_aim = GunWishAt(gun, 330, raised, true, false);
  CHECK(left_aim.weapon == kPistol && left_aim.place == kAtTheLeftHand);
  // As they are now: left hand is enabled, body carry remains off.
  CHECK(kGunInTheLeftHand && !kGunsOnTheBody);
  CHECK(GunWishAt(gun, 60, Recorded()).weapon == 0 && GunWishAt(gun, 330, Recorded()).weapon == kPistol &&
        GunWishAt(gun, 330, Recorded()).place == kAtTheLeftHand);
}

// A film from before the place was kept has everything in the right hand, as it always had.
void AnOldFilmPlaysAsBefore() {
  const std::string text = R"({"format": "gta6-director-film", "version": 1, "shots": [{"items": [{"id": 1, "kind": "actor", )"
                           R"("gun": {"held": [[0, 0], [30, 697126448], [90, 0]]}}]}]})";
  Film film;
  std::string error;
  CHECK(FilmFromText(text, &film, &error));
  const Gunplay& gun = film.shots.front().items.front().gun;
  CHECK(gun.held.size() == 3 && gun.held[1].place == kAtTheRightHand);
  for (int frame = 0; frame < 120; ++frame) CHECK(InTheRightHand(gun, frame) == HeldAt(gun, frame, nullptr));
  CHECK(FilmToText(film).find("places") == std::string::npos);
}

// An older director reads which weapon an actor has as it always did: `held` has [frame, weapon] in order, each another weapon than
// the one before, and nothing of the places. Fails when the place is a third number there, which it leaves out as no such row.
void AnOlderDirectorReadsTheWeapons() {
  const Gunplay gun = GunOf(Ticks({{0, 0, 0}, {1, kRifle, 0}, {2, kRifle, kOnTheBack}, {3, kRifle, 0}, {4, kPistol, kAtTheLeftHand},
                                   {5, 0, 0}, {6, kPistol, kHolster}, {7, kRifle, 0}}, 8));
  std::string text;
  const Gunplay back = Reopened(gun, &text);
  CHECK(gun.held.size() == 8 && Same(back.held, gun.held));
  json::Value file;
  CHECK(json::Parse(text, &file, nullptr));
  const json::Value* held = file.Find("shots")->items()[0].Find("items")->items().back().Find("gun")->Find("held");
  const std::vector<std::pair<int, uint32_t>> wants = {{0, 0u}, {60, kRifle}, {240, kPistol}, {300, 0u}, {360, kPistol}, {420, kRifle}};
  CHECK(held && held->items().size() == wants.size());
  for (size_t i = 0; held && i < wants.size() && i < held->items().size(); ++i) {
    const std::vector<json::Value>& row = held->items()[i].items();
    CHECK(row.size() == 2 && row[0].as_number() == wants[i].first && row[1].as_number() == wants[i].second);
  }
}

// Rows of the places that say nothing are left out, and those that are right are read all the same.
void OddPlacesAreLeftOut() {
  const auto read = [](const std::string& places) {
    Film film;
    std::string error;
    CHECK(FilmFromText(R"({"format": "gta6-director-film", "version": 1, "shots": [{"items": [{"id": 1, "kind": "actor", "gun": {)"
                       R"("held": [[10, 77], [30, 0], [60, 78]], "places": )" + places + "}}]}]}", &film, &error));
    return film.shots.front().items.front().gun.held;
  };
  CHECK(Same(read("[]"), {{10, 77, 0}, {30, 0, 0}, {60, 78, 0}}));
  CHECK(Same(read(R"([[5, 9], [10, 4], [10, -1], [10, 9, 1], [10], "a", [10, 1.5], [40, 9], [60, 11]])"),
             {{10, 77, 0}, {30, 0, 0}, {60, 78, 0}}));
  CHECK(Same(read("[[10, 9], [15, 9], [20, 0], [20, 2], [12, 1], [60, 10], [70, 0]]"),
             {{10, 77, 9}, {20, 77, 2}, {30, 0, 0}, {60, 78, 10}, {70, 78, 0}}));
}

// A weapon that is elsewhere for a tenth of a second and back has not left the hand; one that is away for longer, or does not
// come back to where it was, has.
void APlaceThatFlickersIsNone() {
  CHECK(GunOf(Ticks({{0, kRifle, 0}, {1, kRifle, kOnTheBack}, {1.1, kRifle, 0}}, 2)).held.size() == 1);
  const auto twice = Ticks({{0, kRifle, 0}, {1, kRifle, kOnTheBack}, {1.1, kRifle, 0}, {1.2, kRifle, kOnTheBack}, {1.3, kRifle, 0}}, 2);
  CHECK(GunOf(twice).held.size() == 1);
  CHECK(GunOf(Ticks({{0, kRifle, 0}, {1, kRifle, kOnTheBack}, {1.3, kRifle, 0}}, 2)).held.size() == 3);
  CHECK(GunOf(Ticks({{0, kRifle, 0}, {1, kRifle, kOnTheBack}, {1.1, kRifle, kHolster}}, 2)).held.size() == 3);
  // Another weapon in between, or an empty hand, is told as before.
  CHECK(GunOf(Ticks({{0, kRifle, 0}, {1, kPistol, 0}, {1.1, kRifle, 0}}, 2)).held.size() == 3);
  CHECK(GunOf(Ticks({{0, kRifle, 0}, {1, 0, 0}, {1.1, kRifle, 0}}, 2)).held.size() == 3);
}

// A shot that is recorded while the gun is said to hang on the body is fired with it all the same.
void AShotIsOfTheWeaponTheyHave() {
  std::vector<GunSample> ticks = Ticks({{0, kRifle, kHolster}, {2, kRifle, 0}}, 3);
  ticks[100].shooting = ticks[100].has_at = true;
  const Gunplay gun = GunOf(ticks);
  CHECK(gun.shots.size() == 1 && ShotWith(gun, gun.shots[0], kFps) == kRifle && InTheRightHand(gun, 100) == 0);
}

// A pistol drawn while the rifle is carried changes the hand, and what is on the body when that is empty again stays the rifle.
void APistolDoesNotTakeTheRifle() {
  const Gunplay gun = GunOf(Ticks({{0, kRifle, kOnTheBack}, {1, kPistol, 0}, {2, kRifle, kOnTheBack}}, 3));
  CHECK(InTheRightHand(gun, 30) == 0 && InTheRightHand(gun, 90) == kPistol && InTheRightHand(gun, 150) == 0);
  CHECK(GunWishAt(gun, 30, Recorded(), false, true).carry == kRifle && GunWishAt(gun, 150, Recorded(), false, false).carry == kRifle);
  // Where the game shows nobody the gun on an actor's back, that has on it what it draws next.
  CHECK(GunWishAt(gun, 30, Recorded(), false, false).carry == kPistol);
}

// A hand that is told its weapon a moment ahead is told when the weapon comes into it, not when it is anywhere on them.
void DrawnIntoTheRightHand() {
  const Gunplay gun = GunOf(Ticks({{0, 0, 0}, {1, kRifle, kOnTheBack}, {1.05, kRifle, 0}, {2, kRifle, kOnTheBack}, {3, kRifle, 0}}, 4));
  CHECK(DrawnWithin(gun, 50, 6) == 0 && DrawnWithin(gun, 58, 6) == kRifle && DrawnWithin(gun, 58, 4) == 0 && DrawnWithin(gun, 70, 6) == 0);
  CHECK(DrawnWithin(gun, 175, 6) == kRifle && DrawnWithin(gun, 170, 6) == 0 && DrawnWithin(gun, 190, 6) == 0);
}

// Which of the game's answers counts: 13 seconds of a pistol that is only wanted (as they were measured) are an empty hand after the
// moment a change takes. Fails when what is wanted counts as held.
void OnlyWantedIsNotInTheHand() {
  GunAnswers pistol, wanted, nothing;
  pistol.right = kPistol;
  wanted.right = kUnarmedWeapon;
  wanted.wanted = kPistol;
  nothing.right = kUnarmedWeapon;
  GunThere there;
  for (int i = 0; i < 60; ++i) there = WhereTheGunIs(pistol, there, i / 60.0);
  CHECK(there.weapon == kPistol && there.place == kAtTheRightHand);
  int bridged = 0;
  for (int i = 60; i < 60 + 13 * 60; ++i) {
    there = WhereTheGunIs(wanted, there, i / 60.0);
    bridged += there.weapon != 0 ? 1 : 0;
    if (i / 60.0 > 59 / 60.0 + kWantedBridges + 1e-6) CHECK(there.weapon == 0);
  }
  CHECK(bridged >= 23 && bridged <= 24);
  // Never in the hand at all: not for a moment.
  CHECK(WhereTheGunIs(wanted, {}, 5).weapon == 0 && WhereTheGunIs(nothing, {}, 5).weapon == 0);
  // On its way from one place to the other it stays where it was, and what hangs on the body is theirs, there.
  GunAnswers on_the_back = wanted, holstered = wanted;
  on_the_back.wanted = on_the_back.body[kBack] = kRifle;
  holstered.wanted = holstered.body[0] = kRifle;
  there = WhereTheGunIs(on_the_back, {}, 10);
  CHECK(there.weapon == kRifle && there.place == kOnTheBack && there.had == 0);
  wanted.wanted = kRifle;
  there = WhereTheGunIs(wanted, there, 10.35);
  CHECK(there.weapon == kRifle && there.place == kOnTheBack);
  there = WhereTheGunIs(holstered, there, 10.4);
  CHECK(there.weapon == kRifle && there.place == kOnTheBody[0]);
  // A pistol in the holster that nobody wants in the hand is not what they have there.
  GunAnswers holster = nothing;
  holster.body[0] = kPistol;
  CHECK(WhereTheGunIs(holster, {}, 5).weapon == 0);
  // One in the left hand is there, and the right hand goes before it.
  GunAnswers both = nothing;
  both.left = kPistol;
  CHECK(WhereTheGunIs(both, {}, 5).place == kAtTheLeftHand);
  both.right = kRifle;
  CHECK(WhereTheGunIs(both, {}, 5).weapon == kRifle);
}

GunAnswers OnTheBack(uint32_t weapon, float right = -1, float left = -1) {
  GunAnswers has;
  has.right = kUnarmedWeapon;
  has.body[kBack] = weapon;
  has.hangs = {right, left};
  return has;
}

// Told to be in the hand, a weapon has come when it is in it: not one that is only wanted, nor one that was given and hangs on the
// back, where an actor is given a rifle at first and the game shows it to nobody. Fails when the wanted one counts (it did from the
// moment it was told), and when the back does: that actor stood there without its gun for good, and was not told again.
void WhatHasComeIsInTheHand() {
  GunAnswers has;
  has.right = kUnarmedWeapon;
  has.wanted = kRifle;
  CHECK(!HasCome(has, kRifle) && InTheHands(has) == 0);
  has.body[kBack] = kRifle;
  CHECK(!HasCome(has, kRifle) && InTheRightHand(has) == 0 && InTheHands(has) == 0);
  // By the names in the game's data it may hang at the right hand from there: where its object is says so, and nothing less does.
  CHECK(HasCome(OnTheBack(kRifle, 0.02f, 0.4f), kRifle) && !HasCome(OnTheBack(kRifle, 0.02f, 0.4f), kPistol));
  CHECK(!HasCome(OnTheBack(kRifle, 0.6f, 0.5f), kRifle) && !HasCome(OnTheBack(kRifle, 0.02f, -1), kRifle));
  // In the left hand it has come when left-hand placement is on (default true).
  has.left = kRifle;
  CHECK(HasCome(has, kRifle) && !HasCome(has, kRifle, false) && HasCome(has, kRifle, true) && InTheHands(has) == kRifle);
  has.right = kPistol;   // the other one is in the right hand still
  CHECK(!HasCome(has, kRifle, true) && HasCome(has, kPistol));
  has = {};
  has.right = kRifle;
  CHECK(HasCome(has, kRifle) && !HasCome(has, 0) && !HasCome({}, 0) && !HasCome({}, kRifle));
}

// Where a gun of the back hangs is told by its object: at the right hand it is in that, for the film too.
void AGunOfTheBackMayHangAtTheRightHand() {
  const auto hangs = [](float right, float left) { return HangsAtTheRightHand({right, left}); };
  CHECK(hangs(0.02f, 0.4f) && !hangs(0.4f, 0.02f) && !hangs(0.1f, 0.05f) && !hangs(0.3f, 0.5f) && !hangs(-1, -1));
  CHECK(!hangs(0.02f, -1) && !hangs(-1, 0.4f));
  CHECK(WhereTheGunIs(OnTheBack(kRifle, 0.02f, 0.4f), {}, 1).place == kAtTheRightHand);
  CHECK(WhereTheGunIs(OnTheBack(kRifle), {}, 1).place == kOnTheBack);
}

// What the recorder keeps of answers that change at these seconds, 60 looks a second.
struct Answer {
  double from;
  GunAnswers has;
};
std::vector<GunSample> Read(const std::vector<Answer>& answers, double until) {
  std::vector<GunSample> out;
  GunThere there;
  size_t at = 0;
  for (int i = 0; i <= static_cast<int>(std::lround(until * 60)); ++i) {
    while (at + 1 < answers.size() && answers[at + 1].from <= i / 60.0 + 1e-9) ++at;
    there = WhereTheGunIs(answers[at].has, there, i / 60.0);
    out.push_back(Tick(i / 60.0, there.weapon, there.place));
  }
  return out;
}
GunAnswers Wants(uint32_t weapon, GunAnswers has = {}) {
  has.wanted = weapon;
  return has;
}

// A phone is out for 5 s while the game goes on wanting the rifle in the hand and has it nowhere, or on the back: the hand of the
// actor is empty of the rifle for as long, and the data of the second has the gun on the back. Fails when the wanted one counts, and
// when the back is a hand.
void APhoneInTheHandIsNoRifle() {
  GunAnswers rifle;
  rifle.right = kRifle;
  const Gunplay nowhere = GunOf(Read({{0, Wants(kRifle, rifle)}, {2, Wants(kRifle)}, {7, Wants(kRifle, rifle)}}, 9));
  const Gunplay back = GunOf(Read({{0, Wants(kRifle, rifle)}, {2, Wants(kRifle, OnTheBack(kRifle))}, {7, Wants(kRifle, rifle)}}, 9));
  for (const Gunplay& gun : {nowhere, back}) {
    for (int frame = 0; frame <= 9 * kFps; ++frame) {
      const bool out = frame >= (2 + kWantedBridges) * kFps && frame < 7 * kFps;
      if (out) CHECK(InTheRightHand(gun, frame) == 0);
      if (frame < 2 * kFps || frame >= 7 * kFps) CHECK(InTheRightHand(gun, frame) == kRifle);
    }
  }
  CHECK(HoldAt(nowhere, 4 * kFps)->weapon == 0 && HoldAt(back, 4 * kFps)->weapon == kRifle && HoldAt(back, 4 * kFps)->place == kOnTheBack);
  // What is on the back is theirs with nothing wanted in the hand too: a guard who only stands there.
  const GunThere stands = WhereTheGunIs(OnTheBack(kRifle), {}, 5);
  CHECK(stands.weapon == kRifle && stands.place == kOnTheBack && stands.had == 0);
}

// From the hand to the back and out again, with 0.35 s in which the game has it at no place (measured 2026-12-28; put away it wants
// none in the hand then): two changes of the place, and the hand has it from when it is there to when it left. Fails with a shorter
// bridge, which gave the actor no weapon at all in between, and the game a gun to give anew.
void AChangeOfPlaceIsNotAnEmptyHand() {
  GunAnswers rifle;
  rifle.right = kRifle;
  const std::vector<Answer> answers = {{0, Wants(kRifle, rifle)}, {2, {}}, {2.35, OnTheBack(kRifle)}, {5, Wants(kRifle)}, {5.35, Wants(kRifle, rifle)}};
  const Gunplay gun = GunOf(Read(answers, 7));
  CHECK(Same(gun.held, {{0, kRifle, 0}, {120, kRifle, kOnTheBack}, {321, kRifle, 0}}));
  // Away for longer they have had none.
  const Gunplay none = GunOf(Read({{0, Wants(kRifle, rifle)}, {2, {}}, {3, OnTheBack(kRifle)}}, 5));
  CHECK(none.held.size() == 3 && none.held[1].weapon == 0);
}

// What a look at the hands is of. A phone with the rifle on the back is a thing they hold, and so it is where the game goes on
// wanting the rifle, once that may no longer be on its way. Fails when the back is a hand: the phone was not in the film, and a
// driver had the rifle of the back in the hands.
void WhatALookAtTheHandsIsOf() {
  constexpr uint32_t kPhone = 0x12345678u;
  const auto listed = [](uint32_t weapon) { return weapon == kRifle || weapon == kPistol; };
  double since = -1;
  const auto look = [&](const GunAnswers& has, double seconds) { return WhatTheHandsHave(has, listed, seconds, &since); };
  CHECK(look(OnTheBack(kRifle), 1) == HandsHave::Things && look(GunAnswers{}, 1.1) == HandsHave::Things);
  GunAnswers rifle;
  rifle.right = kRifle;
  CHECK(look(rifle, 2) == HandsHave::AWeapon && look(OnTheBack(kRifle, 0.02f, 0.4f), 2.1) == HandsHave::AWeapon);
  GunAnswers phone = Wants(kRifle);
  phone.right = kPhone;
  CHECK(look(phone, 3) == HandsHave::Things);
  // Drawn, its object is at the hand before any place has it: that is no thing they hold.
  CHECK(look(Wants(kRifle), 4) == HandsHave::OneOnItsWay && look(Wants(kRifle, OnTheBack(kRifle)), 4.3) == HandsHave::OneOnItsWay);
  CHECK(look(rifle, 4.4) == HandsHave::AWeapon);
  int things = 0;
  for (int i = 0; i < 50; ++i) things += look(Wants(kRifle), 5 + i * 0.1) == HandsHave::Things ? 1 : 0;
  CHECK(things >= 45);
  // What the game wants there and is none of the weapons there are is waited for by nobody.
  since = -1;
  CHECK(look(Wants(kPhone), 20) == HandsHave::Things);
}

// The ticks of somebody whose hand answers `answers`, a shot flagged from `from` to `until`, as the recorder makes them.
std::vector<GunSample> Thrower(const std::vector<GunAnswers>& answers, int from, int until) {
  std::vector<GunSample> out;
  GunThere there;
  for (int i = 0; i < static_cast<int>(answers.size()); ++i) {
    const double now = i / 60.0;
    const GunThere before = there;
    there = WhereTheGunIs(answers[static_cast<size_t>(i)], before, now);
    GunSample tick = Tick(now, there.weapon, there.place, i >= from && i <= until);
    if (i == from) tick.threw = ThrewTheLast(before, there, now, before.had == kGrenade);
    out.push_back(tick);
  }
  return out;
}
GunAnswers Holding(uint32_t weapon, uint32_t wanted = 0) {
  GunAnswers has;
  has.right = weapon != 0 ? weapon : kUnarmedWeapon;
  has.wanted = wanted != 0 ? wanted : weapon;
  return has;
}

// The last grenade of a stack is thrown, and the rifle is in the hand in the tick the game counts the throw in: the shot is of the
// grenade, once, however long the game says they shoot. Fails when the shot is of what is in the hand then.
void TheLastOfAStackIsWhatWasThrown() {
  std::vector<GunAnswers> answers(60, Holding(kGrenade));
  answers.resize(120, Holding(kRifle));
  const auto thrown = [&](int from, int until) {
    const Gunplay gun = GunOf(Thrower(answers, from, until));
    return gun.shots.size() == 1 ? ShotWith(gun, gun.shots[0], kFps) : 0;
  };
  CHECK(thrown(60, 60) == kGrenade && thrown(60, 75) == kGrenade);
  // The rifle is only wanted yet, at no place: it cannot have fired.
  for (int i = 60; i < 70; ++i) answers[static_cast<size_t>(i)] = Holding(0, kRifle);
  CHECK(thrown(60, 60) == kGrenade && thrown(64, 66) == kGrenade);
  // The throw is called off, the rifle comes, and fires a moment later.
  CHECK(thrown(71, 71) == kRifle && thrown(90, 90) == kRifle);
  // One of two: there is another in the hand, or on its way there.
  answers.assign(120, Holding(kGrenade));
  CHECK(thrown(60, 60) == kGrenade);
  for (int i = 60; i < 70; ++i) answers[static_cast<size_t>(i)] = Holding(0, kGrenade);
  CHECK(thrown(60, 60) == kGrenade);
  // None left, and nothing else.
  answers.resize(60);
  answers.resize(120, Holding(0));
  CHECK(thrown(60, 60) == kGrenade && thrown(62, 62) == kGrenade);
  // The rifle is on the back of somebody who throws the last one: it is their weapon in the tick of the throw, and did not fire.
  // Fails while what is anywhere on them counts for the hand.
  answers.assign(60, Holding(kGrenade));
  answers.resize(120, OnTheBack(kRifle));
  CHECK(thrown(60, 60) == kGrenade && thrown(65, 65) == kGrenade && thrown(119, 119) == kRifle);
  // A gun that is swapped for another throws nothing.
  answers.assign(60, Holding(kPistol));
  answers.resize(120, Holding(kRifle));
  CHECK(thrown(60, 60) == kRifle);
}

// Somebody who is not looked at in each tick throws one with the rifle on the back: the shot says nothing of the weapon, and it is of
// what left the hand all the same, once, not of the rifle. Fails while a gun on the back is in the hand: it was a rifle's bullet.
void AThrowWithTheRifleOnTheBack() {
  for (const bool at_once : {true, false}) {
    std::vector<GunSample> ticks = Ticks({{0, kGrenade, 0}, {1, at_once ? kRifle : 0, kOnTheBack}, {1.1, kRifle, kOnTheBack}}, 3);
    for (size_t i = 70; i < 90; ++i) ticks[i].shooting = ticks[i].has_at = true;   // for as long as the arm goes
    const Gunplay gun = GunOf(ticks);
    CHECK(gun.shots.size() == 1 && ShotWith(gun, gun.shots[0], kFps) == kGrenade);
    for (size_t i = 70; i < 90; ++i) ticks[i].shooting = ticks[i].has_at = false;
    ticks[150].shooting = ticks[150].has_at = true;   // a second and a half later it was no throw
    const Gunplay later = GunOf(ticks);
    CHECK(later.shots.size() == 1 && ShotWith(later, later.shots[0], kFps) == kRifle);
  }
}

// ... out of a vehicle's seat too, where the shot has its weapon with it. Fails when what is in the hand last counts there.
void TheLastOfAStackOutOfASeat() {
  std::vector<GunAnswers> answers(60, Holding(kGrenade));
  answers.resize(120, Holding(kPistol));
  std::vector<GunSample> ticks = Thrower(answers, 60, 60);
  for (GunSample& tick : ticks) tick.seat = true;
  const Gunplay gun = GunOf(ticks);
  CHECK(gun.shots.size() == 1 && gun.shots[0].weapon == kGrenade && gun.held.empty());
}

// A film from before that has the last of a stack as a shot of the gun that came next, in the frame that came in.
void AnOldFilmsLastThrowIsFound() {
  Gunplay gun;
  gun.held = {{0, kGrenade}, {90, kRifle}, {200, kRifle, kOnTheBack}, {260, 0}, {300, kPistol}};
  GunShot shot;
  shot.frame = 90;
  CHECK(GaveWayAt(gun, shot) == kGrenade);
  for (const int frame : {0, 89, 91, 200, 260, 300}) {
    shot.frame = frame;
    CHECK(GaveWayAt(gun, shot) == 0);
  }
}

// What an actor changes the weapon in its hand for is known while it has that, to be given ahead: the first other one that comes
// into the right hand, not one that is picked up on the way, nor one that is only put on the back.
void TheNextWeaponIsKnownAhead() {
  Gunplay gun;
  gun.held = {{0, kRifle}, {60, 0}, {90, kRifle}, {120, kGrenade, kOnTheBack}, {200, kPistol}, {300, kRifle}};
  CHECK(NextGunAt(gun, 0) == kPistol && NextGunAt(gun, 100) == kPistol && NextGunAt(gun, 200) == kRifle && NextGunAt(gun, 300) == 0);
  CHECK(GunWishAt(gun, 30, Recorded()).next == kPistol && GunWishAt(gun, 250, Recorded()).next == kRifle);
  CHECK(GunWishAt(gun, 70, Recorded()).next == 0 && GunWishAt(gun, 70, Recorded()).carry == kRifle);   // empty hands have that to draw
  gun.picked_up = {kPistol};
  CHECK(NextGunAt(gun, 0) == 0 && NextGunAt(gun, 250) == kRifle);
}

// Somebody dies with a rifle in the hand and lets it fall a second later: from there on the hand is empty, and they do not have it
// on them either, or the game would be asked to give it back at once. Fails when nothing is read after a death.
void TheDeadLetGo() {
  const int dies = 120;
  const Gunplay fell = GunOf(Ticks({{0, kRifle, 0}, {3, 0, 0}}, 3.5));
  CHECK(LetsGoAt(fell, dies, kFps) == 180);
  for (const int frame : {0, 100, dies, 179}) CHECK(InTheRightHand(fell, frame, Recorded(dies)) == kRifle);
  for (const int frame : {180, 200, 5000}) {
    const GunWish wish = GunWishAt(fell, frame, Recorded(dies), false, false);
    CHECK(wish.recorded && wish.weapon == 0 && wish.carry == 0 && wish.has == 0);
  }
  // In the very frame of the death, and never seen to fall (every film from before): a second and a half later at the latest.
  CHECK(LetsGoAt(GunOf(Ticks({{0, kRifle, 0}, {2, 0, 0}}, 3)), dies, kFps) == dies);
  Gunplay old;
  old.held = {{0, kRifle}};
  CHECK(LetsGoAt(old, dies, kFps) == 210 && InTheRightHand(old, 209, Recorded(dies)) == kRifle);
  CHECK(GunWishAt(old, 210, Recorded(dies), false, false).carry == 0 && InTheRightHand(old, 210, Recorded(dies)) == 0);
  // Who lives keeps it, and one that was put away before the death stays on them.
  CHECK(LetsGoAt(old, -1, kFps) == -1 && InTheRightHand(old, 5000) == kRifle);
  Gunplay away;
  away.held = {{0, kRifle}, {60, 0}};
  CHECK(LetsGoAt(away, dies, kFps) == -1 && GunWishAt(away, 400, Recorded(dies), false, false).carry == kRifle);
  // Played again they have it again, each time.
  for (int round = 0; round < 10; ++round) {
    CHECK(InTheRightHand(fell, 100, Recorded(dies)) == kRifle && InTheRightHand(fell, 300, Recorded(dies)) == 0);
  }
}

// The same through a whole recording: a guard who is shot, their hand read on for a moment after it.
void AGuardWhoFallsHasNoGunLater() {
  Document doc(GameFilm());
  Recording recording;
  OtherTrack guard;
  guard.key = 0;
  guard.kit = "s_m_x_aa_security_00";
  guard.name = "Guard";
  for (int i = 0; i <= 8 * 30; ++i) {
    BodySample body;
    body.seconds = i / 30.0;
    body.place = {100, 2, 200};
    recording.body.push_back(body);
    OtherSample one;
    one.body = body;
    one.body.place[0] = 104;
    guard.samples.push_back(one);
    if (body.seconds <= 4 + kDeadHandSeconds) guard.gun.push_back(Tick(body.seconds, body.seconds < 5 ? kRifle : 0));
  }
  guard.died = 4;
  recording.body_key = 4;
  recording.others = {guard};
  // The person shoots them, so they are of the scene.
  for (int i = 0; i <= 8 * 30; ++i) {
    GunSample tick = Tick(i / 30.0, kPistol, 0, i == 118);
    if (tick.shooting) tick.target = 0;
    recording.gun.push_back(tick);
  }
  AddRecordedWalk(&doc, 0, "player_story000_00", "Lucia", "", recording, MeasuredGaits());
  const int fps = doc.film().fps;
  int seen = 0;
  for (const Item& item : doc.shot().items) {
    if (item.name != "Guard") continue;
    ++seen;
    GunHands hands = Recorded(item.dies_at);
    hands.fps = fps;
    CHECK(item.dies_at >= 0 && std::abs(item.dies_at - 4 * fps) <= fps);
    CHECK(InTheRightHand(item.gun, item.dies_at + 0.4 * fps, hands) == kRifle);
    CHECK(std::abs(LetsGoAt(item.gun, item.dies_at, fps) - 5 * fps) <= 1);
    const GunWish later = GunWishAt(item.gun, 5.1 * fps, hands, false, false);
    CHECK(later.recorded && later.weapon == 0 && later.carry == 0);
  }
  CHECK(seen == 1);
}

}  // namespace

// Jason of the tester's test4 at 60 frames a second: three bombs out of one stack, each followed until it went off. While the game
// brings the next one the list has the rifle and the bomb at the back for 18 frames. Fails if his hand is told to put the bomb away and
// to take it again in between: it flickers, and comes late for the next throw.
void TheNextOfAStackIsNoOtherWeapon() {
  constexpr uint32_t kBomb = 0x25EAE03C, kDuke = 0x298D4E30;
  Gunplay gun;
  gun.held = {{38866, kDuke, 0}, {38884, kBomb, 0}, {39008, kDuke, 9}, {39009, kBomb, 9}, {39026, kBomb, 0}, {39093, kDuke, 9}, {39095, kBomb, 9},
              {39112, kBomb, 0}, {39177, kDuke, 9}, {39309, kDuke, 0}};
  for (const int frame : {38984, 39068, 39153}) {
    GunShot shot;
    shot.frame = frame;
    shot.landed.after = 2;
    shot.landed.blast = 1;
    gun.shots.push_back(shot);
  }
  GunHands hands;
  hands.fps = 60;
  for (const double frame : {38984.0, 39008.0, 39010.0, 39025.0, 39026.0, 39094.0, 39111.0, 39112.0}) {
    const GunWish wish = GunWishAt(gun, frame, hands);
    CHECK(wish.weapon == kBomb && wish.has == kBomb && wish.place == kAtTheRightHand);
  }
  CHECK(GunWishAt(gun, 39180, hands).weapon == 0);   // after the last of them it is put away
  // From the throw until the next one is in it there is none in the hand to be seen.
  NextOfAStack next;
  CHECK(!BetweenTwoThrows(gun, 38983, 60, &next) && !BetweenTwoThrows(gun, 39026, 60, &next) && !BetweenTwoThrows(gun, 39180, 60, &next));
  CHECK(BetweenTwoThrows(gun, 38984, 60, &next) && next.weapon == kBomb && next.thrown == 38984 && next.until == 39026);
  CHECK(BetweenTwoThrows(gun, 39100, 60, &next) && next.thrown == 39068 && next.until == 39112);
  // A second at the back was put away, and so was one after a shot nobody followed.
  Gunplay away = gun;
  away.held = {{38884, kBomb, 0}, {39008, kBomb, 9}, {39068, kBomb, 0}};
  CHECK(!BetweenTwoThrows(away, 39010, 60, &next) && GunWishAt(away, 39010, hands).weapon == 0);
  Gunplay old = gun;
  for (GunShot& shot : old.shots) shot.landed = {};
  CHECK(!BetweenTwoThrows(old, 39010, 60, &next) && GunWishAt(old, 39010, hands).weapon == 0);
  // Another weapon comes into the hand: that is what it is told.
  Gunplay other = gun;
  other.held = {{38884, kBomb, 0}, {39008, kBomb, 9}, {39020, kDuke, 0}};
  CHECK(!BetweenTwoThrows(other, 39010, 60, &next));
}

int main() {
  InTheRightHandOnlyWhereItWas();
  TheSwitchesDoWhatTheySay();
  AnOldFilmPlaysAsBefore();
  AnOlderDirectorReadsTheWeapons();
  OddPlacesAreLeftOut();
  APlaceThatFlickersIsNone();
  AShotIsOfTheWeaponTheyHave();
  APistolDoesNotTakeTheRifle();
  DrawnIntoTheRightHand();
  OnlyWantedIsNotInTheHand();
  WhatHasComeIsInTheHand();
  AGunOfTheBackMayHangAtTheRightHand();
  APhoneInTheHandIsNoRifle();
  AChangeOfPlaceIsNotAnEmptyHand();
  WhatALookAtTheHandsIsOf();
  TheLastOfAStackIsWhatWasThrown();
  AThrowWithTheRifleOnTheBack();
  TheLastOfAStackOutOfASeat();
  AnOldFilmsLastThrowIsFound();
  TheNextWeaponIsKnownAhead();
  TheDeadLetGo();
  AGuardWhoFallsHasNoGunLater();
  TheNextOfAStackIsNoOtherWeapon();
  return test::Finish("gun_place_tests");
}
