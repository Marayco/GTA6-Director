// A long aim that turns (core/gunplay.h): the film's actor follows it from place to place instead of holding the last one.

#include <cmath>
#include <vector>

#include "check.h"
#include "core/actor_copy.h"
#include "core/film.h"
#include "core/gunplay.h"

using namespace gta6d;

namespace {

constexpr float kPi = 3.1415927f;

// Somebody who stands at (100, 2, 200) and aims 20 m away, `turned` radians from straight ahead.
GunSample Aim(double seconds, float turned, int target = -1) {
  GunSample tick;
  tick.seconds = seconds;
  tick.weapon = 0x7F0243FEu;
  tick.aiming = tick.has_at = tick.has_from = true;
  tick.target = target;
  tick.from[0] = 100;
  tick.from[1] = 2;
  tick.from[2] = 200;
  tick.at[0] = 100 + std::sin(turned) * 20;
  tick.at[1] = 3.35f;
  tick.at[2] = 200 - std::cos(turned) * 20;
  return tick;
}

float TurnOf(const GunAim& aim) { return std::atan2(aim.at[0] - 100, 200 - aim.at[2]); }

void AnAimThatTurnsIsSeveral() {
  // Two seconds ahead, one of turning by a quarter, and two there: thirty ticks a second.
  std::vector<GunSample> ticks;
  for (int i = 0; i < 150; ++i) ticks.push_back(Aim(i / 30.0, i < 60 ? 0 : i < 90 ? (i - 60) / 30.0f * kPi / 2 : kPi / 2));
  const Gunplay gun = GunplayOf(ticks, 60, {});
  CHECK(gun.aims.size() >= 3 && gun.aims.size() <= 9);
  CHECK(gun.aims.front().from == 0 && std::fabs(TurnOf(gun.aims.front())) < 0.25f);
  CHECK(gun.aims.back().until == 298 && std::fabs(TurnOf(gun.aims.back()) - kPi / 2) < 0.01f);
  // At every moment the actor points near where the person did, and there is no moment between two of them.
  for (size_t i = 0; i < gun.aims.size(); ++i) {
    if (i > 0) CHECK(gun.aims[i].from == gun.aims[i - 1].until + 1);
    if (i > 0) CHECK(AimGoesOn(gun, static_cast<int>(i) - 1, static_cast<int>(i)));
    CHECK(AimRunFrom(gun, static_cast<int>(i)) == 0);
  }
  for (int i = 0; i < 150; ++i) {
    const int aim = AimAt(gun, i * 2);
    CHECK(aim >= 0 && std::fabs(TurnOf(gun.aims[static_cast<size_t>(aim)]) - TurnOf(GunAim{0, 0, 0, {ticks[i].at[0], 0, ticks[i].at[2]}})) < 0.55f);
  }
}

void ASteadyAimStaysOne() {
  // The hand trembles, and the line goes past an edge to a wall behind: the same direction.
  std::vector<GunSample> ticks;
  for (int i = 0; i < 150; ++i) {
    ticks.push_back(Aim(i / 30.0, i % 2 ? 0.02f : -0.02f));
    if (i % 7 == 0) ticks.back().at[2] -= 60;
  }
  CHECK(GunplayOf(ticks, 30, {}).aims.size() == 1);
  // On one person who runs past: they are followed as they are.
  for (int i = 0; i < 150; ++i) ticks[static_cast<size_t>(i)] = Aim(i / 30.0, i / 150.0f, 0);
  const Gunplay one = GunplayOf(ticks, 30, {12});
  CHECK(one.aims.size() == 1 && one.aims[0].target == 12);
  // Not known where they stood: as before.
  for (int i = 0; i < 150; ++i) {
    ticks[static_cast<size_t>(i)] = Aim(i / 30.0, i / 150.0f);
    ticks[static_cast<size_t>(i)].has_from = false;
  }
  CHECK(GunplayOf(ticks, 30, {}).aims.size() == 1);
}

void FromOneTargetToAnother() {
  std::vector<GunSample> ticks;
  for (int i = 0; i < 120; ++i) ticks.push_back(Aim(i / 30.0, i < 50 ? 0 : 0.8f, i < 50 ? 0 : 1));
  const Gunplay gun = GunplayOf(ticks, 30, {12, 13});
  CHECK(gun.aims.size() == 2);
  CHECK(gun.aims.size() == 2 && gun.aims[0].target == 12 && gun.aims[0].until == 49 && gun.aims[1].target == 13 && gun.aims[1].from == 50);
}

void TwoAimsApartAreTwoRuns() {
  Gunplay gun;
  gun.aims = {{10, 20, 0, {1, 1, 1}}, {21, 30, 0, {2, 1, 1}}, {60, 70, 0, {1, 1, 1}}};
  CHECK(AimGoesOn(gun, 0, 1) && !AimGoesOn(gun, 1, 2) && !AimGoesOn(gun, 1, 0) && !AimGoesOn(gun, -1, 0) && !AimGoesOn(gun, 2, 3));
  CHECK(AimRunFrom(gun, 0) == 10 && AimRunFrom(gun, 1) == 10 && AimRunFrom(gun, 2) == 60);
}

// Copied to a film of another frame rate its stretches still follow each other.
void AtAnotherFrameRateItGoesOn() {
  for (const int fps : {24, 30, 60, 120}) {
    Item actor;
    actor.gun.aims = {{10, 24, 0, {1, 1, 1}}, {25, 41, 0, {2, 1, 1}}, {42, 60, 0, {3, 1, 1}}};
    ToFrameRate(&actor, 48, fps);
    CHECK(actor.gun.aims.size() == 3 && AimGoesOn(actor.gun, 0, 1) && AimGoesOn(actor.gun, 1, 2));
  }
}

}  // namespace

int main() {
  AnAimThatTurnsIsSeveral();
  ASteadyAimStaysOne();
  FromOneTargetToAnother();
  TwoAimsApartAreTwoRuns();
  AtAnotherFrameRateItGoesOn();
  return test::Finish("aim_turns_tests");
}
