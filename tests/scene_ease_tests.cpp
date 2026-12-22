// A scene clip's ease in and out (core/scene_ease.h): its way in before the clip, its way out after, only while the
// film runs, never over the actor's other clips, timed in the world's seconds at any speed of the film or the world.

#include "core/scene_ease.h"

#include "check.h"

using namespace gta6d;

namespace {

constexpr int kFps = 60;

Clip Scene(int start, int length, bool in, bool out) {
  Clip clip;
  clip.start = start;
  clip.length = length;
  clip.label = "Scenes/Lean/Bar On Back (Female, Male)";
  clip.ease_in = in;
  clip.ease_out = out;
  return clip;
}

// The person's film: three leans from frame 10 to the end; an ease cannot start before the film does.
void AnEaseHasTheRoomItHas() {
  std::vector<Clip> clips = {Scene(10, 1683, true, true)};
  EaseSpan span = EaseFrames(clips, 0, 5.0f, 3.0f, 1.0f, kFps, 1693);
  CHECK(span.before == 10);
  CHECK(span.after == 0);
  // Room enough: 5 s of the world before, 3 s after, at 60 frames a second.
  clips = {Scene(600, 300, true, true)};
  span = EaseFrames(clips, 0, 5.0f, 3.0f, 1.0f, kFps, 2000);
  CHECK(span.before == 300);
  CHECK(span.after == 180);
  // Off: no ease, whatever the room.
  clips = {Scene(600, 300, false, false)};
  span = EaseFrames(clips, 0, 5.0f, 3.0f, 1.0f, kFps, 2000);
  CHECK(span.before == 0 && span.after == 0);
  // Only one end.
  clips = {Scene(600, 300, false, true)};
  span = EaseFrames(clips, 0, 5.0f, 3.0f, 1.0f, kFps, 2000);
  CHECK(span.before == 0 && span.after == 180);
}

// Never over another of the actor's clips: up to the one before, and the one after.
void AnEaseStopsAtTheNextClip() {
  std::vector<Clip> clips = {Scene(0, 500, false, true), Scene(560, 300, true, true), Scene(900, 100, false, false)};
  EaseSpan span = EaseFrames(clips, 1, 5.0f, 3.0f, 1.0f, kFps, 2000);
  CHECK(span.before == 60);
  CHECK(span.after == 40);
  span = EaseFrames(clips, 0, 5.0f, 3.0f, 1.0f, kFps, 2000);
  CHECK(span.after == 60);
}

// A clip told with its time to leave is told again only when that time is no longer its end: each tell is seen.
void ALeaveIsToldAgainOnlyWhenItIsOff() {
  // Told as the film plays, 10 s from the end; the world and the film go on together.
  SceneLeave leave{10000, 0, true};
  bool again = false;
  for (int ms = 0; ms < 9000; ms += 33) again = again || LeaveAnew(&leave, true, true, true, ms + (10000.0 - ms));
  CHECK(!again);
  // Under a ramp the film runs ahead of the world, by a little each tick: left alone, however far it comes to.
  double film = 0;
  for (int ms = 0; ms < 5000; ms += 33) {
    film += 66;
    again = again || LeaveAnew(&leave, true, true, true, ms + (10000.0 - film));
  }
  CHECK(!again);
  // The film loops back into the clip: its end is somewhere else at once.
  leave = SceneLeave{10000, 0, true};
  CHECK(!LeaveAnew(&leave, true, true, true, 10000));
  CHECK(LeaveAnew(&leave, true, true, true, 14000));
  // Put elsewhere while it stood, it is told as it runs on; put back where it was, it is not.
  leave = SceneLeave{10000, 0, true};
  CHECK(!LeaveAnew(&leave, true, false, false, 10000));
  CHECK(!LeaveAnew(&leave, true, false, false, 16000));
  SceneLeave moved = leave;
  CHECK(LeaveAnew(&moved, true, true, true, 16000));
  CHECK(!LeaveAnew(&leave, true, true, true, 10200));
  // Told with no time (the film stood): told as soon as it runs, not before.
  leave = SceneLeave{};
  CHECK(!LeaveAnew(&leave, false, false, false, 9000));
  CHECK(LeaveAnew(&leave, false, true, true, 9000));
  // In a video the frames move the film: a stall between two of them is no jump.
  leave = SceneLeave{10000, 0, true};
  CHECK(!LeaveAnew(&leave, true, true, false, 11500));
  // But its first frame may be another pass over the film than the one it was told in.
  leave.ran = false;
  CHECK(LeaveAnew(&leave, true, true, false, 11500));
}

// The world's seconds against the film's: at half the World page's speed a way of 5 s takes 10 s of the film; at
// 2x of the film the world runs at most at its own pace, a way of 5 s takes the film 10 s too.
void AnEaseIsTimedByTheWorld() {
  CHECK(WorldPerFilmSecond(1.0f, 1.0f) == 1.0f);
  CHECK(WorldPerFilmSecond(0.25f, 0.25f) == 1.0f);   // the film at 0.25x: the world at 0.25x too
  CHECK(WorldPerFilmSecond(1.0f, 2.0f) == 0.5f);     // the film at 2x, the world held at 1x
  CHECK(WorldPerFilmSecond(0.5f, 1.0f) == 0.5f);     // the World page at half speed
  CHECK(WorldPerFilmSecond(0.0f, 1.0f) == 1.0f);     // no answer: as at 1x
  std::vector<Clip> clips = {Scene(1000, 300, true, true)};
  EaseSpan span = EaseFrames(clips, 0, 5.0f, 3.0f, WorldPerFilmSecond(1.0f, 2.0f), kFps, 3000);
  CHECK(span.before == 600);
  CHECK(span.after == 360);
  span = EaseFrames(clips, 0, 5.0f, 3.0f, WorldPerFilmSecond(0.25f, 0.25f), kFps, 3000);
  CHECK(span.before == 300);
}

// Where the actor is: inside the clip always; in its way in or out only while the film runs.
void TheEaseIsPlayedOnlyWhileTheFilmRuns() {
  const std::vector<Clip> clips = {Scene(600, 300, true, true)};
  const std::vector<WaySeconds> ways = {{5.0f, 3.0f}};
  SceneAt at = SceneClipAt(clips, ways, 700, false, 1.0f, kFps, 2000);
  CHECK(at.index == 0 && at.part == ScenePart::Inside);
  at = SceneClipAt(clips, ways, 700, true, 1.0f, kFps, 2000);
  CHECK(at.index == 0 && at.part == ScenePart::Inside);
  // Before it: its way in while the film plays, nothing while it stands.
  at = SceneClipAt(clips, ways, 400, true, 1.0f, kFps, 2000);
  CHECK(at.index == 0 && at.part == ScenePart::WayIn);
  at = SceneClipAt(clips, ways, 400, false, 1.0f, kFps, 2000);
  CHECK(at.index == -1 && at.part == ScenePart::None);
  at = SceneClipAt(clips, ways, 299, true, 1.0f, kFps, 2000);   // before its way in
  CHECK(at.index == -1);
  // After it: its way out while the film plays.
  at = SceneClipAt(clips, ways, 900, true, 1.0f, kFps, 2000);
  CHECK(at.index == 0 && at.part == ScenePart::WayOut);
  at = SceneClipAt(clips, ways, 1079, true, 1.0f, kFps, 2000);
  CHECK(at.part == ScenePart::WayOut);
  at = SceneClipAt(clips, ways, 1080, true, 1.0f, kFps, 2000);
  CHECK(at.part == ScenePart::None);
  at = SceneClipAt(clips, ways, 950, false, 1.0f, kFps, 2000);
  CHECK(at.part == ScenePart::None);
  // At 2x of the film the way in starts twice as many frames early.
  at = SceneClipAt(clips, ways, 0, true, 0.5f, kFps, 2000);
  CHECK(at.part == ScenePart::WayIn);
}

// A clip that is no scene (a walk's stride, a pose) has the actor: no ease of a scene is played over it.
void AnotherClipComesFirst() {
  Clip pose;
  pose.start = 350;
  pose.length = 100;
  pose.label = "Poses/Arms crossed";
  const std::vector<Clip> clips = {Scene(600, 300, true, true), pose};
  const std::vector<WaySeconds> ways = {{5.0f, 3.0f}, {0, 0}};
  CHECK(SceneClipAt(clips, ways, 400, true, 1.0f, kFps, 2000).index == -1);
  CHECK(SceneClipAt(clips, ways, 500, true, 1.0f, kFps, 2000).part == ScenePart::WayIn);   // its room starts at 450
}

// What was measured errs long: the same way out took 2.0, 2.4 and 7.4 s (2026-12-17). A longer one is kept at once, a
// shorter one brings the book a third of the way down; kept across sessions.
void AWayErrsLong() {
  SceneWayBook book;
  CHECK(NoteWay(&book, 0xCC6AFF08u, true, 4901.0));
  CHECK(NoteWay(&book, 0xCC6AFF08u, true, 5600.0));    // longer: kept
  CHECK(book[0xCC6AFF08u].in_ms == 5600);
  CHECK(NoteWay(&book, 0xCC6AFF08u, true, 4400.0));    // shorter: 5600 * 0.7 + 4400 * 0.3
  CHECK(book[0xCC6AFF08u].in_ms == 5240);
  CHECK(!NoteWay(&book, 0xCC6AFF08u, true, 5240.0));
  CHECK(!NoteWay(&book, 0xCC6AFF08u, false, 25000.0));   // longer than any way: the game waited
  CHECK(NoteWay(&book, 0xCC6AFF08u, false, 7400.0));
  CHECK(NoteWay(&book, 0xCC6AFF08u, false, 2400.0));
  CHECK(book[0xCC6AFF08u].out_ms == 5900);
  CHECK(!NoteWay(&book, 0, true, 1000.0));
  book[0xCC6AFF08u] = SceneWayTimes{4901, 2600};
  const WaySeconds ways = WaysOf(book, 0xCC6AFF08u);
  CHECK(ways.in > 4.9f && ways.in < 4.91f && ways.out > 2.59f && ways.out < 2.61f);
  // Never played: guessed.
  const WaySeconds guessed = WaysOf(book, 0x12345678u);
  CHECK(guessed.in == kGuessWayInSeconds && guessed.out == kGuessWayOutSeconds);
  // Written and read back; a line that is no line is passed over.
  const SceneWayBook back = ParseSceneWays(FormatSceneWays(book) + "nothing here\n0 1 2\n981E65D0 5667 0\n");
  CHECK(back.size() == 2);
  CHECK(back.at(0xCC6AFF08u).in_ms == 4901 && back.at(0xCC6AFF08u).out_ms == 2600);
  CHECK(back.at(0x981E65D0u).in_ms == 5667 && back.at(0x981E65D0u).out_ms == 0);
  CHECK(WaysOf(back, 0x981E65D0u).out == kGuessWayOutSeconds);
}

}  // namespace

// Live, 2026-12-17: a 300-frame clip from frame 400, its way in 4.7 s of the world. At 2x (half a second of the world in
// each of the film's) the way in, started at frame 0, landed late but inside the clip; at 4x it would have landed after
// the clip's end and the actor stood through it all: a cut there.
void AnEaseThatCannotLandIsACut() {
  const std::vector<Clip> clips = {Scene(400, 300, true, false)};
  CHECK(EaseFrames(clips, 0, 4.7f, 3.0f, 0.5f, kFps, 1693).before == 400);
  CHECK(EaseFrames(clips, 0, 4.7f, 3.0f, 0.25f, kFps, 1693).before == 0);
}

int main() {
  AnEaseHasTheRoomItHas();
  AnEaseThatCannotLandIsACut();
  AnEaseStopsAtTheNextClip();
  AnEaseIsTimedByTheWorld();
  ALeaveIsToldAgainOnlyWhenItIsOff();
  TheEaseIsPlayedOnlyWhileTheFilmRuns();
  AnotherClipComesFirst();
  AWayErrsLong();
  return test::Finish("scene_ease_tests");
}
