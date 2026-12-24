// The time the plugin's way out waits for the game's scripts (core/leaving_wait.h).

#include "check.h"
#include "core/leaving_wait.h"

namespace gta6d {
namespace {

// The steps of a way out, in their order: the flight's three, the film, the cast, the vehicles twice, the props, the camera.
constexpr uint32_t kSteps[] = {1500, 3000, 1500, 10000, 10000, 10000, 10000, 10000, 3000};

// Fails when every step waits its own time out again: 59 s for scripts that never came.
void ScriptsThatStandAreWaitedForOnce() {
  uint32_t stood = 0;
  for (const uint32_t asked : kSteps) stood += LeavingWait(asked, stood);
  CHECK(stood >= kLeavingInAllMs);
  CHECK(stood <= kLeavingInAllMs + 5 * kLeavingLeastMs);
}

// A notice that came up with the camera's end is answered some 4 s later: the film and the cast still wait that long.
void ANoticeIsStillWaitedOut() {
  uint32_t stood = 0;
  for (int i = 0; i < 3; ++i) stood += LeavingWait(kSteps[i], stood);
  CHECK(stood == 6000);
  CHECK(LeavingWait(kSteps[3], stood) >= 4000);
}

void AStepIsNeverGivenMoreThanItAsks() {
  CHECK(LeavingWait(1500, 0) == 1500);
  CHECK(LeavingWait(100, 0) == 100);
  CHECK(LeavingWait(100, 60000) == 100);
  CHECK(LeavingWait(10000, 60000) == kLeavingLeastMs);
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::ScriptsThatStandAreWaitedForOnce();
  gta6d::ANoticeIsStillWaitedOut();
  gta6d::AStepIsNeverGivenMoreThanItAsks();
  return test::Finish("leaving_wait_tests");
}
