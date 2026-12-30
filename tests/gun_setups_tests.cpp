#include "core/gun_setups.h"

#include "check.h"
#include "core/gunplay.h"

using namespace gta6d;

namespace {

constexpr uint32_t kRifle = 0x298D4E30u, kPistol = 0x3BF0E1C5u;
constexpr uint32_t kOne = 0xF70AEB6Bu, kOther = 0xDCC9B6E9u;   // two suppressors of the rifle
constexpr uint32_t kBase = 0xCA5732BEu, kGrip = 0x53F74B88u, kLight = 0x11u, kSight = 0x22u;

void ASuppressorIsKnownByItsPart() {
  CHECK(std::is_sorted(std::begin(kSuppressors), std::end(kSuppressors)));   // looked up by halves
  for (const uint32_t part : kSuppressors) CHECK(SuppressorOf({kBase, part, kGrip}) == part);
  CHECK(SuppressorOf({kBase, kGrip}) == 0 && SuppressorOf({}) == 0);
}

// Seven of them have no name in the game's list of parts. Fails if those are left out: a VF5 of the street in one of the game's
// own setups fires loud, and a W-10 with a named one gets no setup.
void SoDoesOneWithoutAName() {
  constexpr uint32_t kVf5 = 0x9B877501u, kVf5s = 0x935A2D71u, kW10 = 0x241C85A2u, kW10s = 0xC892777Au, kW10Named = 0xABE5BE21u;
  const std::vector<ReadySetup> setups = {{1, kVf5, {kGrip}}, {2, kVf5, {kVf5s, kGrip}}, {3, kW10, {kLight}}, {4, kW10, {kW10s, kLight}}};
  CHECK(SetupFor(kVf5, {kBase, kVf5s, kGrip}, setups) == 2);
  CHECK(SetupFor(kW10, {kBase, kW10Named, kLight}, setups) == 4);
  for (const uint32_t part : {0x96151351u, 0x3E63CEF5u, 0x4C2E6A8Au, 0x8F39914Cu, 0xA1173503u}) CHECK(SuppressorOf({part}) == part);
}

// An actor and its guns, as plugin/arms.cpp keeps them.
struct AnActor {
  GivenSetups setups;
  bool has = false, stuck = false;   // `stuck`: the game takes nothing off
  uint32_t in = 0;                   // the setup of the gun on it
  int off = 0, given = 0;
  uint64_t now = 100, goes_at = 0;
  void Tick(uint32_t wanted) {
    now += 16;
    if (goes_at != 0 && now >= goes_at) has = false, goes_at = 0;
    const GivenSetups::Do todo = setups.Differs(kRifle, wanted) ? setups.Look(kRifle, wanted, has, now) : GivenSetups::Do::Nothing;
    if (todo == GivenSetups::Do::TakeOff) {
      ++off;
      if (!stuck) goes_at = now + 200;
    }
    if (todo != GivenSetups::Do::Nothing || has) return;
    setups.Given(kRifle, wanted);
    has = true;
    in = wanted;
    ++given;
  }
  void Ticks(uint32_t wanted, int count) {
    for (int i = 0; i < count; ++i) Tick(wanted);
  }
};

// A take with a suppressed gun is put on an actor who has it plain, and undone. Fails if the setup counts only when a gun is given.
void AnotherSetupIsGivenAnew() {
  AnActor actor;
  actor.Ticks(0, 50);
  CHECK(actor.has && actor.in == 0 && actor.given == 1 && actor.off == 0);
  actor.Ticks(7, 200);
  CHECK(actor.has && actor.in == 7 && actor.given == 2 && actor.off == 1);
  actor.Ticks(0, 200);
  CHECK(actor.has && actor.in == 0 && actor.given == 3 && actor.off == 2);
  AnActor own;   // one it came with, which nobody gave
  own.has = true;
  own.Ticks(0, 50);
  CHECK(own.off == 0 && own.given == 0);
  own.Ticks(7, 200);
  CHECK(own.in == 7 && own.off == 1 && own.given == 1);
}

// The game does not take it off: tried twice, and then it stays. Fails if that is tried for ever: their hand would stay empty.
void OneThatDoesNotComeOffStays() {
  AnActor actor;
  actor.Ticks(0, 5);
  actor.stuck = true;
  actor.Ticks(7, 2000);
  CHECK(actor.has && actor.in == 0 && actor.off == GivenSetups::kTries && !actor.setups.Differs(kRifle, 7));
  actor.stuck = false;
  actor.Ticks(8, 200);   // another one is another try
  CHECK(actor.in == 8 && actor.off == GivenSetups::kTries + 1);
}

// Fails if the first setup of the weapon is taken, or the nearest whatever is on its muzzle: that would be a plain one.
void TheNearestWithTheSameSuppressor() {
  const std::vector<ReadySetup> setups = {
      {1, kRifle, {kGrip, kLight}},          // all but the suppressor
      {2, kRifle, {kOther, kGrip, kLight}},  // another suppressor and the rest right
      {3, kRifle, {kOne, kSight}},
      {4, kRifle, {kOne, kGrip}},
      {5, kPistol, {kOne, kGrip, kLight}},   // another weapon's
  };
  const std::vector<uint32_t> has = {kBase, kOne, kGrip, kLight};
  CHECK(SetupFor(kRifle, has, setups) == 4);
  // Non-suppressed modded gun matches its exact non-suppressed attachment setup, while a plain gun stays 0.
  CHECK(SetupFor(kRifle, {kBase, kGrip, kLight}, setups) == 1);
  CHECK(SetupFor(kRifle, {kBase}, setups) == 0);
  CHECK(SetupFor(kRifle, has, {setups[0], setups[1]}) == 2);      // another one is as quiet
  CHECK(SetupFor(kRifle, has, {setups[0], setups[4]}) == 0);
}

// Each weapon in the setup and tint it was last seen with, plus fast full-auto RPM cadence (> 1000 RPM).
void AGunOfTheRecordingKeepsIt() {
  std::vector<GunSample> samples;
  for (int i = 0; i < 60; ++i) {
    GunSample one;
    one.seconds = i / 20.0;  // 0.05 s steps = 1200 RPM burst
    one.weapon = i < 30 ? kRifle : kPistol;
    one.setup = i == 10 ? 7u : i == 20 ? 8u : 0u;
    one.tint = i == 20 ? 3 : 0;
    one.shooting = one.has_at = (i >= 10 && i < 20);
    one.at[0] = 10.0f;
    samples.push_back(one);
  }
  const Gunplay gun = GunplayOf(samples, 60, {});
  CHECK(gun.setups.size() == 1 && SetupOf(gun, kRifle) == 8 && TintOf(gun, kRifle) == 3 &&
        SetupOf(gun, kPistol) == 0 && TintOf(gun, kPistol) == 0);
  CHECK(gun.shots.size() == 10);  // all 10 rapid 0.05 s rounds preserved (1200 RPM)
}

}  // namespace

int main() {
  ASuppressorIsKnownByItsPart();
  SoDoesOneWithoutAName();
  AnotherSetupIsGivenAnew();
  OneThatDoesNotComeOffStays();
  TheNearestWithTheSameSuppressor();
  AGunOfTheRecordingKeepsIt();
  return test::Finish("gun_setups_tests");
}
