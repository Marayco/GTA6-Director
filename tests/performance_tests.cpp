#include "core/performance.h"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "check.h"

#define CHECK_EQ(a, b) CHECK((a) == (b))

using namespace gta6d;

namespace {

Clip Make(int start, int length, const char* label = "Kneel") {
  Clip clip;
  clip.start = start;
  clip.length = length;
  clip.label = label;
  return clip;
}

void DeathSupersedesAnOverlappingStride() {
  Shot shot;
  Item actor;
  actor.id = 4;
  actor.clips = {Make(591, 100, "A_3P_Stand_Death_Right_Explosion_02"), Make(0, 800, "stride")};
  actor.clips[1].moment = 52;
  shot.items.push_back(actor);
  ClipFollower follower;
  auto sample = [&](double time) {
    return follower.Tick(shot,time,60,FilmPace::Running,[](int) { return uint64_t{4}; });
  };
  CHECK(sample(590).at(0).cue == "stride");
  CHECK(sample(591).at(0).cue == actor.clips[0].label);
  CHECK(sample(641).at(0).units == 50);
  CHECK(sample(699).at(0).units == 99);
  CHECK(sample(700).empty());
  CHECK(sample(590).at(0).cue == "stride");
  actor.walks.emplace_back().start = 710;
  CHECK(DeathAt(actor,720) == nullptr);

  ClipFollower mixed;
  for (int pass = 0; pass < 2; ++pass) {
    for (int n = 0; n < 100; ++n) {
      const int i = pass ? 99 - n : n;
      const FilmPace pace = i % 2 ? FilmPace::Slow : FilmPace::Running;
      const auto orders = mixed.Tick(shot, 591 + i, 60, pace, [](int) { return uint64_t{4}; }, i % 5 + 1, 8);
      if (pass && n == 0 && orders.empty()) continue;
      CHECK(orders.size() == 1);
      if (orders.empty()) continue;
      CHECK(orders.front().substeps == 8);
      CHECK(orders.front().units == 8 * i);
    }
  }

}

void PlacingKeepsOrderAndNeverOverlaps() {
  std::vector<Clip> clips;
  CHECK_EQ(PlaceClip(&clips, Make(100, 60), 600), 0);
  CHECK_EQ(PlaceClip(&clips, Make(10, 30), 600), 0);
  CHECK_EQ(clips[0].start, 10);
  CHECK_EQ(clips[1].start, 100);
  // One that would run into the next is cut short where that begins.
  CHECK_EQ(PlaceClip(&clips, Make(50, 200), 600), 1);
  CHECK_EQ(clips[1].start, 50);
  CHECK_EQ(clips[1].length, 50);
  // One that would begin inside another begins where that one ends.
  std::vector<Clip> two;
  PlaceClip(&two, Make(0, 100), 600);
  CHECK_EQ(PlaceClip(&two, Make(40, 30), 600), 1);
  CHECK_EQ(two[1].start, 100);
  CHECK_EQ(two[1].length, 30);
}

// An actor stopped playing its scene. Its scene was six
// seconds, cut at the end of a film of 600 frames, and the film grew to 1014 after. A scene lasts to the end now.
void ScenesLastToTheEnd() {
  Clip scene = Make(378, 360, "Scenes/Smoke & Drink/Lean Railing Front Drink Drunk (Female, Male)");
  scene.to_end = true;
  std::vector<Clip> clips;
  CHECK_EQ(PlaceClip(&clips, scene, 600), 0);
  CHECK_EQ(clips[0].length, 222);
  // The film grows: so does the scene.
  CHECK(ClipsToTheEnd(&clips, 1014));
  CHECK_EQ(clips[0].length, 636);
  CHECK(!ClipsToTheEnd(&clips, 1014));
  // Moved to the film's start it still lasts to its end.
  CHECK_EQ(MoveClip(&clips, 0, 15, 1014), 0);
  CHECK_EQ(clips[0].start, 15);
  CHECK_EQ(clips[0].length, 999);
  // A clip put inside it cuts it there, and the scene ends where that one begins.
  CHECK_EQ(PlaceClip(&clips, Make(500, 60, "Kneel"), 1014), 1);
  CHECK_EQ(clips[0].length, 485);
  CHECK(clips[0].to_end);
  // That one moved away again, the scene runs to it, or to the end once it is gone.
  CHECK_EQ(MoveClip(&clips, 1, 800, 1014), 1);
  CHECK(ClipsToTheEnd(&clips, 1014));
  CHECK_EQ(clips[0].length, 785);
  clips.pop_back();
  CHECK(ClipsToTheEnd(&clips, 1014));
  CHECK_EQ(clips[0].length, 999);
  // The film made shorter cuts it.
  CHECK(ClipsToTheEnd(&clips, 600));
  CHECK_EQ(clips[0].length, 585);
  // Its end dragged short of the film's end: it keeps that length; dragged to the end again, it lasts to it.
  CHECK(ResizeClip(&clips, 0, 300, 600));
  CHECK(!clips[0].to_end);
  CHECK(!ClipsToTheEnd(&clips, 1014));
  CHECK_EQ(clips[0].length, 300);
  CHECK(ResizeClip(&clips, 0, 2000, 1014));
  CHECK(clips[0].to_end);
  CHECK_EQ(clips[0].length, 999);
  // A plain clip is as long as it was given.
  std::vector<Clip> plain;
  PlaceClip(&plain, Make(0, 60, "Kneel"), 600);
  CHECK(!ClipsToTheEnd(&plain, 1000));
  CHECK_EQ(plain[0].length, 60);
  // In a shot: every actor's.
  Shot shot;
  shot.length = 900;
  Item actor;
  actor.clips = {scene};
  actor.clips[0].start = 0;
  actor.clips[0].length = 10;
  shot.items.push_back(actor);
  CHECK(KeepClipsToTheEnd(&shot));
  CHECK_EQ(shot.items[0].clips[0].length, 900);
}

void PlacingIsRefusedWithoutRoomOrLabel() {
  std::vector<Clip> clips;
  CHECK_EQ(PlaceClip(&clips, Make(0, 10, ""), 600), -1);
  PlaceClip(&clips, Make(0, 600), 600);
  CHECK_EQ(PlaceClip(&clips, Make(300, 10), 600), -1);
  CHECK_EQ(clips.size(), size_t{1});
  // The shot's end cuts a clip, and a start beyond it is brought inside.
  std::vector<Clip> late;
  CHECK_EQ(PlaceClip(&late, Make(590, 100), 600), 0);
  CHECK_EQ(late[0].length, 10);
  std::vector<Clip> beyond;
  CHECK_EQ(PlaceClip(&beyond, Make(900, 100), 600), 0);
  CHECK_EQ(beyond[0].start, 599);
  CHECK_EQ(beyond[0].length, 1);
  CHECK_EQ(PlaceClip(nullptr, Make(0, 10), 600), -1);
}

// Dragged past another a few frames at a time, a performance keeps its length, and what it cut on its way comes back. Fails if each step
// goes on from what the last one left: it came out as long as the gap it went through.
void ADragKeepsTheLength() {
  std::vector<Clip> taken;
  PlaceClip(&taken, Make(0, 50, "A"), 600);
  PlaceClip(&taken, Make(60, 50, "B"), 600);
  std::vector<Clip> now = taken;
  int at = 0;
  for (int start = 1; start <= 200; ++start) {
    at = DragClip(taken, 0, start, 600, &now);
    CHECK(at >= 0 && now.size() == 2 && now[static_cast<size_t>(at)].label == "A");
    if (start >= 20 && start < 60) CHECK(now[0].length == std::min(50, 60 - start));   // in the gap it is as long as there is room
  }
  CHECK(at == 1 && now[1].start == 200 && now[1].length == 50 && now[0].start == 60 && now[0].length == 50);
  // Over the film's end and back, and to where it was.
  CHECK(DragClip(taken, 0, 590, 600, &now) == 1 && now[1].length == 10);
  CHECK(DragClip(taken, 0, 300, 600, &now) == 1 && now[1].length == 50);
  CHECK(DragClip(taken, 0, 0, 600, &now) == 0 && now[0].start == 0 && now[0].length == 50 && now[1].start == 60);
  // One that lasts to the end is cut by what is dragged into it, and is whole again once that has gone.
  std::vector<Clip> scene;
  PlaceClip(&scene, Make(0, 20, "A"), 600);
  Clip lasting = Make(40, 560, "Scene");
  lasting.to_end = true;
  scene.push_back(lasting);
  CHECK(DragClip(scene, 0, 300, 600, &now) == 1 && now[0].length == 260);
  CHECK(DragClip(scene, 0, 10, 600, &now) == 0 && now[1].start == 40 && now[1].length == 560);
  // Taken from where it cuts one, that one grows along at once. Fails if it waits for the film to do it: each redraw cut it again, and
  // the film was changed twice a picture for as long as the button was held.
  std::vector<Clip> behind;
  lasting = Make(0, 600, "Scene");
  lasting.to_end = true;
  PlaceClip(&behind, lasting, 600);
  PlaceClip(&behind, Make(100, 50, "A"), 600);
  CHECK(behind.size() == 2 && behind[0].length == 100);
  CHECK(DragClip(behind, 1, 300, 600, &now) == 1 && now[0].length == 300 && now[1].start == 300 && now[1].length == 50);
  CHECK(!ClipsToTheEnd(&now, 600));
  std::vector<Clip> held_still;
  CHECK(DragClip(behind, 1, 300, 600, &held_still) == 1 && held_still[0].length == now[0].length && held_still[1].start == now[1].start);
  CHECK(DragClip(behind, 1, 50, 600, &now) == 1 && now[0].length == 50 && !ClipsToTheEnd(&now, 600));
  CHECK(DragClip(behind, 1, 100, 600, &now) == 1 && now[0].length == 100 && !ClipsToTheEnd(&now, 600));   // back where it was
  // Where there is no room the last one that had some stays.
  std::vector<Clip> full;
  PlaceClip(&full, Make(0, 10, "A"), 30);
  PlaceClip(&full, Make(15, 15, "B"), 30);
  CHECK(DragClip(full, 0, 5, 30, &now) == 0 && now[0].start == 5);
  CHECK(DragClip(full, 0, 20, 30, &now) == -1 && now[0].start == 5 && now[0].length == 10);
  CHECK(DragClip(full, 2, 5, 30, &now) == -1 && DragClip(full, -1, 5, 30, &now) == -1);
}

void MovingAndResizing() {
  std::vector<Clip> clips;
  PlaceClip(&clips, Make(0, 50, "A"), 600);
  PlaceClip(&clips, Make(100, 50, "B"), 600);
  // Past the other: it changes places in the order and keeps its length.
  CHECK_EQ(MoveClip(&clips, 0, 200, 600), 1);
  CHECK_EQ(clips[1].label, std::string("A"));
  CHECK_EQ(clips[1].start, 200);
  CHECK_EQ(clips[1].length, 50);
  // Into the other: it lands behind it.
  CHECK_EQ(MoveClip(&clips, 1, 120, 600), 1);
  CHECK_EQ(clips[1].start, 150);
  // Where there is no room it stays.
  std::vector<Clip> full;
  PlaceClip(&full, Make(0, 10, "A"), 20);
  PlaceClip(&full, Make(10, 10, "B"), 20);
  CHECK_EQ(MoveClip(&full, 0, 15, 20), 0);
  CHECK_EQ(full[0].start, 0);
  CHECK_EQ(MoveClip(&full, 5, 0, 20), -1);

  CHECK(!ResizeClip(&clips, 0, 500, 600));   // B begins at 100 and A, right behind it, at 150
  CHECK_EQ(clips[0].length, 50);
  CHECK(ResizeClip(&clips, 1, 1000, 600));
  CHECK_EQ(clips[1].length, 450);
  CHECK(ResizeClip(&clips, 1, 0, 600));
  CHECK_EQ(clips[1].length, 1);
  CHECK(!ResizeClip(&clips, 1, 1, 600));
  CHECK(!ResizeClip(&clips, 7, 10, 600));
}

void ClipAtTime() {
  std::vector<Clip> clips;
  PlaceClip(&clips, Make(10, 20), 600);
  CHECK_EQ(ClipAt(clips, 9.9), -1);
  CHECK_EQ(ClipAt(clips, 10.0), 0);
  CHECK_EQ(ClipAt(clips, 29.9), 0);
  CHECK_EQ(ClipAt(clips, 30.0), -1);
}

Shot ShotWith(std::vector<Clip> first, std::vector<Clip> second = {}) {
  Shot shot;
  shot.length = 600;
  Item camera;
  camera.id = 1;
  camera.kind = ItemKind::Camera;
  camera.clips = {Make(0, 100, "Not an actor's")};
  shot.items.push_back(camera);
  Item a;
  a.id = 2;
  a.kind = ItemKind::Actor;
  a.clips = std::move(first);
  shot.items.push_back(a);
  Item b;
  b.id = 3;
  b.kind = ItemKind::Actor;
  b.clips = std::move(second);
  shot.items.push_back(b);
  return shot;
}

void SixtiethsIntoAClip() {
  const Clip clip = Make(10, 48);
  CHECK_EQ(SixtiethsInto(clip, 10.0, 24), 0);
  CHECK_EQ(SixtiethsInto(clip, 22.0, 24), 30);    // half a second in
  CHECK_EQ(SixtiethsInto(clip, 10.5, 24), 1);     // a part of a frame counts
  CHECK_EQ(SixtiethsInto(clip, 4.0, 24), 0);      // before it
  CHECK_EQ(SixtiethsInto(clip, 34.0, 30), 48);    // another film's rate: 24 frames of 30 a second
  CHECK_EQ(SixtiethsInto(clip, 22.0, 0), 720);    // a rate of none counts as a frame a second
}

// The soldiers of ShotWith's two actors.
uint64_t OneEach(int item) { return item == 2 ? 0xA : item == 3 ? 0xB : 0; }

bool Is(const ClipOrder& order, int item, ClipOrder::What what, const char* cue = "", int sixtieths = 0) {
  return order.item == item && order.what == what && order.cue == cue && order.sixtieths == sixtieths;
}

void StandingPosesAtThePlayhead() {
  // A's clip runs from frame 10 for 48 frames of 24 a second; B has none.
  const Shot shot = ShotWith({Make(10, 48, "Kneel")});
  ClipFollower follower;
  // Before the clip: nobody is asked anything.
  CHECK(follower.Tick(shot, 0, 24, FilmPace::Standing, OneEach).empty());
  // The playhead inside it: he stands at that moment of the cue, asked once.
  std::vector<ClipOrder> orders = follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 30));
  CHECK(!orders.empty() && orders[0].soldier == 0xA);
  CHECK(follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach).empty());
  // Moved: posed anew. A move of less than a 60th asks for nothing.
  orders = follower.Tick(shot, 34, 24, FilmPace::Standing, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 60));
  CHECK(follower.Tick(shot, 34.1, 24, FilmPace::Standing, OneEach).empty());
  // Out of the clip past its end: he holds its last moment, once (ScrubbingOverAClipsEdge).
  orders = follower.Tick(shot, 58, 24, FilmPace::Standing, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 119));
  CHECK(follower.Tick(shot, 80, 24, FilmPace::Standing, OneEach).empty());
}

// Regression: every crossing of a clip's start ended his cue and took it up again,
// and each took a blend, for which a frozen world was run at half speed for 0.6 s (measured live: a
// drag over frame 30 and back, six crossings, six such runs). While the film stands, one posed in a
// clip holds its nearer edge when the playhead leaves it, and nothing is ended or taken up anew.
void ScrubbingOverAClipsEdge() {
  const Shot shot = ShotWith({Make(10, 48, "Kneel")});
  ClipFollower follower;
  CHECK(follower.Tick(shot, 5, 24, FilmPace::Standing, OneEach).empty());   // never posed: nothing to hold
  std::vector<ClipOrder> orders = follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 30));
  // Back over the start: its first moment, once.
  orders = follower.Tick(shot, 8, 24, FilmPace::Standing, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 0));
  CHECK(follower.Tick(shot, 3, 24, FilmPace::Standing, OneEach).empty());
  CHECK(follower.Tick(shot, 9.9, 24, FilmPace::Standing, OneEach).empty());
  CHECK(follower.Tick(shot, 10, 24, FilmPace::Standing, OneEach).empty());   // the start itself is that moment
  orders = follower.Tick(shot, 11, 24, FilmPace::Standing, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 2));
  // The film plays from before the clip: he is let go until it begins, as before.
  follower.Tick(shot, 4, 24, FilmPace::Standing, OneEach);
  orders = follower.Tick(shot, 4.1, 24, FilmPace::Running, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::End));
  // A film that plays on slowly lets him go past the end as well.
  ClipFollower slow;
  slow.Tick(shot, 50, 24, FilmPace::Standing, OneEach);
  orders = slow.Tick(shot, 58.2, 24, FilmPace::Slow, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::End));
  // The clip he holds is taken off: he ends it.
  Shot changed = shot;
  ClipFollower held;
  held.Tick(changed, 22, 24, FilmPace::Standing, OneEach);
  held.Tick(changed, 5, 24, FilmPace::Standing, OneEach);
  changed.items[1].clips.clear();
  orders = held.Tick(changed, 5, 24, FilmPace::Standing, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::End));
}

void RunningPlaysTheCues() {
  const Shot shot = ShotWith({Make(10, 20, "Kneel"), Make(30, 10, "Wave"), Make(100, 5, "Kneel")});
  ClipFollower follower;
  CHECK(follower.Tick(shot, 9.8, 24, FilmPace::Running, OneEach).empty());
  // The time reaches the clip: its cue from the start, asked once.
  std::vector<ClipOrder> orders = follower.Tick(shot, 10.1, 24, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Play, "Kneel", 0));
  for (double time = 10.2; time < 29.95; time += 0.1) {
    CHECK(follower.Tick(shot, time, 24, FilmPace::Running, OneEach).empty());
  }
  // The next clip begins where it ends: the next cue takes its place, with no end between.
  orders = follower.Tick(shot, 30.0, 24, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Play, "Wave", 0));
  for (double time = 30.1; time < 39.95; time += 0.1) {
    CHECK(follower.Tick(shot, time, 24, FilmPace::Running, OneEach).empty());
  }
  // That one ends on nothing.
  orders = follower.Tick(shot, 40.0, 24, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::End));
  CHECK(follower.Tick(shot, 40.1, 24, FilmPace::Running, OneEach).empty());
  // The same cue in a later clip is played anew.
  follower.Tick(shot, 99.9, 24, FilmPace::Running, OneEach);
  orders = follower.Tick(shot, 100.2, 24, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Play, "Kneel", 0));
}

void StartedInsideAClipItGoesOnFromThere() {
  const Shot shot = ShotWith({Make(10, 48, "Kneel")});
  ClipFollower follower;
  follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  // The film starts with the playhead inside the clip: the cue from that moment on.
  std::vector<ClipOrder> orders = follower.Tick(shot, 22.1, 24, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Play, "Kneel", 30));
  CHECK(follower.Tick(shot, 23, 24, FilmPace::Running, OneEach).empty());
  // Held by the frozen world: he stands where the film stands.
  orders = follower.Tick(shot, 34, 24, FilmPace::Standing, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 60));
  // And on again.
  orders = follower.Tick(shot, 34, 24, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Play, "Kneel", 60));
}

void TheTimeMovedWhileItRuns() {
  const Shot shot = ShotWith({Make(10, 480, "Kneel")});
  ClipFollower follower;
  follower.Tick(shot, 10, 24, FilmPace::Running, OneEach);
  CHECK(follower.Tick(shot, 15, 24, FilmPace::Running, OneEach).empty());   // a step of under a quarter of a second
  // Back: the cue from where the time now is.
  std::vector<ClipOrder> orders = follower.Tick(shot, 12, 24, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Play, "Kneel", 5));
  // Far ahead in one step: again.
  orders = follower.Tick(shot, 58, 24, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Play, "Kneel", 120));
}

// Regression: a film that played through a frozen world asked nothing of its actors, and every one stood as
// he was until the world ran. Now each is posed at the moment the film reaches, in parts of a 60th as
// fine as the film's speed asks, as a slowed world has them; past his clip he ends
// it, as in a film that runs.
void ThroughAFrozenWorldEveryActorIsPosed() {
  const Shot shot = ShotWith({Make(10, 48, "Kneel")});
  ClipFollower follower;
  follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  std::vector<ClipOrder> orders = follower.Tick(shot, 30, 24, FilmPace::ThroughFrozen, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 50));
  CHECK(follower.Tick(shot, 30.1, 24, FilmPace::ThroughFrozen, OneEach).empty());   // under a 60th on
  // At a quarter of the film's speed, in quarters of a 60th: 50.25 60ths in.
  orders = follower.Tick(shot, 30.1, 24, FilmPace::ThroughFrozen, OneEach, 4);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 50));
  CHECK(!orders.empty() && orders[0].substeps == 4 && orders[0].units == 201);
  // Past the clip's end: he ends it.
  orders = follower.Tick(shot, 70, 24, FilmPace::ThroughFrozen, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::End));
  // A world that runs again mid-film: the clips are taken up where the film is.
  ClipFollower other;
  other.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  other.Tick(shot, 30, 24, FilmPace::ThroughFrozen, OneEach);
  orders = other.Tick(shot, 34, 24, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Play, "Kneel", 60));
}

void OnlyActorsWithClipsAndSoldiers() {
  // B has a clip and no soldier yet; the camera's clips are nobody's.
  const Shot shot = ShotWith({Make(10, 48, "Kneel")}, {Make(10, 48, "Wave")});
  ClipFollower follower;
  std::vector<ClipOrder> orders =
      follower.Tick(shot, 22, 24, FilmPace::Standing, [](int item) { return item == 2 ? uint64_t{0xA} : uint64_t{0}; });
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && orders[0].item == 2);
  // B is given a soldier: he is posed too.
  orders = follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 3, ClipOrder::What::Pose, "Wave", 30) && orders[0].soldier == 0xB);
  // A is given another soldier: the one he had ends it, the new one is posed.
  orders = follower.Tick(shot, 22, 24, FilmPace::Standing,
                         [](int item) { return item == 2 ? uint64_t{0xC} : item == 3 ? uint64_t{0xB} : uint64_t{0}; });
  CHECK_EQ(orders.size(), size_t{2});
  CHECK(orders.size() == 2 && Is(orders[0], 2, ClipOrder::What::End) && orders[0].soldier == 0xA);
  CHECK(orders.size() == 2 && Is(orders[1], 2, ClipOrder::What::Pose, "Kneel", 30) && orders[1].soldier == 0xC);
  // B loses his: the soldier ends it.
  orders = follower.Tick(shot, 22, 24, FilmPace::Standing, [](int item) { return item == 2 ? uint64_t{0xC} : uint64_t{0}; });
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 3, ClipOrder::What::End) && orders[0].soldier == 0xB);
}

void ClipsChangedUnderThePlayhead() {
  Shot shot = ShotWith({Make(10, 48, "Kneel")});
  ClipFollower follower;
  follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  // Another cue on the clip: posed in that.
  shot.items[1].clips[0].label = "Wave";
  std::vector<ClipOrder> orders = follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Pose, "Wave", 30));
  // The clip moved under the playhead: the moment is another.
  shot.items[1].clips[0].start = 16;
  orders = follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Pose, "Wave", 15));
  // His clips taken off: he ends it.
  shot.items[1].clips.clear();
  orders = follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::End));
  // The actor taken out of the film while he is posed: the same.
  Shot again = ShotWith({Make(10, 48, "Kneel")});
  ClipFollower second;
  second.Tick(again, 22, 24, FilmPace::Standing, OneEach);
  again.items.erase(again.items.begin() + 1);
  orders = second.Tick(again, 22, 24, FilmPace::Standing, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::End) && orders[0].soldier == 0xA);
}

void LeavingEndsWhatWasAsked() {
  const Shot shot = ShotWith({Make(10, 48, "Kneel")}, {Make(100, 10, "Wave")});
  ClipFollower follower;
  follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);   // A posed, B in no clip
  ClipOrder asked;
  CHECK(follower.Asked(2, &asked) && Is(asked, 2, ClipOrder::What::Pose, "Kneel", 30));
  CHECK(!follower.Asked(3, &asked));
  std::vector<ClipOrder> orders = follower.Leave();
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::End) && orders[0].soldier == 0xA);
  CHECK(follower.Leave().empty());
  CHECK(!follower.Asked(2, &asked));
  // Back with the film as it stands: asked anew.
  orders = follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 30));
}

// A film that plays through a world too slow for the game's cues: every actor is posed at the
// moment the playhead is at, anew at each 60th, and played again once the world can keep up.
void ASlowWorldPosesEachMoment() {
  const Shot shot = ShotWith({Make(10, 48, "Kneel")});
  ClipFollower follower;
  CHECK(follower.Tick(shot, 9.9, 24, FilmPace::Slow, OneEach).empty());
  std::vector<ClipOrder> orders = follower.Tick(shot, 10.0, 24, FilmPace::Slow, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 0));
  // Less than a 60th further: nothing.
  CHECK(follower.Tick(shot, 10.3, 24, FilmPace::Slow, OneEach).empty());
  // The next 60th: posed there.
  orders = follower.Tick(shot, 10.4, 24, FilmPace::Slow, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 1));
  // The world is fast enough again: played on from the moment.
  orders = follower.Tick(shot, 22, 24, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Play, "Kneel", 30));
  // And slow again: posed.
  orders = follower.Tick(shot, 22.5, 24, FilmPace::Slow, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 31));
  // Past the clip: ended.
  orders = follower.Tick(shot, 58, 24, FilmPace::Slow, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(!orders.empty() && Is(orders[0], 2, ClipOrder::What::End));
}

bool Step(const HandStep& step, HandStep::What what, int sixtieths = 0) {
  return step.what == what && (what == HandStep::What::Nothing || what == HandStep::What::End || step.sixtieths == sixtieths);
}

// A cue played by hand that the game plays at the world's own pace is left to it: nothing is
// asked of the film's clocks, so nothing has to be ended.
void AHandCueTheGameKeepsUpWith() {
  HandCueDriver driver(true);
  CHECK(Step(driver.Tick(0.0, true), HandStep::What::Nothing));
  CHECK(Step(driver.Tick(0.7, true), HandStep::What::Nothing));
  CHECK(Step(driver.Over(), HandStep::What::Nothing));
}

// One begun in a world too slow for it is posed at each 60th it reaches, played on from there when
// the world can keep up, and ended when it is over.
void AHandCueInASlowWorld() {
  HandCueDriver driver(false);
  CHECK(Step(driver.Tick(0.0, false), HandStep::What::Pose, 0));
  CHECK(Step(driver.Tick(0.01, false), HandStep::What::Nothing));
  CHECK(Step(driver.Tick(0.02, false), HandStep::What::Pose, 1));
  CHECK(Step(driver.Tick(0.025, false), HandStep::What::Nothing));
  CHECK(Step(driver.Tick(0.5, true), HandStep::What::Play, 30));
  CHECK(Step(driver.Tick(0.6, true), HandStep::What::Nothing));
  CHECK(Step(driver.Over(), HandStep::What::End));
  CHECK(Step(driver.Over(), HandStep::What::Nothing));   // once
}

// One the game was playing when the world was slowed: posed from where it is.
void AHandCueSlowedHalfway() {
  HandCueDriver driver(true);
  CHECK(Step(driver.Tick(0.3, true), HandStep::What::Nothing));
  CHECK(Step(driver.Tick(0.4, false), HandStep::What::Pose, 24));
  CHECK(Step(driver.Over(), HandStep::What::End));
}

void ASlowWorldPosesBetweenSixtieths() {
  const Shot shot = ShotWith({Make(10, 48, "Kneel")});
  ClipFollower follower;
  // 24 frames a second: a frame is 2.5 60ths. A quarter of a 60th is a tenth of a frame.
  std::vector<ClipOrder> orders = follower.Tick(shot, 10.0, 24, FilmPace::Slow, OneEach, 4);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 0) && orders[0].units == 0 &&
        orders[0].substeps == 4);
  CHECK(follower.Tick(shot, 10.05, 24, FilmPace::Slow, OneEach, 4).empty());   // an eighth of a 60th
  orders = follower.Tick(shot, 10.1, 24, FilmPace::Slow, OneEach, 4);
  CHECK(orders.size() == 1 && orders[0].units == 1 && orders[0].sixtieths == 0);
  orders = follower.Tick(shot, 10.5, 24, FilmPace::Slow, OneEach, 4);
  CHECK(orders.size() == 1 && orders[0].units == 5 && orders[0].sixtieths == 1);
  // At the world's own pace there are no parts: whole 60ths, played.
  orders = follower.Tick(shot, 22, 24, FilmPace::Running, OneEach, 4);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Play, "Kneel", 30) && orders[0].substeps == 1 &&
        orders[0].units == 30);
  // Standing, the same.
  orders = follower.Tick(shot, 22.5, 24, FilmPace::Standing, OneEach, 4);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 31) && orders[0].substeps == 1 &&
        orders[0].units == 31);
}

// Regression. A cue played on
// him by hand (Perform) in a frozen world waited for the world, and Play Cine let it run at 0.1x: 15 s
// into the film, in the middle of his clip, the hand cue was over and its end stopped the film's cue
// under him; the keeper asked the cue out, the film asked for it again, and the two requests crossed.
// The film now takes an actor from a cue by hand without ending anything (plugin/director.cpp
// FollowClips), and a cue by hand that ends on an actor gives him back to the film: forgotten, he is
// asked again where the playhead is, with no end between.
void AnActorTheFilmForgetsIsAskedAgain() {
  const Shot shot = ShotWith({Make(10, 48, "Kneel")});
  ClipFollower follower;
  std::vector<ClipOrder> orders = follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 30));
  CHECK(follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach).empty());
  follower.Forget(2);
  CHECK(!follower.Asked(2, nullptr));
  orders = follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 30));
  // Forgotten outside his clips: nothing at all, not even an end (what has him is not the film's).
  follower.Tick(shot, 80, 24, FilmPace::Standing, OneEach);
  follower.Forget(2);
  CHECK(follower.Tick(shot, 80, 24, FilmPace::Standing, OneEach).empty());
  CHECK(follower.Tick(shot, 90, 24, FilmPace::Running, OneEach).empty());
  follower.Forget(7);   // one it never asked: nothing
  CHECK(follower.Leave().empty());
}

// Regression (2026-12-09, found in the actor stability audit): the follower asks each thing once, and
// an order the stage refused was never asked again. Right after a swap (or a level change) the stage
// refuses every one until it has read the level, about 9 s: the actors stood out of their poses until
// the playhead moved, and a film played from inside a clip never had him play it at all. Once a reading
// is done, each actor whose last order was refused is asked again, from where the playhead is.
void AnOrderRefusedBeforeTheLevelWasReadIsAskedAgainAfter() {
  // A film playing from inside his clip: the Play is refused, the film goes on in step, and the follower
  // would never ask it again. Forgotten, he plays it from where the playhead is.
  const Shot shot = ShotWith({Make(10, 48, "Kneel")});
  ClipFollower follower;
  std::vector<ClipOrder> orders = follower.Tick(shot, 22, 24, FilmPace::Running, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Play, "Kneel", 30));
  CHECK(follower.Tick(shot, 22.5, 24, FilmPace::Running, OneEach).empty());   // in step: asked once
  follower.Forget(2);
  orders = follower.Tick(shot, 23, 24, FilmPace::Running, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Play, "Kneel", 32));
}

// Regression (2026-12-09, found in the actor stability audit): a clip's time scale (+0x50) is the
// clip's own, shared by every actor posed in it (every copy of a cue, every walker of one gait), and
// each pose wrote the cut its own actor wanted. Two walkers of one gait at paces 1 and 0.7, or one actor
// at half speed beside another at full, wrote 1 and 1/2 in turn, and each one's held clock was read at
// the other's scale: the wrong leg, or slow motion. Every actor in one clip is posed in one cut, and
// while one of them plays it the others are posed in whole 60ths.
void ActorsInOneClipArePosedInOneCut() {
  Clip half = Make(10, 48, "Kneel");
  half.speed = 0.5f;
  const Shot shot = ShotWith({half}, {Make(10, 48, "Kneel")});
  ClipFollower follower;
  // Standing in both: A at half speed wants halves of a 60th, and B is posed in halves too.
  std::vector<ClipOrder> orders = follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach);
  CHECK(orders.size() == 2);
  CHECK(orders.size() == 2 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 15) && orders[0].substeps == 2 &&
        orders[0].units == 30);
  CHECK(orders.size() == 2 && Is(orders[1], 3, ClipOrder::What::Pose, "Kneel", 30) && orders[1].substeps == 2 &&
        orders[1].units == 60);
  CHECK(follower.Tick(shot, 22, 24, FilmPace::Standing, OneEach).empty());
  // Played: B plays the clip on the game's clock, and A is posed in whole 60ths beside him.
  orders = follower.Tick(shot, 23, 24, FilmPace::Running, OneEach);
  CHECK(orders.size() == 2 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 16) && orders[0].substeps == 1 &&
        orders[0].units == 16);
  CHECK(orders.size() == 2 && Is(orders[1], 3, ClipOrder::What::Play, "Kneel", 32));
  // Another clip is no matter: each actor alone in his is posed in his own cut.
  Clip other = Make(10, 48, "Crouch");
  const Shot apart = ShotWith({half}, {other});
  ClipFollower alone;
  orders = alone.Tick(apart, 22, 24, FilmPace::Standing, OneEach);
  CHECK(orders.size() == 2 && orders[0].substeps == 2 && orders[1].substeps == 1);
}

void AHandCueInASlowWorldIsPosedBetweenSixtieths() {
  HandCueDriver driver(false);
  HandStep step = driver.Tick(0.0, false, 4);
  CHECK(Step(step, HandStep::What::Pose, 0) && step.units == 0 && step.substeps == 4);
  CHECK(Step(driver.Tick(0.002, false, 4), HandStep::What::Nothing));   // under a quarter of a 60th
  step = driver.Tick(0.005, false, 4);
  CHECK(Step(step, HandStep::What::Pose, 0) && step.units == 1);
  step = driver.Tick(0.02, false, 4);
  CHECK(Step(step, HandStep::What::Pose, 1) && step.units == 4);
  step = driver.Tick(0.5, true, 4);   // the world keeps up: played, in whole 60ths
  CHECK(Step(step, HandStep::What::Play, 30) && step.substeps == 1 && step.units == 30);
}

// A clip at a slower rate (the stride of a walk at a gentler pace, core/walk_plan.h WithStrides) shows
// that much of the clip for each 60th of the film. The game plays a cue at its own rate, so such a
// clip is posed, even while the film runs, in as many parts of a 60th as move it at every 60th.
void AClipAtASlowerRateIsPosedAtItsOwnMoment() {
  Clip slow = Make(0, 600, "C_Walk");
  slow.rate = 0.5f;
  CHECK_EQ(SixtiethsInto(slow, 120, 60), 60);   // two seconds in: one second of the clip
  CHECK_EQ(SixtiethsInto(Make(0, 600), 120, 60), 120);
  const Shot shot = ShotWith({slow});
  ClipFollower follower;
  std::vector<ClipOrder> orders = follower.Tick(shot, 10, 60, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK(orders[0].what == ClipOrder::What::Pose);
  CHECK_EQ(orders[0].substeps, 2);
  CHECK_EQ(orders[0].units, 10);   // 5 60ths of the clip, in halves
  CHECK_EQ(orders[0].sixtieths, 5);
  // A new pose at each 60th of the film.
  orders = follower.Tick(shot, 11, 60, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK_EQ(orders[0].units, 11);
  CHECK(follower.Tick(shot, 11.2, 60, FilmPace::Running, OneEach).empty());
  // Slowed or through a frozen world, the parts the pace asks for are cut finer by the rate.
  ClipFollower frozen;
  orders = frozen.Tick(shot, 10, 60, FilmPace::ThroughFrozen, OneEach, 4);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK_EQ(orders[0].substeps, 8);
  CHECK_EQ(orders[0].units, 40);
  // Standing, the pose is the clip's moment too.
  ClipFollower standing;
  orders = standing.Tick(shot, 120, 60, FilmPace::Standing, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  CHECK_EQ(orders[0].sixtieths, 60);
}

// Regression: a walk's stride was timed by the film's clock at
// the walk's pace while he gathered and lost speed by the plan, so his feet slid at every start and
// stop, and the game walked him itself at some paces and not at others. A stride locked to the ground
// he covers (Clip::moment, set by WithStrides) is posed at that moment of its cycle whatever the pace:
// the same pose for the same time, played, scrubbed, slowed or through a frozen world.
void AStrideLockedToTheGroundIsPosedAtItsMoment() {
  Clip stride = Make(0, 600, "C_Walk");
  stride.rate = 0.5f;
  stride.moment = 37.3;
  const Shot shot = ShotWith({stride});
  for (const auto pace : {FilmPace::Running, FilmPace::Slow, FilmPace::Standing, FilmPace::ThroughFrozen}) {
    ClipFollower pinned;
    const auto pose = pinned.Tick(shot, 10, 60, pace, OneEach, 4, 8);
    CHECK(pose.size() == 1 && pose[0].substeps == 8 && pose[0].units == 298);
  }
  ClipFollower running;
  std::vector<ClipOrder> orders = running.Tick(shot, 10, 60, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  if (orders.size() != 1) return;
  CHECK(orders[0].what == ClipOrder::What::Pose);
  CHECK_EQ(orders[0].substeps, 2);
  CHECK_EQ(orders[0].units, 74);   // 37.3 60ths in halves, whatever the film's time says
  CHECK_EQ(orders[0].sixtieths, 37);
  // The same moment asks nothing more; the next part of a 60th asks again.
  CHECK(running.Tick(shot, 11, 60, FilmPace::Running, OneEach).empty());
  Shot on = shot;
  on.items[1].clips[0].moment = 37.6;   // items[0] is the camera
  orders = running.Tick(on, 12, 60, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  if (orders.size() != 1) return;
  CHECK_EQ(orders[0].units, 75);
  // Standing, slowed or through a frozen world: the same moment, the parts as the pace asks.
  for (const FilmPace pace : {FilmPace::Standing, FilmPace::Slow, FilmPace::ThroughFrozen}) {
    ClipFollower other;
    orders = other.Tick(shot, 10, 60, pace, OneEach, 4);
    CHECK_EQ(orders.size(), size_t{1});
    if (orders.size() != 1) return;
    CHECK(orders[0].what == ClipOrder::What::Pose);
    CHECK_EQ(orders[0].sixtieths, 37);
    CHECK_EQ(orders[0].units, static_cast<int>(37.3 * orders[0].substeps));
  }
  // At the gait's own pace (rate 1) it is posed too, never handed to the game to play on its clock.
  Clip brisk = stride;
  brisk.rate = 1.0f;
  ClipFollower full;
  orders = full.Tick(ShotWith({brisk}), 10, 60, FilmPace::Running, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  if (orders.size() != 1) return;
  CHECK(orders[0].what == ClipOrder::What::Pose);
  CHECK_EQ(orders[0].sixtieths, 37);
  // Standing past its end, one posed in it holds the moment it ends at (the walk's whole ground).
  ClipFollower edge;
  CHECK_EQ(edge.Tick(shot, 300, 60, FilmPace::Standing, OneEach).size(), size_t{1});
  Shot after = shot;
  after.items[1].clips[0].moment = 120.0;
  orders = edge.Tick(after, 700, 60, FilmPace::Standing, OneEach);
  CHECK_EQ(orders.size(), size_t{1});
  if (orders.size() != 1) return;
  CHECK(orders[0].what == ClipOrder::What::Pose);
  CHECK_EQ(orders[0].sixtieths, 120);
}

// The user's list (2026-12-08): "Actor ideas: 30 ranked; the top one is speed, reverse and freeze on a
// performance". A clip has a speed, a direction, a point of its cue it begins at and a freeze frame of
// its own, saved with the film; the moment it shows follows from them.
void AClipsSpeedDirectionInPointAndFreeze() {
  // From frame 10 for 48 frames of 24 a second: two seconds, 120 60ths of its cue.
  Clip clip = Make(10, 48);
  CHECK(ClipMoment(clip, 22, 24) == 30.0);
  CHECK(ClipMoment(clip, 4, 24) == 0.0);     // before it: the moment it begins at
  CHECK(ClipMoment(clip, 90, 24) == 120.0);  // after it: the moment it ends at
  // Half as fast: half a second of the film is a quarter of a second of the cue.
  clip.speed = 0.5f;
  CHECK(ClipMoment(clip, 22, 24) == 15.0);
  CHECK_EQ(SixtiethsInto(clip, 22, 24), 15);
  clip.speed = 2.0f;
  CHECK_EQ(SixtiethsInto(clip, 22, 24), 60);
  // A speed that is no speed is 1; one past the ends is held to them.
  clip.speed = std::numeric_limits<float>::quiet_NaN();
  CHECK_EQ(SixtiethsInto(clip, 22, 24), 30);
  clip.speed = 0.0f;
  CHECK_EQ(SixtiethsInto(clip, 22, 24), 30);
  clip.speed = 40.0f;
  CHECK_EQ(SixtiethsInto(clip, 22, 24), static_cast<int>(30 * kFastestClipSpeed));
  clip.speed = 0.01f;
  CHECK(std::fabs(ClipMoment(clip, 22, 24) - 30.0 * static_cast<double>(kSlowestClipSpeed)) < 1e-6);
  // Begun 20 60ths into its cue.
  clip = Make(10, 48);
  clip.in = 20;
  CHECK_EQ(SixtiethsInto(clip, 10, 24), 20);
  CHECK_EQ(SixtiethsInto(clip, 22, 24), 50);
  CHECK_EQ(SixtiethsInto(clip, 4, 24), 20);
  // Reversed: from where it would end back to where it begins.
  clip = Make(10, 48);
  clip.reverse = true;
  CHECK(ClipMoment(clip, 10, 24) == 120.0);
  CHECK(ClipMoment(clip, 22, 24) == 90.0);
  CHECK(ClipMoment(clip, 58, 24) == 0.0);
  CHECK(ClipMoment(clip, 4, 24) == 120.0);
  CHECK(ClipMoment(clip, 90, 24) == 0.0);
  // Reversed, begun 20 in, half as fast: a minute of 60ths from 80 back to 20.
  clip.in = 20;
  clip.speed = 0.5f;
  CHECK(ClipMoment(clip, 10, 24) == 80.0);
  CHECK(ClipMoment(clip, 22, 24) == 65.0);
  CHECK(ClipMoment(clip, 58, 24) == 20.0);
  // Frozen: the moment it begins at, all through, whatever its speed or direction.
  clip.hold = true;
  CHECK(ClipMoment(clip, 10, 24) == 20.0 && ClipMoment(clip, 40, 24) == 20.0 && ClipMoment(clip, 90, 24) == 20.0);
  // A negative in point is the cue's start.
  Clip early = Make(0, 24);
  early.in = -30;
  CHECK(ClipMoment(early, 0, 24) == 0.0);
  // As the game plays it: forward at its own pace, not frozen, not locked to the ground. An in point
  // alone is played from there.
  Clip plain = Make(0, 24);
  CHECK(GamePlaysClip(plain));
  plain.in = 40;
  CHECK(GamePlaysClip(plain));
  Clip other = plain;
  other.speed = 0.5f;
  CHECK(!GamePlaysClip(other));
  other = plain;
  other.reverse = true;
  CHECK(!GamePlaysClip(other));
  other = plain;
  other.hold = true;
  CHECK(!GamePlaysClip(other));
  other = plain;
  other.rate = 0.5f;
  CHECK(!GamePlaysClip(other));
  other = plain;
  other.moment = 3.0;
  CHECK(!GamePlaysClip(other));
}

// The game plays a cue only forward at its own pace, so a clip at another speed, reversed or frozen is
// posed by the director at its moment even while the film runs, as a walk's stride is.
void ASpedReversedOrFrozenClipIsPosed() {
  // Twice as fast, 60 frames a second: two 60ths of the cue at each 60th of the film.
  Clip fast = Make(0, 120, "Kneel");
  fast.speed = 2.0f;
  ClipFollower running;
  std::vector<ClipOrder> orders = running.Tick(ShotWith({fast}), 10, 60, FilmPace::Running, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 20) && orders[0].substeps == 1);
  orders = running.Tick(ShotWith({fast}), 11, 60, FilmPace::Running, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 22));
  // Half as fast: in halves of a 60th, a new pose at each 60th of the film.
  Clip slow = Make(0, 120, "Kneel");
  slow.speed = 0.5f;
  ClipFollower halves;
  orders = halves.Tick(ShotWith({slow}), 10, 60, FilmPace::Running, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 5) && orders[0].substeps == 2 &&
        orders[0].units == 10);
  // A stride's rate and the clip's speed go together: a quarter, in quarters.
  slow.rate = 0.5f;
  ClipFollower quarters;
  orders = quarters.Tick(ShotWith({slow}), 10, 60, FilmPace::Running, OneEach);
  CHECK(orders.size() == 1 && orders[0].substeps == 4 && orders[0].units == 10);
  // Reversed: posed backward from its end.
  Clip back = Make(0, 60, "Kneel");
  back.reverse = true;
  ClipFollower reversed;
  orders = reversed.Tick(ShotWith({back}), 10, 60, FilmPace::Running, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 50));
  orders = reversed.Tick(ShotWith({back}), 11, 60, FilmPace::Running, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 49));
  // Frozen: posed once at its in point, then asked nothing while the film runs through it.
  Clip still = Make(0, 60, "Kneel");
  still.hold = true;
  still.in = 33;
  still.speed = 0.25f;
  ClipFollower frozen;
  orders = frozen.Tick(ShotWith({still}), 10, 60, FilmPace::Running, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 33) && orders[0].substeps == 1);
  for (double time = 10.5; time < 59.5; time += 0.5) {
    CHECK(frozen.Tick(ShotWith({still}), time, 60, FilmPace::Running, OneEach).empty());
  }
  // Begun later in its cue, at its own pace: the game plays it from there.
  Clip later = Make(0, 60, "Kneel");
  later.in = 40;
  ClipFollower played;
  orders = played.Tick(ShotWith({later}), 0.1, 60, FilmPace::Running, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Play, "Kneel", 40));
  // Standing before a reversed clip, he holds the moment it begins at (its end); after it, its start.
  ClipFollower standing;
  standing.Tick(ShotWith({back}), 30, 60, FilmPace::Standing, OneEach);
  orders = standing.Tick(ShotWith({back}), 70, 60, FilmPace::Standing, OneEach);
  CHECK(orders.size() == 1 && Is(orders[0], 2, ClipOrder::What::Pose, "Kneel", 0));
}

// The speed a slider gives is taken to a round one near it, so that 1x (as the game plays it), half and
// double are easy to find again; between them, to a hundredth.
void ASpeedFromTheSliderIsRounded() {
  CHECK(SnapClipSpeed(0.98f) == 1.0f && SnapClipSpeed(1.03f) == 1.0f);
  CHECK(SnapClipSpeed(0.49f) == 0.5f && SnapClipSpeed(2.06f) == 2.0f && SnapClipSpeed(0.252f) == 0.25f);
  CHECK(std::fabs(SnapClipSpeed(0.637f) - 0.64f) < 1e-6f);
  CHECK(std::fabs(SnapClipSpeed(1.234f) - 1.23f) < 1e-6f);
  CHECK(SnapClipSpeed(0.02f) == kSlowestClipSpeed && SnapClipSpeed(9.0f) == kFastestClipSpeed);
  CHECK(SnapClipSpeed(std::numeric_limits<float>::quiet_NaN()) == 1.0f);
}

// A clip made as long as its cue plays once from its in point at its speed: what "Fit length" does.
void AClipFitToItsCue() {
  Clip clip = Make(0, 10);
  CHECK_EQ(ClipFramesToPlay(clip, 120, 60), 120);   // two seconds at 60 frames a second
  CHECK_EQ(ClipFramesToPlay(clip, 120, 24), 48);
  clip.speed = 0.5f;
  CHECK_EQ(ClipFramesToPlay(clip, 120, 60), 240);   // half as fast: twice as long
  clip.in = 60;
  CHECK_EQ(ClipFramesToPlay(clip, 120, 60), 120);   // what is left of it from a second in
  clip.reverse = true;
  CHECK_EQ(ClipFramesToPlay(clip, 120, 60), 120);   // backward, the same stretch
  clip.in = 200;
  CHECK_EQ(ClipFramesToPlay(clip, 120, 60), 1);     // begun past its end: a frame
  // Not known, or a freeze frame (it has no length of its own): as long as it is.
  CHECK_EQ(ClipFramesToPlay(Make(0, 37), 0, 60), 37);
  Clip held = Make(0, 37);
  held.hold = true;
  CHECK_EQ(ClipFramesToPlay(held, 120, 60), 37);
}

}  // namespace

int main() {
  ASpeedFromTheSliderIsRounded();
  AClipFitToItsCue();
  AClipsSpeedDirectionInPointAndFreeze();
  ASpedReversedOrFrozenClipIsPosed();
  AStrideLockedToTheGroundIsPosedAtItsMoment();
  AClipAtASlowerRateIsPosedAtItsOwnMoment();
  DeathSupersedesAnOverlappingStride();
  PlacingKeepsOrderAndNeverOverlaps();
  ScenesLastToTheEnd();
  PlacingIsRefusedWithoutRoomOrLabel();
  ADragKeepsTheLength();
  MovingAndResizing();
  ClipAtTime();
  SixtiethsIntoAClip();
  StandingPosesAtThePlayhead();
  ScrubbingOverAClipsEdge();
  RunningPlaysTheCues();
  StartedInsideAClipItGoesOnFromThere();
  TheTimeMovedWhileItRuns();
  ThroughAFrozenWorldEveryActorIsPosed();
  OnlyActorsWithClipsAndSoldiers();
  ClipsChangedUnderThePlayhead();
  LeavingEndsWhatWasAsked();
  ASlowWorldPosesEachMoment();
  AHandCueTheGameKeepsUpWith();
  AHandCueInASlowWorld();
  AHandCueSlowedHalfway();
  ASlowWorldPosesBetweenSixtieths();
  AHandCueInASlowWorldIsPosedBetweenSixtieths();
  AnActorTheFilmForgetsIsAskedAgain();
  AnOrderRefusedBeforeTheLevelWasReadIsAskedAgainAfter();
  ActorsInOneClipArePosedInOneCut();
  return test::Finish("performance_tests");
}
