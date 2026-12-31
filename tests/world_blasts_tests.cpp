// The explosions of a film, those that nobody in it throws told from those that somebody does, and each set off once as it plays
// (core/world_blasts.h).

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "core/puffs.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recording.h"
#include "core/take_gun.h"
#include "core/throw_watch.h"
#include "core/trim.h"
#include "core/walk_plan.h"
#include "core/weapon_names.h"
#include "core/world_blasts.h"

using namespace gta6d;

namespace {

constexpr double kTick = 1.0 / 60;
constexpr int kGrenade = 0, kSticky = 1, kCar = 5, kPump = 7, kRocket = 38;

RunningBlast Runs(uint64_t entry, uint32_t birth, int kind, float x, float size = 1) {
  RunningBlast one;
  one.entry = entry;
  one.birth = birth;
  one.kind = kind;
  one.at[0] = x;
  one.size = size;
  return one;
}

// --- told apart ----------------------------------------------------------------------------------

void EachIsSeenOnce() {
  BlastList list;
  CHECK(list.Look({Runs(1, 10, kCar, 0)}, 0) == 0 && list.all().empty());   // it ran before anybody looked
  RunningBlast moves = Runs(2, 20, kSticky, 5);
  CHECK(list.Look({Runs(1, 10, kCar, 0), moves}, kTick) == 1);
  for (int i = 2; i < 60; ++i) {   // it hangs on a car that rolls on
    moves.at[0] += 0.5f;
    CHECK(list.Look({moves}, i * kTick) == 0);
  }
  CHECK(list.all().size() == 1 && list.all()[0].blast.at[0] == 5 && std::fabs(list.all()[0].since - kTick) < 1e-9);
  // The game gives the place it kept the last one at to the next, which began later.
  CHECK(list.Look({Runs(2, 21, kSticky, 5)}, 1) == 1);
  // Not read in a tick or two, it is no other.
  CHECK(list.Look({}, 1.02) == 0 && list.Look({}, 1.04) == 0 && list.Look({Runs(2, 21, kSticky, 5)}, 1.06) == 0);
  CHECK(list.all().size() == 2);
  // Begun anew, what still runs is of before.
  list.Anew();
  CHECK(list.Look({Runs(2, 21, kSticky, 5)}, 1.1) == 0 && list.all().empty());
  CHECK(list.Look({Runs(2, 21, kSticky, 5), Runs(3, 30, kPump, 5)}, 1.12) == 1);
}

void WhatIsKeptOfARecording() {
  CHECK(KeptBlast(Runs(1, 1, kPump, 0)) && KeptBlast(Runs(1, 1, 13, 0)) && KeptBlast(Runs(1, 1, 14, 0)) && KeptBlast(Runs(1, 1, 67, 0)));
  for (const int kind : {12, 16, 19, 20, 46, 48, 49, -1, 68}) CHECK(!KeptBlast(Runs(1, 1, kind, 0)));
  RunningBlast echo = Runs(1, 1, kPump, 0);
  echo.echo = true;
  CHECK(!KeptBlast(echo));
  CHECK(!KeptBlast(Runs(1, 1, kPump, std::numeric_limits<float>::quiet_NaN())) && !KeptBlast(Runs(1, 1, kPump, 0, 0)));
}

OpenThrow Lost(const float* at) {
  OpenThrow one;
  one.at = at;
  one.gone = true;
  return one;
}

// Fails if a thrown thing is given the lowest kind near it, or one that a thing which was not thrown leaves.
void AThrowHasItsOwnKind() {
  const float at[3] = {10, 0, 0};
  BlastList list;
  list.Look({}, 0);
  list.Look({Runs(1, 1, kCar, 10.5f), Runs(2, 1, kPump, 10), Runs(3, 1, kRocket, 12)}, 1);
  const auto its = list.OfThrows({Lost(at)}, 1);
  CHECK(its[0] && its[0]->blast.kind == kRocket);
  CHECK(list.OfThrows({Lost(at)}, 1.1)[0] == nullptr);   // that one is taken, and the others are not thrown
  // One too far away, or long since seen.
  list.Look({Runs(4, 2, kGrenade, 17)}, 2);
  CHECK(list.OfThrows({Lost(at)}, 2)[0] == nullptr);
  list.Look({Runs(5, 3, kGrenade, 11)}, 3);
  CHECK(list.OfThrows({Lost(at)}, 3.7)[0] == nullptr);
}

// One that cannot be kept at first sight, as the hook sees it before it has begun, is judged again for as long as it runs, and comes
// out once more when it is right: from its first second, and with the place it has by then.
void OneIsJudgedAgainWhileItRuns() {
  const auto fit = [](const RunningBlast& blast) { return KeptBlast(blast) && blast.at[0] > 100; };   // near enough to the person
  const auto kept = [&](const BlastList& list, size_t fresh) {
    std::vector<BlastList::One> out;
    for (size_t i = list.all().size() - fresh; i < list.all().size(); ++i) {
      if (fit(list.all()[i].blast)) out.push_back(list.all()[i]);
    }
    return out;
  };
  RunningBlast unseen = Runs(1, 1, kGrenade, 200), nowhere = Runs(2, 1, kGrenade, 0), small = Runs(3, 1, kGrenade, 400, 0), echo = Runs(4, 1, kGrenade, 500);
  unseen.echo = echo.echo = true;
  BlastList list;
  list.Look({}, 0, fit);
  CHECK(list.Look({unseen, nowhere, small, echo}, 1, fit) == 4 && kept(list, 4).empty());
  CHECK(list.Look({unseen, nowhere, small, echo}, 1.1, fit) == 0);
  unseen.echo = false;
  unseen.at[0] = 210;
  nowhere.at[0] = 300;
  std::vector<BlastList::One> now = kept(list, list.Look({unseen, nowhere, small, echo}, 1.2, fit));
  CHECK(now.size() == 2 && list.all().size() == 4);
  if (now.size() == 2) {
    CHECK(now[0].blast.at[0] == 210 && now[1].blast.at[0] == 300 && now[0].since == 1 && now[0].again);
  }
  small.size = 1;
  CHECK(kept(list, list.Look({unseen, nowhere, small, echo}, 1.3, fit)).size() == 1);
  for (int i = 0; i < 50; ++i) CHECK(list.Look({unseen, nowhere, small, echo}, 1.4 + i * kTick, fit) == 0);   // each once, and the hidden one never
  // One that was fit is not asked again, nor is one that ran before anybody looked, or one that something thrown has by now.
  nowhere.at[0] = 0;
  CHECK(list.Look({nowhere}, 3, fit) == 0);
  nowhere.at[0] = 300;
  CHECK(list.Look({nowhere}, 3.1, fit) == 0);
  list.Anew();
  RunningBlast old = Runs(9, 1, kGrenade, 0);
  CHECK(list.Look({old}, 4, fit) == 0);
  old.at[0] = 300;
  CHECK(list.Look({old}, 4.1, fit) == 0);
  RunningBlast theirs = Runs(10, 1, kGrenade, 5);
  CHECK(list.Look({theirs}, 5, fit) == 1);
  const float at[3] = {5, 0, 0};
  CHECK(list.OfThrows({Lost(at)}, 5)[0] != nullptr);
  theirs.at[0] = 300;
  CHECK(list.Look({theirs}, 5.1, fit) == 0);
  CHECK(std::string(WhyNotKept(echo)) == "unseen" && *WhyNotKept(small) == 0 && *WhyNotKept(Runs(1, 1, kGrenade, 0, 0)) && *WhyNotKept(Runs(1, 1, 12, 0)));
}

// Put back before smoke went off, the film has none of it there yet.
void SmokeAheadOfThePlayheadGoes() {
  std::vector<WorldBlast> blasts;
  const auto put = [&](int frame, int kind, float x) {
    WorldBlast& one = blasts.emplace_back();
    one.frame = frame;
    one.kind = kind;
    one.at[0] = x;
  };
  put(26000, 13, 0);
  put(27120, 13, 10);
  put(27247, 13, 20);
  put(27390, 13, 30);
  put(27652, 13, 40);
  put(27300, kGrenade, 50);
  std::vector<RunningBlast> running;
  for (int i = 0; i < 6; ++i) running.push_back(Runs(static_cast<uint64_t>(i + 1), 1, i == 5 ? kGrenade : 13, 10.0f * static_cast<float>(i) + 0.5f));
  running.push_back(Runs(20, 1, 13, 80));   // a stranger's
  using Is = std::vector<size_t>;
  CHECK(CloudsAhead(blasts, 26700, 60, running) == (Is{1, 2, 3, 4}));
  CHECK(CloudsAhead(blasts, 27300, 60, running) == (Is{0, 3, 4}));   // the first is 21.7 s old there
  CHECK(CloudsAhead(blasts, 27700, 60, running) == Is{0} && CloudsAhead(blasts, 27700, 60, {}).empty() && CloudsAhead({}, 0, 60, running).empty());
  // Two at one place: one of them stands there.
  put(26650, 13, 10);
  CHECK(CloudsAhead(blasts, 26700, 60, running) == (Is{2, 3, 4}));
}

// The one a vehicle gives that is hit by a grenade launcher's round, 0.12 to 0.15 s after it, is that vehicle's.
void AVehicleThatIsHitHasItsOwn() {
  constexpr int kHit = 57;
  CHECK(VehiclesBlast(kHit) && !ThrownBlast(kHit) && KeptBlast(Runs(1, 1, kHit, 0)));
  RecordedBlast blast;
  blast.seconds = 2;
  blast.kind = kHit;
  FilmsOwnBlast wreck;
  wreck.frame = 121;
  wreck.at[0] = 3;
  CHECK(BlastsNobodyThrew({blast}, {wreck}, 60, 0).empty() && BlastsNobodyThrew({blast}, {}, 60, 0).size() == 1);
}

void EachThrowHasTheNearest() {
  const float a[3] = {0, 0, 0}, b[3] = {4, 0, 0};
  BlastList list;
  list.Look({}, 0);
  list.Look({Runs(1, 1, kGrenade, 3.5f), Runs(2, 1, kGrenade, 1)}, 1);
  const auto its = list.OfThrows({Lost(a), Lost(b)}, 1);
  CHECK(its[0] && its[1] && its[0]->blast.entry == 2 && its[1]->blast.entry == 1);
  // The one it blew up with itself counts before a nearer one.
  RunningBlast own = Runs(3, 2, kGrenade, 5);
  own.object = 77;
  list.Look({own, Runs(4, 2, kGrenade, 0)}, 2);
  OpenThrow known = Lost(a);
  known.object = 77;
  const auto mine = list.OfThrows({known}, 2);
  CHECK(mine[0] && mine[0]->blast.entry == 3);
}

// One that flies past another's explosion does not end in it, nor does what lies near take the one of what still flies.
void OneThatFliesPastIsNotOver() {
  const float flies_at[3] = {0, 0, 0}, lies_at[3] = {4, 0, 0};
  OpenThrow flies, lies;
  flies.at = flies_at;
  lies.at = lies_at;
  lies.lies = true;
  BlastList list;
  list.Look({}, 0);
  list.Look({Runs(1, 1, kGrenade, 1)}, 1);
  CHECK(!list.OfThrows({flies, lies}, 1)[0] && !list.OfThrows({flies, lies}, 1.4)[1]);
  flies.gone = true;   // a tick later the game has it no more: it was its own
  const auto its = list.OfThrows({flies, lies}, 1.45);
  CHECK(its[0] && !its[1]);
  // What stays there while it burns or smokes has it after a moment.
  list.Look({Runs(2, 2, 13, 4)}, 2);
  CHECK(!list.OfThrows({OpenThrow{}, lies}, 2)[1] && list.OfThrows({OpenThrow{}, lies}, 2.35)[1]);
}

// Three grenades, one thrown every 0.7 s, each 3.5 s in the air and on the ground, 2 m apart: as the recorder follows them.
void ThreeInARowAreThree() {
  struct Thrown {
    ThrowWatch watch;
    double at;
    float x;
  };
  std::vector<Thrown> throws;
  for (int i = 0; i < 3; ++i) throws.push_back({ThrowWatch(1 + i * 0.7), 1 + i * 0.7, 20 + 2.0f * static_cast<float>(i)});
  BlastList list;
  for (int tick = 0; tick < 700; ++tick) {
    const double now = tick * kTick;
    std::vector<RunningBlast> running;
    std::vector<OpenThrow> open(3);
    float at[3][3] = {};
    for (size_t i = 0; i < 3; ++i) {
      const double age = now - throws[i].at;
      const bool there = age > 0.1 && age < 3.5;
      at[i][0] = throws[i].x - (age < 1.5 ? static_cast<float>(1.5 - age) * 10 : 0.0f);
      if (age >= 3.5 && age < 3.9) running.push_back(Runs(100 + i % 2, static_cast<uint32_t>(i), kGrenade, throws[i].x + 0.2f));
      if (age >= 3.52 && age < 4.2) running.push_back(Runs(200 + i, static_cast<uint32_t>(i), kCar, throws[i].x + 0.1f));   // and a car beside it
      if (now < throws[i].at) continue;
      throws[i].watch.Look(now, there ? at[i] : nullptr, nullptr);
      open[i].at = throws[i].watch.last();
      open[i].gone = throws[i].watch.gone();
      open[i].lies = throws[i].watch.lies();
      if (throws[i].watch.over()) open[i] = OpenThrow{};
    }
    list.Look(running, now);
    const auto its = list.OfThrows(open, now);
    for (size_t i = 0; i < 3; ++i) {
      if (!its[i]) continue;
      ThrowWatch::Blast blast;
      blast.seconds = its[i]->since;
      std::copy_n(its[i]->blast.at, 3, blast.at);
      blast.kind = its[i]->blast.kind;
      throws[i].watch.Look(now, nullptr, &blast);
    }
  }
  for (const Thrown& one : throws) {
    CHECK(one.watch.over() && one.watch.landed().blast == kGrenade);
    CHECK(std::fabs(one.watch.landed().after - 3.5f) < 0.03f && std::fabs(one.watch.landed().at[0] - one.x - 0.2f) < 0.01f);
  }
}

void WhatTheFilmAskedForIsItsOwn() {
  const float at[3] = {10, 0, 0};
  BlastList list;
  list.Look({}, 0);
  list.Asked(kPump, at);
  list.Look({Runs(1, 1, kPump, 10), Runs(2, 1, kPump, 11)}, kTick);
  CHECK(list.all().size() == 2 && list.all()[0].ours && !list.all()[1].ours);   // the second is the game's: one was asked for
  CHECK(list.Claim(kPump, at, kChainWithin) && !list.Claim(kPump, at, kChainWithin));
  CHECK(!list.Claim(kGrenade, at, kChainWithin));
  // Nor does something thrown go off with it.
  list.Asked(kGrenade, at);
  list.Look({Runs(3, 2, kGrenade, 10)}, 2 * kTick);
  CHECK(!list.OfThrows({Lost(at)}, 2 * kTick)[0]);
  // A vehicle that the film blows up: whatever it goes up with, a little way off.
  list.Asked(BlastList::kAnyVehicles, at);
  list.Look({Runs(4, 3, 45, 14)}, 3 * kTick);
  CHECK(list.all().back().ours);
  // One that did not come within a few ticks takes no later one.
  list.Asked(kPump, at);
  for (int i = 4; i < 20; ++i) list.Look({}, i * kTick);
  list.Look({Runs(5, 4, kPump, 10)}, 20 * kTick);
  CHECK(!list.all().back().ours && list.Claim(kPump, at, kChainWithin));
  // Another one of the same kind elsewhere is not it.
  list.Look({Runs(6, 5, kPump, 20)}, 21 * kTick);
  CHECK(!list.Claim(kPump, at, kChainWithin));
  // While the world stands, as between the pictures of a video, it is waited for on.
  list.Asked(kPump, at);
  for (int i = 0; i < 50; ++i) list.Look({}, 21 * kTick);
  list.Look({Runs(8, 7, kPump, 10)}, 22 * kTick);
  CHECK(list.all().back().ours);
}

// The pump the film sets off has one of its own, which the game hides beside the film's. It is not that of the pump next to it.
void AHiddenOneIsNotTheNextPumps() {
  const float at[3] = {10, 0, 0}, beside[3] = {13, 0, 0}, here[3] = {10.5f, 0, 0};
  const auto hidden = [](uint64_t entry, float x) {
    RunningBlast one = Runs(entry, 1, kPump, x);
    one.echo = true;
    return one;
  };
  BlastList list;
  list.Look({}, 0);
  list.Asked(kPump, at);
  list.Look({Runs(1, 1, kPump, 10), hidden(2, 10.5f)}, kTick);
  CHECK(!list.Claim(kPump, beside, kChainWithin) && list.Claim(kPump, here, kChainWithin));
  // One that went up beside another, and is hidden for that, is it all the same; one that is seen comes first, though it is farther.
  list.Look({hidden(3, 13.5f), Runs(4, 1, kPump, 15)}, 2 * kTick);
  CHECK(list.Claim(kPump, beside, kChainWithin) && list.all().back().taken && list.Claim(kPump, beside, kChainWithin) && !list.Claim(kPump, beside, kChainWithin));
}

// The rocket of somebody in the film hits a car, and then one of somebody who is not in it: the first is not the second's. Fails if
// one that only somebody sets off is taken for the game's own doing, or a pump the next one set off is set once more.
void TheFilmsRocketIsNotAStrangers() {
  WorldBlast one;
  one.at[0] = 12;
  BlastList list;
  list.Look({}, 0);
  list.Look({Runs(1, 1, kRocket, 10), Runs(2, 1, kGrenade, 11), Runs(3, 1, kPump, 13), Runs(4, 1, kSticky, 13)}, kTick);
  for (const int kind : {0, 13, 21, 37, 38, 40}) {   // 13: the smoke of a grenade, of the hand or of a launcher
    one.kind = kind;
    CHECK(SomebodysBlast(kind) && !list.WentOffByItself(one));
  }
  for (const int kind : {kPump, kSticky}) {
    one.kind = kind;
    CHECK(!SomebodysBlast(kind) && list.WentOffByItself(one) && !list.WentOffByItself(one));
  }
  for (const int kind : {kNoBlast, 2, 3, kCar, 6, 53}) CHECK(!SomebodysBlast(kind));
}

// --- which of them the film has to set off -----------------------------------------------------------

RecordedBlast Seen(double seconds, int kind, float x) {
  RecordedBlast one;
  one.seconds = seconds;
  one.kind = kind;
  one.at[0] = x;
  return one;
}
FilmsOwnBlast Own(double frame, int kind, float x) {
  FilmsOwnBlast one;
  one.frame = frame;
  one.kind = kind;
  one.at[0] = x;
  return one;
}

void WhatTheFilmHasAnywayIsLeftOut() {
  // A grenade at a pump: the grenade goes, the pump stays; a second grenade that somebody threw who is not in the film stays.
  auto left = BlastsNobodyThrew({Seen(2, kGrenade, 0), Seen(2.05, kPump, 1), Seen(2.1, kGrenade, 2)}, {Own(120, kGrenade, 0)}, 60, 7);
  CHECK(left.size() == 2 && left[0].kind == kPump && left[1].kind == kGrenade && left[1].at[0] == 2 && left[0].by == 7);
  CHECK(left[0].frame == 123 && left[1].frame == 126);
  // A car that goes up in the film, seen as a wreck a little later; one that is not in it keeps its explosion.
  left = BlastsNobodyThrew({Seen(3, kCar, 0), Seen(3, kCar, 30)}, {Own(182, kNoBlast, 2)}, 60, 0);
  CHECK(left.size() == 1 && left[0].at[0] == 30);
  // One vehicle has one explosion, and a pump beside it is none.
  left = BlastsNobodyThrew({Seen(3, kCar, 0), Seen(3.1, kCar, 3), Seen(3, kPump, 1)}, {Own(182, kNoBlast, 0)}, 60, 0);
  CHECK(left.size() == 2);
  // What a vehicle blew up with that is no kind of a vehicle known.
  RecordedBlast strange = Seen(3, 63, 0);
  strange.vehicle = true;
  CHECK(BlastsNobodyThrew({strange}, {Own(182, kNoBlast, 0)}, 60, 0).empty());
  // Another time, another place, another kind.
  CHECK(BlastsNobodyThrew({Seen(2, kGrenade, 0)}, {Own(200, kGrenade, 0)}, 60, 0).size() == 1);
  CHECK(BlastsNobodyThrew({Seen(2, kGrenade, 0)}, {Own(120, kGrenade, 9)}, 60, 0).size() == 1);
  CHECK(BlastsNobodyThrew({Seen(2, kGrenade, 0)}, {Own(120, kSticky, 0)}, 60, 0).size() == 1);
  // Two in one moment are two; one from before the recording is none.
  left = BlastsNobodyThrew({Seen(1, kPump, 0), Seen(1, kPump, 5), Seen(-1, kPump, 0)}, {}, 30, 0);
  CHECK(left.size() == 2 && left[0].frame == 30 && left[1].frame == 30);
}

GunSample Shoots(double seconds, uint32_t weapon, float x) {
  GunSample sample;
  sample.seconds = seconds;
  sample.shooting = sample.has_at = sample.has_from = true;
  sample.at[0] = x + 500;   // at the sky
  sample.from[0] = x;
  sample.weapon = weapon;
  return sample;
}
// A throw that the recorder followed for `after` seconds, to `x`: until it went off, or, with kNoBlast, until it was lost.
GunSample Threw(double seconds, uint32_t weapon, int blast, float x, double after) {
  GunSample sample = Shoots(seconds, weapon, 0);
  sample.landed.at[0] = x;
  sample.landed.after = static_cast<float>(after);
  sample.landed.blast = blast;
  return sample;
}
constexpr uint32_t kRocketLauncher = 0x1FEF3CBD, kGrenadeLauncher = 0x7115D13A, kBullhead = 0x9C7767FE, kBoomer = 0x9A605B86;
constexpr uint32_t kFrag = 0xC24E18BF, kStickyBomb = 0x25EAE03C, kMolotov = 0x517AB3F0, kFlash = 0x82ACE2D4, kGun = 0xD1882243;
constexpr int kFire = 2;

// The shot that a recording of these people makes, at 60 frames a second.
Shot ShotOf(const std::vector<std::vector<GunSample>>& people, const std::vector<RecordedBlast>& blasts) {
  Shot shot;
  std::vector<FilmsOwnBlast> films;
  for (const std::vector<GunSample>& ticks : people) {
    Item& actor = shot.items.emplace_back();
    actor.id = 2 + static_cast<int>(shot.items.size());
    actor.kind = ItemKind::Actor;
    actor.gun = GunplayOf(ticks, 60, {});
    AddThrown(actor.gun, 60, &films);
  }
  shot.blasts = BlastsNobodyThrew(blasts, films, 60, 3);
  return shot;
}

// Fails if an explosion is taken out of the film for something it fires or throws that nobody saw go off: the game makes no rocket and
// no grenade for it, and there would be none.
void WhatNobodySawGoOffStaysInTheFilm() {
  for (const uint32_t weapon : {kRocketLauncher, kGrenadeLauncher, kBullhead, kBoomer, kFrag, kStickyBomb, kMolotov, kFlash}) {
    for (const int kind : {0, 1, 2, 3, 21, 37, 38, 40, 53}) {
      const Shot shot = ShotOf({{Shoots(1, weapon, 0)}}, {Seen(2, kind, 20)});
      CHECK(shot.blasts.size() == 1 && shot.blasts[0].frame == 120 && shot.blasts[0].kind == kind && shot.blasts[0].at[0] == 20);
    }
  }
  // One that was lost in the air, and went off where nobody followed it any more.
  const Shot lost = ShotOf({{Threw(1, kFrag, kNoBlast, 18, 1.4)}}, {Seen(4.5, kGrenade, 20)});
  CHECK(lost.blasts.size() == 1 && lost.blasts[0].frame == 270 && AllBlasts(lost, 60).size() == 1);
  // One that is known to be somebody's grenade is theirs, and the launcher's beside it stays.
  const Shot both = ShotOf({{Threw(0.5, kFrag, kGrenade, 20, 2), Shoots(1, kGrenadeLauncher, 0)}},
                           {Seen(2.5, kGrenade, 20), Seen(3, kGrenade, 22)});
  CHECK(both.blasts.size() == 1 && both.blasts[0].frame == 180 && AllBlasts(both, 60).size() == 2);
}

// The smoke launcher's round smokes so long after the shot. One nobody saw smoke does so where it was aimed; one that was seen is not
// there twice, nor is another gun's.
// The round of a shot whose way nobody saw. Fails if it does not leave the gun, does not come to where the smoke is, goes straight or
// back, or is gone before the smoke is there.
void TheLaunchersRoundFlies() {
  const float from[3] = {-951, 10.2f, 1255}, to[3] = {-914.6f, 2.4f, 1266};
  const Landed way = LaunchedFlight(from, to);
  float at[3], turn[3], last = 0;
  CHECK(FlightAt(way, 0, at, turn) && std::fabs(at[0] - from[0]) < 0.01f && std::fabs(at[1] - from[1]) < 0.01f);
  for (float t = 0; t < 1.0f; t += 0.02f) {
    CHECK(FlightAt(way, t, at, turn));
    const float gone = at[0] - from[0], straight = from[1] + (to[1] - from[1]) * gone / (to[0] - from[0]);
    CHECK(gone >= last - 0.001f && at[1] >= straight - 0.01f);
    last = gone;
  }
  CHECK(FlightAt(way, 0.5f, at, turn) && at[1] > from[1] + (to[1] - from[1]) * 0.5f);
  CHECK(FlightAt(way, static_cast<float>(kSmokeAfterTheShot), at, turn) && std::fabs(at[0] - to[0]) < 0.01f && std::fabs(at[1] - to[1]) < 0.01f);
}

void ItsRoundSmokes() {
  const float from[3] = {-951, 10.2f, 1255}, to[3] = {-914.6f, 2.4f, 1266};
  const Landed way = LaunchedFlight(from, to);
  std::vector<Puff> puffs;
  RoundPuffs(way, 100, -0.1, &puffs);
  CHECK(puffs.empty());
  RoundPuffs(way, 100, 0, &puffs);
  CHECK(puffs.size() == 2 && puffs[0].key == 100 && puffs[0].kind == PuffKind::MuzzleSmoke && puffs[0].at[0] > from[0] + 0.2f &&
        puffs[0].at[0] < from[0] + 1.0f && puffs[1].key == 101 && puffs[1].kind == PuffKind::RoundTrail);
  size_t most = 0;
  for (double t = 0; t < 3; t += 0.02) {
    puffs.clear();
    RoundPuffs(way, 100, t, &puffs);
    most = std::max(most, puffs.size());
    float at[3], turn[3];
    CHECK(FlightAt(way, static_cast<float>(t), at, turn));
    std::set<int> keys;
    // None is ahead of the round.
    for (const Puff& one : puffs) CHECK(keys.insert(one.key).second && one.key >= 100 && one.key < 100 + kRoundPuffs && (one.key == 100 || one.at[0] <= at[0] + 0.01f));
    CHECK(t < 2 || puffs.empty());
  }
  CHECK(most >= 4);
  Front front;
  front.half = 3;
  front.push[0] = -12;
  front.along[0] = 0;
  front.along[1] = 1;
  puffs.clear();
  FrontDust(front, 5, -0.01, &puffs);
  FrontDust(front, 5, 1.0, &puffs);
  CHECK(puffs.empty());
  FrontDust(front, 5, 0.5, &puffs);
  CHECK(puffs.size() == static_cast<size_t>(kFrontPuffs) && puffs[0].key == 5 && puffs[0].kind == PuffKind::Dust &&
        puffs[2].at[0] < -1 && puffs[0].at[2] < -2.9f && puffs[kFrontPuffs - 1].at[2] > 2.9f);
}

void TheLaunchersSmokeIsThere() {
  Shot shot = ShotOf({{Shoots(1, kBoomer, 5), Shoots(2, kBoomer, 9), Shoots(3, kGun, 5)}}, {Seen(6.45, 13, 9)});
  const std::vector<WorldBlast> all = AllBlasts(shot, 60);
  CHECK(all.size() == 2 && all[0].frame == 387 && all[1].kind == 13 && all[1].by == 3);
  CHECK(std::abs(all[1].frame - static_cast<int>(std::lround((1 + kSmokeAfterTheShot) * 60))) <= 1);
  shot.items[0].hidden = true;
  CHECK(AllBlasts(shot, 60).size() == 1);
}

// What an actor threw is set off for them, where and when it went off; of one who is hidden nothing is.
void WhatIsThrownIsTheThrowers() {
  Shot shot = ShotOf({{Shoots(1, kGun, 0)}, {Threw(2, kMolotov, kFire, 15, 0.8), Threw(3, kFrag, kNoBlast, 9, 2)}},
                     {Seen(2.8, kFire, 15), Seen(4, kPump, 40)});
  std::vector<WorldBlast> all = AllBlasts(shot, 60);
  CHECK(all.size() == 2 && all[0].kind == kPump && all[1].kind == kFire && all[1].by == 4);
  CHECK(all[1].frame == 168 && all[1].at[0] == 15 && all[1].size == 1);
  shot.items[1].hidden = true;
  CHECK(AllBlasts(shot, 60).size() == 1);
  shot.items[1].hidden = false;
  shot.items[1].kind = ItemKind::Prop;
  CHECK(AllBlasts(shot, 60).size() == 1);
  // A film that has a rocket's explosion with its shot.
  const Shot rocket = ShotOf({{Threw(2, kRocketLauncher, kRocket, 60, 0.8)}}, {Seen(2.8, kRocket, 60)});
  all = AllBlasts(rocket, 60);
  CHECK(rocket.blasts.empty() && all.size() == 1 && all[0].kind == kRocket && all[0].frame == 168);
}

// Every weapon there is: fails if the film has the game make a grenade that none of its hands has, or a rocket for a launcher that is
// not in the hand. The game would keep a weapon of it for good each time.
void NothingIsThrownForAFilm() {
  std::ifstream file("data/weapons.txt", std::ios::binary);
  CHECK(file.good());
  const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  int thrown = 0, launchers = 0, others = 0;
  for (const std::string& path : ParseWeaponList(text)) {
    uint32_t weapon = 0;
    WeaponName name;
    CHECK(CityWeapon(path, &weapon) && ParseWeapon(path, &name));
    const bool throws = name.group == WeaponGroup::Thrown;
    const bool fires_one = name.title == "Arras Bullhead" || name.title == "Deever Tech GLR40" || name.title == "Hauners H-AT" ||
                           name.title == "Hillinger Boomer";
    CHECK(HowToShoot(weapon, throws, weapon) == (throws ? ShotBy::kNothing : ShotBy::kGun));
    for (const uint32_t other : {0u, kUnarmedWeapon, kGun ^ 1u}) {
      CHECK(HowToShoot(weapon, throws, other) == (throws || fires_one ? ShotBy::kNothing : ShotBy::kBullet));
    }
    ++(throws ? thrown : fires_one ? launchers : others);
  }
  CHECK(thrown == 4 && launchers == 4 && others > 90);
  CHECK(HowToShoot(0x12345678u, false, kGun) == ShotBy::kBullet);   // one that is not in the list
}

// --- in the shot -------------------------------------------------------------------------------------

BodySample At(double seconds, float x) {
  BodySample sample;
  sample.seconds = seconds;
  sample.place = {x, 0, 0};
  return sample;
}
Recording AWalk(double seconds) {
  Recording recording;
  recording.seconds = seconds;
  for (int i = 0; i <= static_cast<int>(seconds * 30); ++i) recording.body.push_back(At(9 + i / 30.0, static_cast<float>(i) * 0.05f));
  return recording;
}
GunSample Throws(double seconds, int blast, float x, double after) {
  GunSample sample;
  sample.seconds = seconds;
  sample.shooting = true;
  sample.has_at = true;
  sample.at[0] = x;
  sample.weapon = 0xA0973D5Eu;
  sample.landed.at[0] = x;
  sample.landed.after = static_cast<float>(after);
  sample.landed.blast = blast;
  return sample;
}

void ARecordingBringsThem() {
  Document doc(GameFilm());
  const std::string before = FilmToText(doc.film());
  Recording recording = AWalk(6);
  recording.gun = {Throws(1, kGrenade, 20, 3)};
  recording.blasts = {Seen(4, kGrenade, 20), Seen(4.1, kPump, 22), Seen(5, kPump, 26)};
  const Recorded made = AddRecordedWalk(&doc, 0, "player_two", "You", "", recording, MeasuredGaits());
  const int fps = doc.film().fps;
  CHECK(made.item != 0 && doc.shot().blasts.size() == 2);
  CHECK(doc.shot().blasts[0].kind == kPump && doc.shot().blasts[0].frame == std::lround(4.1 * fps) && doc.shot().blasts[0].by == made.item);
  // The same actor recorded anew has the new recording's, and no more those of the old one.
  Recording again = AWalk(6);
  again.blasts = {Seen(2, 15, 3)};
  AddRecordedWalk(&doc, made.item, "player_two", "You", "", again, MeasuredGaits());
  CHECK(doc.shot().blasts.size() == 1 && doc.shot().blasts[0].kind == 15);
  CHECK(doc.Undo() && doc.shot().blasts.size() == 2);
  // Gone with the actor, back with it; hidden it changes nothing.
  Item* hidden = doc.EditItem(made.item, "Hide");
  hidden->hidden = true;
  CHECK(HasBlast(doc.shot(), doc.shot().blasts[0]));
  CHECK(doc.RemoveItem(made.item, "Remove") && !HasBlast(doc.shot(), doc.shot().blasts[0]));
  CHECK(FilmToText(doc.film()).find("world_blasts") == std::string::npos);
  CHECK(doc.Undo() && HasBlast(doc.shot(), doc.shot().blasts[0]));
  // One step with the take.
  CHECK(doc.Undo() && doc.Undo() && doc.shot().blasts.empty() && FilmToText(doc.film()) == before);
}

// The person's rocket, and one of somebody of the street who is in the film too: each has its explosion, whoever fired it.
void ARecordedRocketKeepsItsExplosion() {
  Document doc(GameFilm());
  const std::string empty = FilmToText(doc.film());
  Recording recording = AWalk(6);
  recording.gun = {Shoots(1, kRocketLauncher, 0)};
  recording.blasts = {Seen(2, kRocket, 60), Seen(2.1, kPump, 62), Seen(4, kRocket, 80)};
  OtherTrack other;
  other.key = 4;
  other.kit = "a_m_test";
  for (int i = 0; i <= 150; ++i) {
    OtherSample sample;
    sample.body = At(9 + i / 30.0, 5 + static_cast<float>(i) * 0.05f);
    other.samples.push_back(sample);
  }
  other.gun = {Shoots(3, kRocketLauncher, 0)};
  recording.others = {other};
  const Recorded made = AddRecordedWalk(&doc, 0, "player_two", "You", "", recording, MeasuredGaits());
  CHECK(made.item != 0 && made.others.size() == 1 && doc.shot().blasts.size() == 3);
  const std::string text = FilmToText(doc.film());
  Film back;
  std::string error;
  CHECK(FilmFromText(text, &back, &error) && FilmToText(back) == text);
  const std::vector<WorldBlast> all = AllBlasts(back.shots[0], back.fps);
  CHECK(all.size() == 3 && all[0].kind == kRocket && all[1].kind == kPump && all[2].kind == kRocket);
  CHECK(all[0].frame == 2 * back.fps && all[0].at[0] == 60 && all[2].frame == 4 * back.fps && all[2].at[0] == 80);
  CHECK(doc.Undo() && FilmToText(doc.film()) == empty);
}

// Recorded anew with the other lead at the front: what the first take's one brought goes, whoever plays them now.
void TheOtherLeadsTakeBringsItsOwn() {
  Document doc(GameFilm());
  const auto drive = [&](int item, const char* kit, const char* beside, std::vector<RecordedBlast> blasts) {
    Recording recording;
    recording.seconds = 5;
    for (int i = 0; i <= 150; ++i) recording.car.push_back(At(500 + i / 30.0, static_cast<float>(i) * 0.3f));
    if (!blasts.empty()) {
      RecordedDoor door;
      door.id = 77;
      door.samples = {{1, 0}, {2, 1}};
      recording.doors = {door};
    }
    recording.blasts = std::move(blasts);
    if (beside) {
      OtherTrack with;
      with.key = 3;
      with.kit = beside;
      with.with = true;
      for (int i = 0; i <= 150; ++i) {
        OtherSample sample;
        sample.body = At(500 + i / 30.0, static_cast<float>(i) * 0.3f + 2);
        with.samples.push_back(sample);
      }
      recording.others = {with};
    }
    RecordedDriver driver;
    driver.kit = kit;
    return AddRecordedDrive(&doc, item, "gauntlet", "Car", "", recording, MeasuredGaits(), &driver);
  };
  const Recorded first = drive(0, "player_two", nullptr, {Seen(2, kPump, 60)});
  CHECK(first.driver != 0 && doc.shot().blasts.size() == 1 && doc.shot().blasts[0].by == first.driver && doc.shot().doors.size() == 1);
  CHECK(doc.shot().blasts[0].ride == first.item);
  const WorldBlast had = doc.shot().blasts[0];
  const Recorded again = drive(first.item, "player_one", "player_two", {});
  CHECK(again.item == first.item && again.driver != first.driver && again.others.size() == 1 && again.others[0] == first.driver);
  CHECK(doc.shot().blasts.empty() && doc.shot().doors.empty());
  CHECK(doc.Undo() && doc.shot().doors.size() == 1 && doc.shot().blasts.size() == 1 && doc.shot().blasts[0].by == had.by && doc.shot().blasts[0].frame == had.frame);
  // One the person dressed stays in the film without anything to do: what the take brought goes all the same.
  doc.EditItem(first.driver, "Dress")->custom = true;
  const Recorded alone = drive(first.item, "player_one", nullptr, {});
  const auto& items = doc.shot().items;
  CHECK(alone.driver != first.driver && std::any_of(items.begin(), items.end(), [&](const Item& one) { return one.id == first.driver; }));
  CHECK(doc.shot().blasts.empty());
  // ... and those of the walks of somebody who is put out of the seat but walks elsewhere in the film stay; that of their drive goes.
  Item* walks = doc.EditItem(first.driver, "Walk");
  walks->rides = first.item;
  walks->seat = 0;
  walks->walks.emplace_back().start = 400;
  std::vector<WorldBlast> put(4, had);
  put[0].by = put[0].ride = put[1].ride = put[2].ride = 0;
  put[2].by = alone.driver;
  doc.EditShot("Put")->blasts = put;
  drive(first.item, "player_one", nullptr, {});
  CHECK(doc.shot().blasts.size() == 2 && doc.shot().blasts[0].by == 0 && doc.shot().blasts[1].by == first.driver && doc.shot().blasts[1].ride == 0);
}

// Of a drive: the car that goes up in it has its own, one it passes that is not in the film has not.
void ADriveKeepsWhatIsNotItsCar() {
  Document doc(GameFilm());
  Recording recording;
  recording.seconds = 5;
  for (int i = 0; i <= 150; ++i) recording.car.push_back(At(500 + i / 30.0, static_cast<float>(i) * 0.3f));
  recording.car_blown = 504;
  recording.blasts = {Seen(3.95, kCar, 36), Seen(2, kCar, 60), Seen(2, kPump, 62)};
  RecordedDriver driver;
  driver.kit = "player_two";
  const Recorded made = AddRecordedDrive(&doc, 0, "gauntlet", "Car", "", recording, MeasuredGaits(), &driver);
  CHECK(made.item != 0 && made.driver != 0 && doc.shot().blasts.size() == 2);
  for (const WorldBlast& one : doc.shot().blasts) CHECK(one.at[0] >= 60 && one.by == made.driver);
}

void TheFileHasThem() {
  Film film = GameFilm();
  Shot& shot = film.shots[0];
  Item actor;
  actor.id = 40;
  actor.kind = ItemKind::Actor;
  shot.items.push_back(actor);
  WorldBlast one;
  one.frame = 12;
  one.kind = kPump;
  one.at[0] = 1.5f;
  one.at[1] = -2;
  one.at[2] = 3000.25f;
  one.size = 0.5f;
  one.by = 40;
  WorldBlast two = one;   // in the same frame
  two.at[0] = 4;
  two.by = 0;
  WorldBlast gone = one;
  gone.by = 41;   // nobody of that number
  shot.blasts = {one, two, gone};
  const std::string before = FilmToText(film);
  Item car;
  car.id = 42;
  car.kind = ItemKind::Vehicle;
  shot.items.push_back(car);
  one.frame = 20;
  one.ride = 42;
  gone = one;
  gone.ride = 43;
  shot.blasts.push_back(one);
  shot.blasts.push_back(gone);
  const std::string text = FilmToText(film);
  Film back;
  std::string error;
  // Seven numbers, as it always was, and an eighth for one of a ride alone.
  const auto numbers = [](const std::string& file) {
    std::vector<int> counts;
    const size_t list = file.find('[', file.find("\"world_blasts\""));
    for (size_t at = file.find('[', list + 1); file[file.find_first_not_of(" \r\n\t,", at)] == '['; at = file.find(']', at) + 1) {
      at = file.find('[', at);
      counts.push_back(1 + static_cast<int>(std::count(file.begin() + static_cast<std::ptrdiff_t>(at), file.begin() + static_cast<std::ptrdiff_t>(file.find(']', at)), ',')));
    }
    return counts;
  };
  CHECK(numbers(before) == (std::vector<int>{7, 7}) && numbers(text) == (std::vector<int>{7, 7, 8}));
  CHECK(FilmFromText(text, &back, &error));
  const std::vector<WorldBlast>& read = back.shots[0].blasts;
  CHECK(read.size() == 3 && read[0].ride == 0 && read[1].ride == 0 && read[2].frame == 20 && read[2].by == 40 && read[2].ride == 42);
  CHECK(read.size() == 3 && read[0].frame == 12 && read[0].kind == kPump && read[0].at[0] == 1.5f && read[0].at[2] == 3000.25f && read[0].size == 0.5f &&
        read[0].by == 40 && read[1].at[0] == 4 && read[1].by == 0);
  CHECK(FilmToText(back) == text);
  // What cannot be is refused, and the rest is read.
  const size_t at = text.find("\"world_blasts\"");
  const size_t from = text.find('[', at);
  size_t to = from, depth = 0;
  do {
    depth += text[to] == '[' ? 1 : 0;
    depth -= text[to] == ']' ? 1 : 0;
    ++to;
  } while (depth > 0);
  const std::string odd = text.substr(0, from) +
                          "[[5, 68, 0, 0, 0, 1, 0], [5, -1, 0, 0, 0, 1, 0], [5, 7.5, 0, 0, 0, 1, 0], [-1, 7, 0, 0, 0, 1, 0], [5, 7, 1e300, 0, 0, 1, 0], "
                          "[5, 7, 0, 0, 0, 0, 0], [5, 7, 0, 0, 0, 21, 0], [5, 7, 0, 0, 0, 1], [5, 7, 0, 0, 0, 1, 99], \"x\", [9, 7, 0, 0, 0, 1, 0], [6, 7, 0, 0, 0, 1, 0], [5, 7, 0, 0, 0, 1, 0, 43], [5, 7, 0, 0, 0, 1, 0, -1], [5, 7, 0, 0, 0, 1, 0, 42.5], "
                          "[5, 7, 0, 0, 0, 1, 0, 40], [5, 7, 0, 0, 0, 1, 0, 42, 0], [7, 7, 0, 0, 0, 1, 40, 42]]" +
                          text.substr(to);
  CHECK(FilmFromText(odd, &back, &error) && back.shots[0].blasts.size() == 3);
  CHECK(back.shots[0].blasts[0].frame == 6 && back.shots[0].blasts[1].frame == 7 && back.shots[0].blasts[2].frame == 9);
}

Walk ATake(const char* name, int start, double seconds) {
  Walk walk;
  walk.start = start;
  walk.name = name;
  for (int i = 0; i <= static_cast<int>(seconds * 30); ++i) {
    BodyKey key;
    key.seconds = static_cast<float>(i / 30.0);
    key.place = {static_cast<float>(i) * 0.05f, 0, static_cast<float>(start)};
    walk.take.push_back(key);
  }
  return walk;
}
WorldBlast Put(int frame, int by, int kind = kPump) {
  WorldBlast one;
  one.frame = frame;
  one.by = by;
  one.kind = kind;
  return one;
}

void TheyGoWithTheirTake() {
  constexpr int kFps = 60;
  const std::vector<Walk> was = {ATake("one", 100, 4), ATake("two", 500, 2)};
  std::vector<WorldBlast> blasts = {Put(50, 0), Put(150, 3), Put(150, 4), Put(520, 3)};
  std::vector<Walk> now = {ATake("one", 100, 4), was[1]};
  now[0].start = 160;
  CarryBlasts(&blasts, 3, was, now, kFps);
  CHECK(blasts.size() == 4 && blasts[0].frame == 50 && blasts[1].frame == 150 && blasts[1].by == 4 && blasts[2].frame == 210 && blasts[2].by == 3 &&
        blasts[3].frame == 520);
  CarryBlasts(&blasts, 3, now, {now[1]}, kFps);   // the first take is removed
  CHECK(blasts.size() == 3 && blasts[1].by == 4 && blasts[2].frame == 520);
  ShiftBlasts(&blasts, 3, -20);
  CHECK(blasts[2].frame == 500 && blasts[0].frame == 50);
  // Moved to the film's start and back they have the distance they had.
  std::vector<WorldBlast> theirs = {Put(10, 0), Put(20, 3), Put(50, 3), Put(5, 4)};
  CHECK(RoomToShift(theirs, 3, -100) == -20 && RoomToShift(theirs, 3, -7) == -7 && RoomToShift(theirs, 3, 100) == 100 && RoomToShift(theirs, 8, -100) == -100);
  CHECK(RoomToShift(theirs, 0, -100) == -100);
  ShiftBlasts(&theirs, 3, RoomToShift(theirs, 3, -100));
  CHECK(RoomToShift(theirs, 3, -100) == 0);
  ShiftBlasts(&theirs, 3, 20);
  CHECK(std::count_if(theirs.begin(), theirs.end(), [](const WorldBlast& one) { return one.by == 3 && (one.frame == 20 || one.frame == 50); }) == 2);
  // Another take on that track, in the middle of what is there: its own come with it, and the later take with its.
  Item actor;
  actor.id = 3;
  actor.kind = ItemKind::Actor;
  actor.marked = true;
  actor.walks = {was[1]};
  blasts = {Put(10, 0), Put(520, 3)};
  Item placed = actor;
  const Walk take = ATake("three", 450, 2);
  const int index = PlaceTake(&placed, take, {}, kFps, MeasuredGaits());
  PlaceBlasts(&blasts, actor, take, {Put(30, 0, kCar), Put(30, 0, kPump)}, kFps, MeasuredGaits());
  CHECK(index == 0 && blasts.size() == 4 && blasts[0].by == 0);
  int cars = 0, later = 0;
  for (const WorldBlast& one : blasts) {
    cars += one.kind == kCar && one.by == 3 && one.frame == placed.walks[0].start + 30 ? 1 : 0;
    later += one.kind == kPump && one.by == 3 && one.frame == placed.walks[1].start + 20 ? 1 : 0;
  }
  CHECK(cars == 1 && later == 1);
}

// A drive to frame 900 past a pump that goes up at 500, and one more on foot at 950: all the driver does moved in time, or the walk
// dragged over the drive, leaves the first where the car passes it. There and back by steps they are where they were. It fails without
// the mark, and with a rule that goes by whether a frame lies in the ride: the second is among the ride's on its way.
void ThatOfADriveStaysWithIt() {
  constexpr int kFps = 60;
  std::vector<WorldBlast> blasts = {Put(500, 3), Put(950, 3, kCar), Put(500, 4)};
  blasts[0].ride = 7;
  const auto at = [&](int kind) {
    return std::find_if(blasts.begin(), blasts.end(), [&](const WorldBlast& one) { return one.by == 3 && one.kind == kind; })->frame;
  };
  ShiftBlasts(&blasts, 3, 120);
  CHECK(at(kPump) == 500 && at(kCar) == 1070);
  ShiftBlasts(&blasts, 3, -120);
  for (int i = 0; i < 4; ++i) ShiftBlasts(&blasts, 3, RoomToShift(blasts, 3, -100));
  CHECK(at(kPump) == 500 && at(kCar) == 550);
  for (int i = 0; i < 4; ++i) ShiftBlasts(&blasts, 3, RoomToShift(blasts, 3, 100));
  CHECK(at(kPump) == 500 && at(kCar) == 950 && RoomToShift(blasts, 3, -940) == -940 && RoomToShift(blasts, 3, -960) == -950);
  const std::vector<Walk> was = {ATake("one", 900, 4)};
  std::vector<Walk> now = was;
  now[0].start = 450;
  CarryBlasts(&blasts, 3, was, now, kFps);
  CHECK(blasts.size() == 3 && at(kPump) == 500 && at(kCar) == 500);
  CarryBlasts(&blasts, 3, now, {}, kFps);
  CHECK(blasts.size() == 2 && at(kPump) == 500 && blasts[1].by == 4);
}

// In the vehicle for 15 s, past a pump that goes up at 8 s, and on foot after it, where a second one does at 20 s, and one more in the
// moment they are out.
Recording DroveAndWalked() {
  Recording recording;
  recording.seconds = 25;
  for (int i = 0; i <= 25 * 30; ++i) {
    BodySample sample = At(i / 30.0, static_cast<float>(std::min(i, 450)) * 0.3f);
    if (i < 450) {
      recording.car.push_back(sample);
      continue;
    }
    sample.place[2] = static_cast<float>(i - 450) * 0.05f;
    recording.body.push_back(sample);
  }
  recording.blasts = {Seen(8, kPump, 72), Seen(15, 15, 135), Seen(20, kPump, 140)};
  return recording;
}

// The pump of the drive goes with the drive's bar, there and back and in the step of the undo that has the drive, and away with the
// drive or the vehicle; what blew up on foot stays.
void ItGoesWithTheDrive() {
  Document doc(GameFilm());
  RecordedDriver driver;
  driver.kit = "player_two";
  const Recorded made = AddRecordedDrive(&doc, 0, "gauntlet", "Car", "", DroveAndWalked(), MeasuredGaits(), &driver);
  const auto is = [&](std::vector<std::pair<int, int>> frames) {   // each its frame and its ride
    const std::vector<WorldBlast>& blasts = doc.shot().blasts;
    return std::equal(blasts.begin(), blasts.end(), frames.begin(), frames.end(),
                      [](const WorldBlast& one, const std::pair<int, int>& two) { return one.frame == two.first && one.ride == two.second; });
  };
  const int car = made.item;
  CHECK(car != 0 && made.driver != 0 && is({{480, car}, {900, 0}, {1200, 0}}));
  const std::string before = FilmToText(doc.film());
  const auto drives = [&] {
    for (const Item& item : doc.shot().items) {
      if (item.id == car) return item.drives;
    }
    return std::vector<Drive>();
  };
  const auto drives_to = [&](std::vector<Drive> now) {
    CarryRideBlasts(&doc, car, drives(), now, "Move drive", "bar");
    doc.EditItem(car, "Move drive", "bar")->drives = std::move(now);
  };
  std::vector<Drive> moved = drives();
  for (const int start : {300, 600, 60}) {
    moved[0].start = start;
    drives_to(moved);
  }
  doc.EndGesture();
  CHECK(is({{540, car}, {900, 0}, {1200, 0}}));
  CHECK(doc.Undo() && FilmToText(doc.film()) == before);
  // A drive drawn beside it changes nothing, nor do those of another vehicle.
  moved = drives();
  Drive drawn;
  drawn.start = 2000;
  moved.push_back(drawn);
  CarryRideBlasts(&doc, car, drives(), moved, "Move drive", "bar");
  CarryRideBlasts(&doc, car + 100, drives(), {}, "Move drive", "bar");
  CHECK(FilmToText(doc.film()) == before);
  drives_to({});
  doc.EndGesture();
  CHECK(is({{900, 0}, {1200, 0}}) && doc.Undo() && FilmToText(doc.film()) == before);
  // The vehicle deleted: it goes off no more, is not saved, and is back with the undo.
  CHECK(doc.RemoveItem(car, "Remove") && !HasBlast(doc.shot(), doc.shot().blasts[0]) && HasBlast(doc.shot(), doc.shot().blasts[1]));
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &error) && read.shots[0].blasts.size() == 2 && read.shots[0].blasts[0].frame == 900);
  CHECK(doc.Undo() && HasBlast(doc.shot(), doc.shot().blasts[0]) && FilmToText(doc.film()) == before);
  CHECK(FilmFromText(before, &read, &error) && read.shots[0].blasts.size() == 3 && read.shots[0].blasts[0].ride == car && FilmToText(read) == before);
}

// The same in the film: one step with the walks, and none of its own where nothing moves.
void TheFilmsStepHasThem() {
  Document doc(GameFilm());
  Recording recording = AWalk(4);
  recording.blasts = {Seen(2, kPump, 5)};
  const int actor = AddRecordedWalk(&doc, 0, "player_two", "You", "", recording, MeasuredGaits()).item;
  const std::string before = FilmToText(doc.film());
  const int frame = doc.shot().blasts.front().frame;
  const auto walks = [&] {
    for (const Item& item : doc.shot().items) {
      if (item.id == actor) return item.walks;
    }
    return std::vector<Walk>();
  };
  const std::vector<Walk> was = walks();
  CarryBlasts(&doc, actor, was, was, "Walk", "walk");
  ShiftBlasts(&doc, actor + 1, 30, "Move", "move");
  doc.EndGesture();
  CHECK(FilmToText(doc.film()) == before);
  std::vector<Walk> later = was;
  later[0].start += 30;
  CarryBlasts(&doc, actor, was, later, "Walk", "walk");
  doc.EditItem(actor, "Walk", "walk")->walks = later;
  doc.EndGesture();
  CHECK(doc.shot().blasts.front().frame == frame + 30);
  CHECK(doc.Undo() && FilmToText(doc.film()) == before);
  ShiftBlasts(&doc, actor, 30, "Move", "move");
  ShiftBlasts(&doc, actor, -10, "Move", "move");
  doc.EndGesture();
  CHECK(doc.shot().blasts.front().frame == frame + 20);
  CHECK(doc.Undo() && FilmToText(doc.film()) == before);
}

void ACutShotKeepsItsOwn() {
  Shot shot;
  shot.length = 300;
  shot.blasts = {Put(10, 0), Put(100, 0), Put(150, 0), Put(200, 0)};
  CHECK(TrimShot(&shot, 100, 199, 60, MeasuredGaits()));
  CHECK(shot.blasts.size() == 2 && shot.blasts[0].frame == 0 && shot.blasts[1].frame == 50);
}

// --- as it plays -------------------------------------------------------------------------------------

struct Played {
  std::vector<int> frames;   // of those that went off
  void Tick(WorldBlastClock* clock, const std::vector<WorldBlast>& blasts, double now, double ends = -1, double again = -1) {
    WorldBlastClock::Step step;
    step.now = now;
    step.ends = ends;
    step.begins_again = again;
    for (const size_t i : clock->Runs(blasts, step)) frames.push_back(blasts[i].frame);
  }
};

void EachGoesOffOnce() {
  const std::vector<WorldBlast> blasts = {Put(0, 0), Put(30, 0), Put(30, 0, kCar), Put(99, 0)};
  for (const double step : {0.25, 0.4, 1.0, 1.7, 7.0, 25.0}) {
    WorldBlastClock clock;
    clock.Stands(0);
    clock.Stands(0);
    Played played;
    for (double now = step; now < 99; now += step) {
      played.Tick(&clock, blasts, now, now + 1.5 * step >= 99 ? 99 : -1);
      played.Tick(&clock, blasts, now, now + 1.5 * step >= 99 ? 99 : -1);   // the same moment told again
    }
    CHECK(played.frames == (std::vector<int>{0, 30, 30, 99}));
  }
}

// Fails if one at the beginning of a loop or within it is lost in one round, or goes off twice, or if one of the loop's last frame
// goes off in the round after it, whose scenery is whole again by then.
void EveryRoundHasItsOwn() {
  const std::vector<WorldBlast> blasts = {Put(0, 0), Put(20, 0), Put(39, 0), Put(60, 0)};
  WorldBlastClock clock;
  clock.Stands(0);
  Played played;
  double now = 0;
  int rounds = 0;
  while (rounds < 10) {
    now += 1.7;
    const bool round = now > 39;
    if (round) {
      now -= 39;
      ++rounds;
    }
    played.Tick(&clock, blasts, now, round ? 39 : -1, round ? 0 : -1);
  }
  CHECK(std::count(played.frames.begin(), played.frames.end(), 20) == 10 && std::count(played.frames.begin(), played.frames.end(), 39) == 0);
  CHECK(std::count(played.frames.begin(), played.frames.end(), 0) == 11 && std::count(played.frames.begin(), played.frames.end(), 60) == 0);
}

void NoneGoesOffBehindThePlayhead() {
  const std::vector<WorldBlast> blasts = {Put(30, 0), Put(50, 0)};
  WorldBlastClock clock;
  Played played;
  clock.Stands(10);
  CHECK(clock.WentElsewhere() && !clock.WentElsewhere());
  clock.Stands(40);   // dragged past the first
  clock.Stands(200);
  clock.Stands(40);
  CHECK(clock.WentElsewhere());
  played.Tick(&clock, blasts, 41);
  CHECK(played.frames.empty() && !clock.WentElsewhere());
  played.Tick(&clock, blasts, 120);   // sent on while it plays
  CHECK(played.frames.empty() && clock.WentElsewhere());
  played.Tick(&clock, blasts, 25);    // and back: both are to come again
  played.Tick(&clock, blasts, 26);
  CHECK(played.frames.empty());
  played.Tick(&clock, blasts, 50);
  CHECK(played.frames == (std::vector<int>{30, 50}));
}

// Played from the middle of a cloud of smoke, the film has it; what bangs is over at once and does not come again.
void SmokeStandsWhereItWentOffBefore() {
  std::vector<WorldBlast> blasts;
  const auto put = [&](int frame, int kind, float x) {
    WorldBlast one;
    one.frame = frame;
    one.kind = kind;
    one.at[0] = x;
    blasts.push_back(one);
  };
  put(600, 13, 0);
  put(300, 14, 50);
  put(610, 1, 0);      // a bang
  put(900, 13, 100);
  using Is = std::vector<size_t>;
  CHECK(CloudsStanding(blasts, 700, 60, {}) == (Is{1, 0}));
  CHECK(CloudsStanding(blasts, 600, 60, {}) == Is{1});        // the one of this very frame is the clock's
  CHECK(CloudsStanding(blasts, 600.5, 60, {}) == Is{1});
  CHECK(CloudsStanding(blasts, 1300, 60, {}) == (Is{0, 3}));   // the first is 16.7 s old
  CHECK(CloudsStanding(blasts, 1300, 30, {}) == Is{3});
  CHECK(CloudsStanding(blasts, 100, 60, {}).empty());
  std::vector<BlastList::One> running(1);
  running[0].blast.kind = 13;
  running[0].blast.at[0] = 1.5f;
  CHECK(CloudsStanding(blasts, 700, 60, running) == Is{1});    // it hangs there yet: no second one of it
  running[0].blast.at[0] = 5;
  CHECK(CloudsStanding(blasts, 700, 60, running) == (Is{1, 0}));
}

void APauseLosesNone() {
  const std::vector<WorldBlast> blasts = {Put(30, 0), Put(31, 0)};
  WorldBlastClock clock;
  Played played;
  clock.Stands(28);
  played.Tick(&clock, blasts, 29);
  clock.RanOn(31.1);   // the pause was pressed, and the world made its step, past the first
  clock.Stands(31.1);
  CHECK(played.frames.empty());
  played.Tick(&clock, blasts, 31.2);
  CHECK(played.frames == (std::vector<int>{30, 31}));
  clock.Stands(31.2);  // paused where it went off, and played on: not again
  played.Tick(&clock, blasts, 32);
  CHECK(played.frames.size() == 2);
}

// Which explosions go off, by their frames, and at which moments, as the shot plays from `first` to `last` (KeepWorldBlasts): set there
// as the playhead is, and `rounds` times in all in a loop over that.
struct Goes {
  std::vector<int> frames;
  double latest = 0;   // how long after its frame one went off, at the most
};
Goes PlayedOver(const Shot& shot, WorldBlastClock* clock, double first, double last, double step, int rounds = 1) {
  Goes goes;
  const std::vector<WorldBlast> all = AllBlasts(shot, 60);
  clock->Stands(first);
  double now = first;
  while (rounds > 0) {
    WorldBlastClock::Step at;
    now += step;
    if (now > last && --rounds > 0) {
      now = first;
      at.begins_again = first;
    } else if (now > last) {
      break;
    }
    at.now = now;
    for (const size_t i : clock->Runs(all, at)) {
      goes.frames.push_back(all[i].frame);
      goes.latest = std::max(goes.latest, now - all[i].frame);
    }
  }
  std::sort(goes.frames.begin(), goes.frames.end());
  return goes;
}

// A rocket is fired at 2 s and hits at 2.8 s, or a grenade nobody saw in the air goes off 3 s after it was thrown, or thirteen people
// throw one at once, some of which nobody saw. Fails if one does not go off, or goes off twice, wherever the film is played from.
void EachThrowGoesOffOnceWhereverItIsPlayedFrom() {
  std::vector<std::vector<GunSample>> people;
  std::vector<RecordedBlast> blasts;
  for (int i = 0; i < 13; ++i) {
    const float x = static_cast<float>(i) * 1.5f;
    people.push_back({i % 3 == 0 ? Shoots(2, kFrag, 0) : i % 3 == 1 ? Threw(2, kFrag, kNoBlast, x, 1.5) : Threw(2, kFrag, kGrenade, x, 3)});
    blasts.push_back(Seen(5, kGrenade, x));
  }
  struct Case {
    Shot shot;
    int frame;
    size_t count;
  };
  const Case cases[] = {
      {ShotOf({{Shoots(2, kRocketLauncher, 0)}}, {Seen(2.8, kRocket, 60)}), 168, 1},
      {ShotOf({{Threw(2, kFrag, kGrenade, 20, 0.8)}}, {Seen(2.8, kGrenade, 20)}), 168, 1},
      {ShotOf({{Shoots(2, kFrag, 0)}}, {Seen(5, kGrenade, 20)}), 300, 1},
      {ShotOf(people, blasts), 300, 13},
  };
  for (const Case& one : cases) {
    CHECK(AllBlasts(one.shot, 60).size() == one.count);
    for (const double step : {0.4, 1.0, 1.7, 7.0}) {
      const std::vector<int> once(one.count, one.frame);
      for (const double from : {0.0, 119.0, 120.0, 130.0, one.frame - 0.5}) {
        WorldBlastClock clock;
        const Goes goes = PlayedOver(one.shot, &clock, from, 400, step);
        CHECK(goes.frames == once && goes.latest < step);
      }
      WorldBlastClock clock;
      CHECK(PlayedOver(one.shot, &clock, one.frame + 1, 400, step).frames.empty());
      // Round a loop that has the shot in it, and one that begins between that and the explosion.
      CHECK(PlayedOver(one.shot, &clock, 100, 350, step, 10).frames == std::vector<int>(10 * one.count, one.frame));
      CHECK(PlayedOver(one.shot, &clock, 130, 350, step, 10).frames == std::vector<int>(10 * one.count, one.frame));
    }
    // A video goes from frame to frame: it is in the picture of its frame.
    WorldBlastClock clock;
    CHECK(PlayedOver(one.shot, &clock, 0, 400, 1).latest == 0);
  }
}

// Three grenades, a Molotov, a sticky bomb and a rocket, of which the recorder followed some to their end: six explosions in every play,
// each once and at its frame.
void ARecordingWithSixHasSixInEveryPlay() {
  Document doc(GameFilm());
  Recording recording = AWalk(16);
  recording.gun = {Threw(1, kFrag, kGrenade, 20, 3.5), Threw(2, kFrag, kNoBlast, 24, 1.4),  Shoots(3, kFrag, 0),
                   Threw(4, kMolotov, kFire, 15, 1.2), Threw(5, kStickyBomb, kSticky, 12, 6), Shoots(9, kRocketLauncher, 0)};
  recording.blasts = {Seen(4.5, kGrenade, 20), Seen(5.2, kFire, 15),   Seen(5.5, kGrenade, 26),
                      Seen(6.5, kGrenade, 22), Seen(9.8, kRocket, 60), Seen(11, kSticky, 12)};
  const Recorded made = AddRecordedWalk(&doc, 0, "player_two", "You", "", recording, MeasuredGaits());
  Film film;
  std::string error;
  CHECK(made.item != 0 && FilmFromText(FilmToText(doc.film()), &film, &error) && film.fps == 60);
  const Shot& shot = film.shots[0];
  const std::vector<int> six = {270, 312, 330, 390, 588, 660};
  WorldBlastClock clock;
  for (int play = 1; play <= 10; ++play) {
    const Goes goes = PlayedOver(shot, &clock, 0, 900, 1);
    CHECK(goes.frames == six && goes.latest == 0);
  }
  // The playhead is put between the throws and their ends, there and back, and it plays on from there.
  for (const double from : {200.0, 250.0, 320.0, 560.0, 650.0}) {
    clock.Stands(800);
    const Goes goes = PlayedOver(shot, &clock, from, 900, 1.3);
    CHECK(goes.frames == std::vector<int>(std::upper_bound(six.begin(), six.end(), static_cast<int>(from)), six.end()));
  }
  CHECK(PlayedOver(shot, &clock, 0, 900, 1).frames == six);
}

// The ones the person puts in themselves (World > Explosions and lightning): in the order of their frames, moved or not, within what
// the game takes, and never a recording's.
void ThePersonPutsThemIn() {
  std::vector<WorldBlast> blasts;
  WorldBlast one;
  one.frame = 50;
  one.kind = kLightningBlast;
  one.at[0] = 3;
  CHECK(PlaceBlast(&blasts, one) == 0);
  one.frame = 20;
  one.kind = kCar;
  one.size = 1000;
  one.by = 4;   // whoever it is copied from: it is nobody's now
  CHECK(PlaceBlast(&blasts, one) == 0 && blasts[0].size == kMostBlastSize && blasts[0].by == 0 && PlacedBlast(blasts[0]));
  one.frame = 50;
  one.kind = kPump;
  one.size = 1;
  CHECK(PlaceBlast(&blasts, one) == 2 && blasts.size() == 3);   // behind the one at the same frame
  // Moved past the others, and before the film's start.
  WorldBlast moved = blasts[0];
  moved.frame = 90;
  CHECK(PlaceBlast(&blasts, moved, 0) == 2 && blasts.size() == 3 && blasts[2].kind == kCar && blasts[0].kind == kLightningBlast);
  moved.frame = -5;
  CHECK(PlaceBlast(&blasts, moved, 2) == 0 && blasts[0].frame == 0 && blasts.size() == 3);
  // Nowhere, it stays as it was.
  moved.at[1] = std::numeric_limits<float>::quiet_NaN();
  CHECK(PlaceBlast(&blasts, moved, 0) == -1 && blasts.size() == 3 && blasts[0].frame == 0);
  // The shot is full: none is added, those there are can still be moved, and a recording's do not count.
  blasts.clear();
  WorldBlast theirs;
  theirs.by = 7;
  blasts.assign(300, theirs);
  one.frame = 10;
  for (int i = 0; i < kMostPlacedBlasts; ++i) CHECK(PlaceBlast(&blasts, one) >= 0);
  CHECK(PlaceBlast(&blasts, one) == -1 && blasts.size() == 300u + kMostPlacedBlasts);
  CHECK(PlaceBlast(&blasts, one, static_cast<int>(blasts.size()) - 1) >= 0 && blasts.size() == 300u + kMostPlacedBlasts);
}

}  // namespace

int main() {
  SmokeStandsWhereItWentOffBefore();
  ThePersonPutsThemIn();
  EachIsSeenOnce();
  WhatIsKeptOfARecording();
  AThrowHasItsOwnKind();
  AVehicleThatIsHitHasItsOwn();
  OneIsJudgedAgainWhileItRuns();
  SmokeAheadOfThePlayheadGoes();
  EachThrowHasTheNearest();
  OneThatFliesPastIsNotOver();
  ThreeInARowAreThree();
  WhatTheFilmAskedForIsItsOwn();
  AHiddenOneIsNotTheNextPumps();
  TheFilmsRocketIsNotAStrangers();
  WhatTheFilmHasAnywayIsLeftOut();
  WhatNobodySawGoOffStaysInTheFilm();
  WhatIsThrownIsTheThrowers();
  TheLaunchersSmokeIsThere();
  TheLaunchersRoundFlies();
  ItsRoundSmokes();
  NothingIsThrownForAFilm();
  ARecordingBringsThem();
  ARecordedRocketKeepsItsExplosion();
  TheOtherLeadsTakeBringsItsOwn();
  ADriveKeepsWhatIsNotItsCar();
  TheFileHasThem();
  TheyGoWithTheirTake();
  ThatOfADriveStaysWithIt();
  ItGoesWithTheDrive();
  TheFilmsStepHasThem();
  ACutShotKeepsItsOwn();
  EachGoesOffOnce();
  EveryRoundHasItsOwn();
  NoneGoesOffBehindThePlayhead();
  APauseLosesNone();
  EachThrowGoesOffOnceWhereverItIsPlayedFrom();
  ARecordingWithSixHasSixInEveryPlay();
  return test::Finish("world_blasts_tests");
}
