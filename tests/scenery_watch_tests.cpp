#include "core/scenery_watch.h"

#include <cstdio>

namespace {

int g_failed = 0;
int g_checked = 0;

void Check(bool ok, const char* what) {
  ++g_checked;
  if (!ok) {
    std::printf("FAIL %s\n", what);
    ++g_failed;
  }
}

void TestDisturbedPredicate() {
  const float p0[3] = {10.0f, 20.0f, 30.0f};
  const float t0[3] = {0.0f, 0.0f, 1.0f};
  const float p_small[3] = {10.05f, 20.0f, 30.0f};
  const float p_moved[3] = {10.5f, 20.0f, 30.0f};
  const float t_tilted[3] = {0.4f, 0.0f, 1.0f};
  const float t_wrapped[3] = {0.0f, 0.0f, 1.0f + 6.28318531f};

  Check(!gta6d::SceneryObjectDisturbed(false, 1.0f, true, p0, p0, t0, t0), "intact unmoved");
  Check(!gta6d::SceneryObjectDisturbed(false, -1.0f, false, p0, p0, t0, t0), "unknown health no snapshot");
  Check(!gta6d::SceneryObjectDisturbed(false, 1.0f, true, p0, p_small, t0, t_wrapped), "tiny shift and wrapped angle");
  Check(gta6d::SceneryObjectDisturbed(true, 1.0f, false, p0, p0, t0, t0), "broken flag");
  Check(gta6d::SceneryObjectDisturbed(false, 0.5f, false, p0, p0, t0, t0), "damaged fragment health");
  Check(gta6d::SceneryObjectDisturbed(false, 1.0f, true, p0, p_moved, t0, t0), "knocked away");
  Check(gta6d::SceneryObjectDisturbed(false, 1.0f, true, p0, p0, t0, t_tilted), "knocked over / tilted");
  Check(!gta6d::SceneryObjectDisturbed(false, 1.0f, false, p0, p_moved, t0, t_tilted), "no snapshot ignores shift");
}

void TestWatchTransitions() {
  gta6d::SceneryWatch watch;
  // First tick initializes without restoring.
  Check(!watch.Step(1, 0.0, false, false, 1000), "init tick");
  // Playing forward never triggers restore.
  Check(!watch.Step(1, 10.0, true, false, 1100), "play forward 10");
  Check(!watch.Step(1, 60.0, true, false, 1200), "play forward 60");
  // Loop wrap while playing restores immediately even within cooldown.
  Check(watch.Step(1, 0.0, true, false, 1210), "loop wrap restores immediately");
  // Continuing forward does not re-trigger.
  Check(!watch.Step(1, 5.0, true, false, 1250), "continue after loop");
  // Play forward again, then scrub backward while paused.
  Check(!watch.Step(1, 50.0, true, false, 1300), "play to 50");
  // Within cooldown from loop at 1210 -> manual scrub suppressed until 1610.
  Check(!watch.Step(1, 30.0, false, false, 1400), "scrub within cooldown suppressed");
  // Play forward again past 40, then scrub backward after cooldown.
  Check(!watch.Step(1, 45.0, true, false, 1500), "play to 45");
  Check(watch.Step(1, 10.0, false, false, 1700), "scrub backward after cooldown restores");
  // Switching films resets state without false restore.
  Check(!watch.Step(2, 0.0, false, false, 2000), "film switch resets");
  // Scrubbing backward without ever playing forward does not restore.
  Check(!watch.Step(2, 40.0, false, false, 2100), "scrub forward paused");
  Check(!watch.Step(2, 5.0, false, false, 2600), "scrub back without playing does not restore");
  // Export start always triggers.
  Check(watch.OnExportStart(3000), "export start triggers");
}

}  // namespace

int main() {
  TestDisturbedPredicate();
  TestWatchTransitions();
  if (g_failed) return 1;
  std::printf("PASS scenery_watch_tests (%d checks)\n", g_checked);
  return 0;
}
