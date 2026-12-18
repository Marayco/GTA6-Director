// An actor turned to what it aims at, its aim held before the fight's first shot (core/aim_pose.h), and the world's time
// a scene told while the world stands is given (core/scene_start.h WorldForATell).

#include <cmath>

#include "core/aim_pose.h"
#include "core/scene_start.h"
#include "check.h"

using namespace gta6d;

namespace {

constexpr float kPi = 3.14159265f;

bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

// An actor faces (-sin h, -cos h): heading 0 looks to -z, a quarter turn to -x.
void ItFacesWhatItAimsAt() {
  const float at[3] = {-1668.40f, 3.98f, 2085.70f};
  float heading = 0;
  const float ahead[3] = {at[0], at[1], at[2] - 4.0f};
  CHECK(FacingStep(at, ahead, &heading) && Near(heading, 0.0f));
  const float left[3] = {at[0] - 4.0f, at[1], at[2]};
  CHECK(FacingStep(at, left, &heading) && Near(heading, kPi / 2));
  const float behind[3] = {at[0], at[1] + 3.0f, at[2] + 4.0f};   // the height does not count
  CHECK(FacingStep(at, behind, &heading) && Near(std::fabs(heading), kPi));
  // The person's C Actor and their Actor 2, 2026-12-17: 3.8 m off, turned by 5 degree steps.
  const float other[3] = {-1671.989f, 3.874f, 2084.340f};
  CHECK(FacingStep(at, other, &heading));
  const float steps = heading / (kPi / 36.0f);
  CHECK(Near(steps, std::round(steps)));
  const float exact = std::atan2(-(other[0] - at[0]), -(other[2] - at[2]));
  CHECK(std::fabs(heading - exact) <= kPi / 72.0f + 1e-4f);
}

// Half a metre or nearer: it keeps the heading it has.
void TooNearToTurn() {
  const float at[3] = {0, 0, 0};
  const float near_one[3] = {0.3f, 0, 0.3f};
  float heading = 1.0f;
  CHECK(!FacingStep(at, near_one, &heading) && heading == 1.0f);
}

// The fight is told with its reach and held 0.3 s of the world later: a pistol's first shot came 1.6 s after the tell, an
// assault rifle's told again right after its aim was taken off 0.59 s after (2026-12-18: held at 1 s it fired 4 shots).
void TheAimIsHeldBeforeItsFirstShot() {
  CHECK(!AimToBeHeld(5000.0, 5000.0));
  CHECK(!AimToBeHeld(5000.0, 5349.0));
  CHECK(AimToBeHeld(5000.0, 5350.0));
  CHECK(kAimUpMs < 590.0);
  CHECK(kAimUpMs >= 300.0);   // the weapon was seen raised when held at 0.3 s
}

// While the film stands the world runs for the aim only as long as the weapon is up: run on, the game lowers it to the
// ready (2026-12-18: up when stopped at 0.4 to 0.7 s, at the ready after 2 s). The reach is cut before the world stops.
void AnAimStopsTheWorldWithTheWeaponUp() {
  CHECK(RaiseSeconds(false) == kAimRaiseSeconds);
  CHECK(RaiseSeconds(true) == kReadySeconds);
  CHECK(kAimRaiseSeconds * 1000.0 > kAimUpMs);
  CHECK(kAimRaiseSeconds >= 0.4f && kAimRaiseSeconds <= 0.7f);
  CHECK(kReadySeconds >= 2.0f);
}

// 2026-12-17: "Check Map" played by hand on a paused film had 1.2 s of the world, and the C Actor stood with the map
// half out like a newspaper, every scene after it cut off. Played by hand with its way in, the whole way in runs.
void AHandSceneGoesAllTheWayIn() {
  CHECK(Near(WorldForATell(false, 5.0f), kScenePoseSeconds));
  CHECK(Near(WorldForATell(true, 5.0f), 5.0f + kScenePoseSeconds));
  CHECK(Near(WorldForATell(true, 30.0f), kLongestHandWaySeconds + kScenePoseSeconds));
  CHECK(Near(WorldForATell(true, -1.0f), kScenePoseSeconds));
}

}  // namespace

int main() {
  ItFacesWhatItAimsAt();
  TooNearToTurn();
  TheAimIsHeldBeforeItsFirstShot();
  AnAimStopsTheWorldWithTheWeaponUp();
  AHandSceneGoesAllTheWayIn();
  return test::Finish("aim_pose_tests");
}
