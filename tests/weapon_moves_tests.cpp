#include "core/weapon_moves.h"

#include <cmath>

#include "check.h"

using namespace gta6d;

namespace {

Clip ClipOf(const std::string& label, int start, int length) {
  Clip clip;
  clip.label = label;
  clip.start = start;
  clip.length = length;
  return clip;
}

void PathsGoBothWays() {
  for (const WeaponMoveInfo& info : WeaponMoves()) {
    const std::string path = WeaponMovePath(info.move);
    CHECK(path.rfind("Scenes/Weapon/", 0) == 0);
    CHECK(WeaponMoveOf(path) == info.move);
    CHECK(info.seconds > 0);
  }
  CHECK(WeaponMovePath(WeaponMove::None).empty());
  // A scene of the Weapon folder is a scene of the game, not a move.
  CHECK(WeaponMoveOf("Scenes/Weapon/Guard Rifle (Male)") == WeaponMove::None);
  CHECK(WeaponMoveOf("Scenes/Weapon/Aim2") == WeaponMove::None);
  CHECK(WeaponMoveOf("Scenes/Stand/Aim") == WeaponMove::None);
  CHECK(WeaponMoveOf("Scenes/Weapon/Reload") == WeaponMove::None);   // TASK_RELOAD_WEAPON shows nothing on a full magazine
  CHECK(AimsAPoint(WeaponMove::Aim) && AimsAPoint(WeaponMove::LowReady) && AimsAPoint(WeaponMove::Skyward));
  CHECK(!AimsAPoint(WeaponMove::None));
}

// The regression of 2026-12-18: an aim lasted for as long as Aim at was set. It lasts as long as its clip.
void AMoveLastsAsLongAsItsClip() {
  std::vector<Clip> clips = {ClipOf("Scenes/Lean/Wall Back (Female, Male)", 0, 100), ClipOf("Scenes/Weapon/Aim", 100, 60),
                             ClipOf("Scenes/Weapon/Low Ready", 200, 30)};
  CHECK(WeaponMoveAt(clips, 0) == -1);
  CHECK(WeaponMoveAt(clips, 99) == -1);
  CHECK(WeaponMoveAt(clips, 100) == 1);
  CHECK(WeaponMoveAt(clips, 159) == 1);
  CHECK(WeaponMoveAt(clips, 160) == -1);
  CHECK(WeaponMoveAt(clips, 215) == 2);
  CHECK(WeaponMoveAt(clips, 230) == -1);
  CHECK(WeaponMoveAt({}, 10) == -1);
}

bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

void PointsAreWhereTheMoveSays() {
  const float feet[3] = {10.0f, 2.0f, 20.0f};
  const float target[3] = {10.0f, 3.5f, 10.0f};   // 10 m along -z
  float at[3];
  WeaponMovePoint(WeaponMove::Aim, feet, 1.0f, target, at);
  CHECK(Near(at[0], 10.0f) && Near(at[1], 3.5f) && Near(at[2], 10.0f));
  // Low: on the ground two steps toward the target, whatever the heading says.
  WeaponMovePoint(WeaponMove::LowReady, feet, 1.0f, target, at);
  CHECK(Near(at[0], 10.0f) && Near(at[1], 2.1f) && Near(at[2], 17.8f));
  // Up: high over the chest, a little ahead.
  WeaponMovePoint(WeaponMove::Skyward, feet, 1.0f, target, at);
  CHECK(Near(at[2], 16.0f) && at[1] > feet[1] + kWeaponChestHeight + 8.0f);
  // Nothing aimed at: along the heading (0 looks along -z).
  WeaponMovePoint(WeaponMove::Aim, feet, 0.0f, nullptr, at);
  CHECK(Near(at[0], 10.0f) && Near(at[1], 2.0f + kWeaponChestHeight) && Near(at[2], 10.0f));
  const float half_pi = 1.5707963f;
  WeaponMovePoint(WeaponMove::Aim, feet, half_pi, nullptr, at);   // a quarter turn left looks along -x
  CHECK(Near(at[0], 0.0f) && Near(at[2], 20.0f));
}

void ATurnIsMeasuredFromTheChest() {
  const float feet[3] = {0, 0, 0};
  const float a[3] = {0, kWeaponChestHeight, -10};
  const float b[3] = {10, kWeaponChestHeight, 0};
  CHECK(Near(AimTurnBetween(feet, a, b), 1.5707963f));
  CHECK(Near(AimTurnBetween(feet, a, a), 0.0f));
  const float c[3] = {0.3f, kWeaponChestHeight, -10};   // 30 cm aside at 10 m: under the threshold
  CHECK(AimTurnBetween(feet, a, c) < kWeaponAimTurn);
}

}  // namespace

int main() {
  PathsGoBothWays();
  AMoveLastsAsLongAsItsClip();
  PointsAreWhereTheMoveSays();
  ATurnIsMeasuredFromTheChest();
  return test::Finish("weapon_moves_tests");
}
