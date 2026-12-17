// When the world runs while the director's camera is on, its clock, and when a scene plays its way in
// (core/world_time.h, core/scene_start.h).

#include <cmath>

#include "check.h"
#include "core/scene_start.h"
#include "core/world_time.h"

namespace gta6d {
namespace {

#define CHECK_NEAR(a, b, within) CHECK(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= (within))

// Paused after a seek (not the moment the game played to), the world and a scene under the
// playhead played on. It stands whenever the film does not play.
void TestTheWorldStandsWhenTheFilmDoesNotPlay() {
  WorldWants paused_after_a_seek;
  CHECK(WorldStandsFor(paused_after_a_seek));
  WorldWants stopped;   // the same flags: stopped and paused both are "not playing"
  CHECK(WorldStandsFor(stopped));
  WorldWants playing;
  playing.playing = true;
  CHECK(!WorldStandsFor(playing));
  WorldWants exporting;
  exporting.exporting = true;
  CHECK(!WorldStandsFor(exporting));
}

void TestAPreviewRunsTheWorldWhileTheFilmStands() {
  WorldWants preview;
  preview.previewing = true;
  CHECK(!WorldStandsFor(preview));
  WorldWants idle_runs;
  idle_runs.idle_runs = true;
  CHECK(!WorldStandsFor(idle_runs));
  // Frozen, held or scrubbed, it stands all the same.
  WorldWants frozen = preview;
  frozen.frozen = true;
  CHECK(WorldStandsFor(frozen));
  WorldWants held = idle_runs;
  held.held = true;
  CHECK(WorldStandsFor(held));
  WorldWants scrubbed = preview;
  scrubbed.scrubbing = true;
  CHECK(WorldStandsFor(scrubbed));
  // A frozen film made into a video still stands (FAF holds one frame).
  WorldWants frozen_export;
  frozen_export.exporting = true;
  frozen_export.frozen = true;
  CHECK(WorldStandsFor(frozen_export));
  // Scrubbing while it plays does not stand it.
  WorldWants scrub_playing;
  scrub_playing.playing = true;
  scrub_playing.scrubbing = true;
  CHECK(!WorldStandsFor(scrub_playing));
}

void TestTheWorldClockRunsOnlyWithTheWorld() {
  WorldClock clock;
  clock.Step(0.1, 1.0f, false, 0);
  CHECK_NEAR(clock.ms(), 100.0, 1e-6);
  clock.Step(0.1, 0.5f, false, 0);   // half speed
  CHECK_NEAR(clock.ms(), 150.0, 1e-6);
  for (int i = 0; i < 300; ++i) clock.Step(1.0 / 30, 1.0f, true, 0);   // ten seconds standing
  CHECK_NEAR(clock.ms(), 150.0, 1e-6);
  clock.Step(1.0 / 30, 1.0f, true, 1.0 / 30);   // a revealing step while it stands
  CHECK_NEAR(clock.ms(), 150.0 + 1000.0 / 30, 1e-6);
  clock.Step(5.0, 1.0f, false, 0);   // a stall is a quarter second of the world's time at most
  CHECK_NEAR(clock.ms(), 150.0 + 1000.0 / 30 + 250.0, 1e-6);
  clock.Step(-1.0, 1.0f, false, 0);
  CHECK_NEAR(clock.ms(), 150.0 + 1000.0 / 30 + 250.0, 1e-6);
}

// Timed by the world's clock, a scene told while the world stands is never given up nor told another way.
void TestASceneToldWhileTheWorldStandsWaitsForIt() {
  WorldClock clock;
  SceneStart start;
  const uint32_t scene = 0x739EC644;
  CHECK(NextSceneStep(&start, scene, false, false, false, SceneWay::None, false, static_cast<uint64_t>(clock.ms())) == SceneStep::TellInPlace);
  for (int tick = 0; tick < 30 * 60; ++tick) {   // a minute standing
    clock.Step(1.0 / 30, 1.0f, true, 0);
    CHECK(NextSceneStep(&start, scene, false, true, true, SceneWay::None, false, static_cast<uint64_t>(clock.ms())) == SceneStep::Nothing);
  }
  CHECK(!start.tried_seat);
  // The world runs: the game takes it.
  clock.Step(1.0 / 30, 1.0f, false, 0);
  CHECK(NextSceneStep(&start, scene, true, true, false, SceneWay::None, false, static_cast<uint64_t>(clock.ms())) == SceneStep::Nothing);
  CHECK(start.settled && !start.failed);
}

void TestAScenePlaysItsWayInOnlyFromItsStart() {
  CHECK(SceneEnters(false, true, 0));
  CHECK(SceneEnters(false, true, kEnterWithinFrames));
  CHECK(!SceneEnters(false, true, kEnterWithinFrames + 1));   // played on from its middle
  CHECK(!SceneEnters(false, false, 0));                       // paused, or put on its first frame
  CHECK(!SceneEnters(false, false, 200));
  CHECK(SceneEnters(true, false, 0));                         // by hand, from the browser
  CHECK(!SceneEnters(false, true, -5));
  // A clip the film opens on: its actor is in the scene from the first frame (the person's leans by a car, 15 frames
  // in, took 9 s to lean).
  CHECK(!SceneEnters(false, true, 0, 15));
  CHECK(!SceneEnters(false, true, 0, 0));
  CHECK(!SceneEnters(false, true, 0, kEnterWithinFrames));
  CHECK(SceneEnters(false, true, 0, kEnterWithinFrames + 1));
  CHECK(SceneEnters(true, true, 0, 15));                       // by hand it always has its way in
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::TestTheWorldStandsWhenTheFilmDoesNotPlay();
  gta6d::TestAPreviewRunsTheWorldWhileTheFilmStands();
  gta6d::TestTheWorldClockRunsOnlyWithTheWorld();
  gta6d::TestASceneToldWhileTheWorldStandsWaitsForIt();
  gta6d::TestAScenePlaysItsWayInOnlyFromItsStart();
  return test::Finish("world_time_tests");
}
