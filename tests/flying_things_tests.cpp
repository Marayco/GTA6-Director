#include "core/flying_things.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <vector>

#include "check.h"
#include "core/throw_watch.h"
#include "core/world_blasts.h"

using namespace gta6d;

namespace {

struct Memory {
  std::map<uint64_t, std::vector<uint8_t>> pieces;
  void Room(uint64_t at, size_t size) { pieces[at].assign(size, 0); }
  template <typename T>
  void Put(uint64_t at, T value) {
    auto one = std::prev(pieces.upper_bound(at));
    std::memcpy(one->second.data() + (at - one->first), &value, sizeof value);
  }
  ReadGame Read() const {
    return [this](uint64_t at, void* out, size_t size) {
      auto one = pieces.upper_bound(at);
      if (one == pieces.begin()) return false;
      --one;
      if (at + size > one->first + one->second.size()) return false;
      std::memcpy(out, one->second.data() + (at - one->first), size);
      return true;
    };
  }
};

constexpr uint64_t kGame = 0x140000000, kStore = 0x10000, kFirst = 0x20000, kStates = 0x30000, kObject = 0x40000, kKind = 0x50000;
constexpr uint32_t kSize = 784, kPlaces = 8, kAmmo = 0x11223344;

uint32_t NumberAt(uint32_t i) { return 100 + i + (4u << 17) + (3u << 22); }

// Eight places. One in the hand, one loaded in the launcher, one that flies, one that lies there and a place that was left.
Memory AStore() {
  Memory game;
  game.Room(kGame + 0x99AAF70, 8);
  game.Put<uint64_t>(kGame + 0x99AAF70, kStore);
  game.Room(kStore, 0x40);
  game.Put<uint64_t>(kStore, kFirst);
  game.Put<uint32_t>(kStore + 0x08, kSize);
  game.Put<uint32_t>(kStore + 0x0C, kPlaces);
  game.Put<uint64_t>(kStore + 0x28, kStates);
  game.Put<uint32_t>(kStore + 0x30, 0x80000000);
  game.Room(kFirst, kSize * kPlaces);
  game.Room(kStates, 4 * kPlaces);
  game.Room(kObject, 0x100 * kPlaces);
  game.Room(kKind, 0x40);
  game.Put<uint32_t>(kKind + 0x20, kAmmo);
  for (uint32_t i = 0; i < kPlaces; ++i) {
    const uint64_t record = kFirst + i * kSize;
    game.Put<uint64_t>(record + 0x08, (kObject + i * 0x100) | 5);
    game.Put<uint64_t>(record + 0x18, kKind);
    game.Put<uint32_t>(record + 0x20, i == 4 || i == 5 || i == 6 ? 0x81 : 0x80);
    game.Put<uint32_t>(kStates + i * 4, i == 6 ? 0x20000 : 0x80020000);
    game.Put<uint32_t>(kObject + i * 0x100 + 0x9C, NumberAt(i));
  }
  return game;
}

// Fails if what is on a belt or loaded counts as in the air: the round for the next shot would be followed in the launcher.
void OnlyWhatWasLetGoIsInTheAir() {
  std::vector<FlyingThing> all;
  CHECK(ThingsLetGo(kGame, AStore().Read(), &all) && all.size() == 2);
  if (all.size() == 2) CHECK(all[0].number == NumberAt(4) && all[1].number == NumberAt(5) && all[0].ammo == kAmmo && all[1].ammo == kAmmo);
}

void OneThatMakesNoSenseIsLeftOut() {
  std::vector<FlyingThing> all;
  Memory game = AStore();
  game.Put<uint32_t>(kObject + 4 * 0x100 + 0x9C, 100 | 3u << 17);   // no object
  game.Put<uint64_t>(kFirst + 5 * kSize + 0x18, 0);
  CHECK(ThingsLetGo(kGame, game.Read(), &all) && all.size() == 1 && all[0].number == NumberAt(5) && all[0].ammo == 0);
  game.Put<uint64_t>(kFirst + 5 * kSize + 0x08, 0);
  CHECK(ThingsLetGo(kGame, game.Read(), &all) && all.empty());
}

void AStoreThatMakesNoSenseIsNoAnswer() {
  std::vector<FlyingThing> all(1);
  const auto damaged = [&](uint64_t at, auto value) {
    Memory game = AStore();
    game.Put(at, value);
    return !ThingsLetGo(kGame, game.Read(), &all) && all.empty();
  };
  CHECK(damaged(kGame + 0x99AAF70, uint64_t{0}) && damaged(kStore, uint64_t{0}) && damaged(kStore + 0x28, uint64_t{0}));
  CHECK(damaged(kStore + 0x08, uint32_t{8}) && damaged(kStore + 0x08, uint32_t{0x20000}) && damaged(kStore + 0x0C, uint32_t{0}));
  CHECK(damaged(kStore + 0x0C, uint32_t{100000}) && damaged(kStore + 0x30, uint32_t{0}));
  CHECK(!ThingsLetGo(0, AStore().Read(), &all));
}

void TheLaunchersAreKnown() {
  for (const uint32_t weapon : {0x9C7767FEu, 0x7115D13Au, 0x1FEF3CBDu, 0x9A605B86u}) CHECK(IsLauncher(weapon) && ModelInTheAir(weapon) != 0);
  CHECK(!IsLauncher(0x25EAE03C) && ModelInTheAir(0x25EAE03C) == 0xea459c59d4c46f6c);
  CHECK(!IsLauncher(0x298D4E30) && ModelInTheAir(0x298D4E30) == 0 && !IsLauncher(0) && ModelInTheAir(0xC24E18BF) == 0);
}

// A round of the Boomer flies for 0.8 s, lies there for 3.7 and gives its smoke (13); beside it another blast. Fails if the smoke is in the film
// twice, as the shot's own and as one nobody set off.
void ARoundHasItsOwnSmokeAndTheWayToIt() {
  constexpr double kShot = 1.0, kTick = 1.0 / 60;
  constexpr uint32_t kRound = 77;
  ThrowWatch watch(kShot);
  BlastList list;
  list.Look({}, 0);
  std::vector<RecordedBlast> recorded;
  const auto runs = [](uint32_t object, int kind, float x) {
    RunningBlast one;
    one.object = object;
    one.entry = one.birth = object;
    one.kind = kind;
    one.at[0] = x;
    return one;
  };
  for (int tick = 0; tick <= 6 * 60; ++tick) {
    const double now = kShot + tick * kTick, since = now - kShot;
    std::vector<RunningBlast> running;
    if (since >= 2) running.push_back(runs(5, 13, 25));       // a smoke of somebody else's, 5 m from where it lies
    if (since >= 4.5) running.push_back(runs(kRound, 13, 20));
    const size_t fresh = list.Look(running, now);
    for (size_t i = list.all().size() - fresh; i < list.all().size(); ++i) {
      RecordedBlast one;
      one.seconds = now;
      one.kind = list.all()[i].blast.kind;
      std::copy_n(list.all()[i].blast.at, 3, one.at);
      recorded.push_back(one);
    }
    const float at[3] = {since < 0.8 ? static_cast<float>(since) * 25 : 20.0f, 0, 0};
    watch.Look(now, since < 4.5 ? at : nullptr, nullptr);
    if (watch.over()) continue;
    const std::vector<const BlastList::One*> its = list.OfThrows({{watch.last(), kRound, watch.gone(), watch.lies()}}, now);
    if (!its[0]) continue;
    ThrowWatch::Blast blast;
    blast.seconds = its[0]->since;
    blast.kind = its[0]->blast.kind;
    std::copy_n(its[0]->blast.at, 3, blast.at);
    watch.Look(now, nullptr, &blast);
  }
  Gunplay gun;
  gun.shots.resize(1);
  gun.shots[0].frame = 60;
  gun.shots[0].landed = watch.landed();
  const Landed& landed = gun.shots[0].landed;
  CHECK(recorded.size() == 2 && landed.known() && landed.blast == 13 && std::fabs(landed.after - 4.5f) < 0.05f && landed.at[0] == 20);
  float at[3], turn[3];
  CHECK(FlightAt(landed, 0.4f, at, turn) && std::fabs(at[0] - 10) < 0.6f && FlightAt(landed, 3, at, turn) && std::fabs(at[0] - 20) < 0.1f);
  CHECK(!FlightAt(landed, 4.6f, at, turn));
  std::vector<FilmsOwnBlast> films;
  AddThrown(gun, 60, &films);
  const std::vector<WorldBlast> nobodys = BlastsNobodyThrew(recorded, films, 60, 0);
  CHECK(films.size() == 1 && nobodys.size() == 1 && nobodys[0].at[0] == 25);
}

}  // namespace

int main() {
  OnlyWhatWasLetGoIsInTheAir();
  OneThatMakesNoSenseIsLeftOut();
  AStoreThatMakesNoSenseIsNoAnswer();
  TheLaunchersAreKnown();
  ARoundHasItsOwnSmokeAndTheWayToIt();
  return test::Finish("flying_things_tests");
}
