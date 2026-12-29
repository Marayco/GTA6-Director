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

// The camera put elsewhere while the world stands: the game's exposure follows only in the world's time, so a still
// taken there came out black or burnt (2026-12-21).
void TestAViewSettlesWhereTheCameraLands() {
  constexpr double kTick = 1.0 / 30;
  const float here[3] = {10, 2, 10}, near_by[3] = {14, 2, 10}, there[3] = {100, 2, 10};
  // The seconds of the world asked for over `ticks` ticks at one place, and the ticks before they were.
  const auto stay = [&](ViewSettle& view, const float at[3], bool runs, bool may, int ticks, int* after = nullptr) {
    float asked = 0;
    for (int i = 0; i < ticks; ++i) {
      const float now = view.Step(kTick, runs ? kTick : 0, at, runs, may);
      if (now > 0 && after) *after = i;
      asked += now;
    }
    return asked;
  };
  ViewSettle view;
  CHECK(stay(view, here, false, true, 60) == 0);      // where the flight began: the game had settled there
  CHECK(!view.owed());
  CHECK(stay(view, near_by, false, true, 60) == 0);   // a step aside is the same light
  int after = 0;
  CHECK_NEAR(stay(view, there, false, true, 60, &after), ViewSettle::kSeconds, 1e-6);   // once, not again and again
  CHECK(after >= 8 && after <= 11);                   // when the camera has come to rest
  CHECK(!view.landed());                              // a second ago
  view.Step(kTick, 0, here, false, false);
  CHECK(view.landed());
  view.Step(kTick, 0, there, false, false);
  CHECK(view.landed());
  CHECK(!view.owed());
  // A cut whose light may only settle later has landed once: an export held that view for a minute already.
  {
    ViewSettle held;
    stay(held, here, false, true, 60);
    held.Step(kTick, 0, there, false, false);
    CHECK(held.landed());
    stay(held, there, false, false, 60);
    CHECK(held.owed());
    int landings = 0;
    float ran = 0;
    for (int i = 0; i < 60; ++i) {
      ran += held.Step(kTick, 0, there, false, true);
      landings += held.landed() ? 1 : 0;
    }
    CHECK_NEAR(ran, ViewSettle::kSeconds, 1e-6);
    CHECK(landings == 0);
  }
  // A shot that ran moved it away from its cut, slowly: flown back there by hand it lands again.
  {
    ViewSettle back;
    stay(back, here, false, true, 60);
    back.Step(kTick, kTick, there, true, true);
    CHECK(back.landed());
    float pose[3] = {there[0], there[1], there[2]};
    for (int i = 0; i < 120; ++i) {
      pose[0] += 0.5f;
      back.Step(kTick, kTick, pose, true, true);
      CHECK(!back.landed());
    }
    int landings = 0;
    for (int i = 0; i < 240; ++i) {
      if (i < 120) pose[0] -= 0.5f;
      back.Step(kTick, 0, pose, false, true);
      landings += back.landed() ? 1 : 0;
    }
    CHECK(landings == 1);
  }
  // Flying on, nothing is asked until it rests.
  float at[3] = {100, 2, 10};
  float asked = 0;
  for (int i = 0; i < 90; ++i) {
    at[0] += 0.5f;
    asked += view.Step(kTick, 0, at, false, true);
  }
  CHECK(asked == 0 && view.owed());
  // There and back again before it rested: the light of before is still right.
  CHECK(stay(view, there, false, true, 60) == 0);
  CHECK(!view.owed());
  // A frozen or held moment is not moved on; it is owed until it may.
  CHECK(stay(view, here, false, false, 120) == 0);
  CHECK(view.owed());
  CHECK_NEAR(stay(view, here, false, true, 60), ViewSettle::kSeconds, 1e-6);
  // While the world runs the exposure follows the camera; only a cut leaves the rest of its time owed.
  for (int i = 0; i < 90; ++i) {
    at[0] += 0.5f;
    CHECK(view.Step(kTick, kTick, at, true, true) == 0);
  }
  CHECK(stay(view, at, false, true, 60) == 0);
  CHECK(stay(view, there, true, true, 15) == 0);
  CHECK_NEAR(stay(view, there, false, true, 60), ViewSettle::kSeconds - 14 * kTick, 0.02);
  // Owed as the world starts to run (a frozen moment let go of, a scene tried): it has its time from there, and is owed
  // no longer. A still of a world that runs waited twenty seconds for it.
  CHECK(stay(view, here, false, false, 30) == 0);
  CHECK(view.owed());
  view.Step(kTick, kTick, here, true, true);
  CHECK(!view.owed());
  CHECK(stay(view, here, true, true, 14) == 0);
  CHECK_NEAR(stay(view, here, false, true, 60), ViewSettle::kSeconds - 15 * kTick, 0.02);
  // In slow motion the world's seconds count, not the wall's.
  for (int i = 0; i < 60; ++i) CHECK(view.Step(kTick, kTick / 4, there, true, true) == 0);
  CHECK_NEAR(stay(view, there, false, true, 60), ViewSettle::kSeconds - 59 * kTick / 4, 0.02);
}

// A still taken 6 m from where the light settled last, in another room, had the light of that one: only a flight of 8 m
// counted, though an export was said to settle its first view always.
void TestAViewThatIsTakenSettlesHoweverNear() {
  constexpr double kTick = 1.0 / 30;
  const float here[3] = {10, 2, 10}, room[3] = {16, 2, 10}, step[3] = {10.5f, 2, 10};
  // The seconds of the world asked for in 2 s, and whether the camera landed anywhere in them.
  struct Asked {
    float seconds = 0;
    bool beside = false, landed = false;
  };
  const auto stay = [&](ViewSettle& view, const float at[3], bool taken, float yaw = 0, float pitch = 0, bool may = true) {
    Asked asked;
    for (int i = 0; i < 60; ++i) {
      const float now = view.Step(kTick, 0, at, false, may, taken, yaw, pitch);
      if (now > 0) asked.beside = view.beside();
      asked.seconds += now;
      asked.landed = asked.landed || view.landed();
    }
    return asked;
  };
  ViewSettle view;
  CHECK(stay(view, here, false).seconds == 0);
  CHECK(stay(view, here, true).seconds == 0);   // it has settled there: the next still of it waits for nothing
  CHECK(stay(view, room, false).seconds == 0);  // looked at only, as before
  const Asked taken = stay(view, room, true);
  CHECK_NEAR(taken.seconds, ViewSettle::kSeconds, 1e-6);   // once
  CHECK(taken.beside && !taken.landed);         // nothing is loaded for it: it is no arrival
  CHECK(stay(view, room, true).seconds == 0);
  // Turned round on the spot, from the dark corner to the window; or up. A little aside is the same light.
  CHECK(stay(view, room, true, 0.3f, 0.1f).seconds == 0);
  CHECK_NEAR(stay(view, room, true, 2.6f).seconds, ViewSettle::kSeconds, 1e-6);
  CHECK(stay(view, room, true, 2.6f - 6.2831853f).seconds == 0);   // the same way, told another way
  CHECK_NEAR(stay(view, room, true, 2.6f, 0.9f).seconds, ViewSettle::kSeconds, 1e-6);
  ViewSettle near_by;
  stay(near_by, here, false);
  CHECK(stay(near_by, step, true).seconds == 0);
  // A world the person stood is not let run for it, and nothing is owed once the export is over.
  CHECK(stay(near_by, room, true, 0, 0, false).seconds == 0);
  CHECK(near_by.owed());
  CHECK(stay(near_by, room, false).seconds == 0);
  CHECK(!near_by.owed());
  // Somewhere else altogether it is an arrival, taken or not.
  const float there[3] = {100, 2, 10};
  const Asked other = stay(near_by, there, true);
  CHECK_NEAR(other.seconds, ViewSettle::kSeconds, 1e-6);
  CHECK(!other.beside && other.landed);
  // Whether the camera rests: what is read then is what is usual (core/place_loading.h).
  CHECK(near_by.rests());
  near_by.Step(kTick, 0, room, false, true);
  CHECK(!near_by.rests());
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
  held.audition = true;
  CHECK(!WorldStandsFor(held));
  held.frozen = true;
  CHECK(!WorldStandsFor(held));
  held.exporting = true;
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
  clock.Ran(0.1);
  CHECK_NEAR(clock.ms(), 100.0, 1e-6);
  clock.Ran(0);      // it stands
  clock.Ran(-1.0);
  CHECK_NEAR(clock.ms(), 100.0, 1e-6);
  clock.Ran(1.0 / 30);   // a step it was let run while it stands
  CHECK_NEAR(clock.ms(), 100.0 + 1000.0 / 30, 1e-6);
}

// Timed by the world's clock, a scene told while the world stands is never given up nor told another way.
void TestASceneToldWhileTheWorldStandsWaitsForIt() {
  WorldClock clock;
  SceneStart start;
  const uint32_t scene = 0x739EC644;
  CHECK(NextSceneStep(&start, scene, false, false, false, SceneWay::None, false, static_cast<uint64_t>(clock.ms())) == SceneStep::TellInPlace);
  for (int tick = 0; tick < 30 * 60; ++tick) {   // a minute standing
    clock.Ran(1e-6);
    CHECK(NextSceneStep(&start, scene, false, true, true, SceneWay::None, false, static_cast<uint64_t>(clock.ms())) == SceneStep::Nothing);
  }
  CHECK(!start.tried_seat);
  // The world runs: the game takes it.
  clock.Ran(1.0 / 30);
  CHECK(NextSceneStep(&start, scene, true, true, false, SceneWay::None, false, static_cast<uint64_t>(clock.ms())) == SceneStep::Nothing);
  CHECK(start.settled && !start.failed);
}

void TestAScenePlaysItsWayInOnlyInItsEase() {
  // A clip is a cut: straight into the scene, played into or not (the person's leans took 9 s to lean from the start).
  CHECK(!SceneEnters(false, false));
  // Its way in, when its clip eases in and the film plays into the frames before it (core/scene_ease.h).
  CHECK(SceneEnters(false, true));
  // By hand, from the browser, it always has its way in.
  CHECK(SceneEnters(true, false));
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::TestTheWorldStandsWhenTheFilmDoesNotPlay();
  gta6d::TestAViewSettlesWhereTheCameraLands();
  gta6d::TestAViewThatIsTakenSettlesHoweverNear();
  gta6d::TestAPreviewRunsTheWorldWhileTheFilmStands();
  gta6d::TestTheWorldClockRunsOnlyWithTheWorld();
  gta6d::TestASceneToldWhileTheWorldStandsWaitsForIt();
  gta6d::TestAScenePlaysItsWayInOnlyInItsEase();
  return test::Finish("world_time_tests");
}
