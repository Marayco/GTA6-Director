// The camera's pose the presented picture was drawn from (core/seen_pose.h).

#include "check.h"
#include "core/seen_pose.h"

namespace gta6d {
namespace {

void TestThePictureIsDrawnWithAnOlderPose() {
  PoseHistory<int, 8> history;
  int pose = -1;
  CHECK(!history.Seen(10, &pose));   // nothing given yet
  for (int n = 0; n < 20; ++n) history.Push(static_cast<uint64_t>(n), n);
  CHECK(history.Seen(19, &pose) && pose == 19);
  CHECK(history.Seen(16, &pose) && pose == 16);
  CHECK(history.Seen(25, &pose) && pose == 19);
  // Further back than is kept: none.
  CHECK(!history.Seen(7, &pose));
}

void TestTwoPosesInOneFrameAndNoneInAnother() {
  // The newest old enough is taken.
  PoseHistory<int, 8> history;
  history.Push(5, 50);
  history.Push(5, 51);
  history.Push(7, 70);
  int pose = -1;
  CHECK(history.Seen(5, &pose) && pose == 51);
  CHECK(history.Seen(6, &pose) && pose == 51);
  CHECK(history.Seen(7, &pose) && pose == 70);
  CHECK(history.count() == 3);
  uint64_t frame = 0;
  CHECK(history.Back(0, &pose, &frame) && pose == 70 && frame == 7);
  CHECK(history.Back(2, &pose, &frame) && pose == 50 && frame == 5);
  CHECK(!history.Back(3, &pose, &frame));
  history.Clear();
  CHECK(!history.Seen(7, &pose));
}

// A game whose picture of the frame f is the present f + 3338, with some finished frames waiting.
struct Game {
  PictureFrame picture;
  uint64_t frame = 1000, presents = 1000 + 3338;
  double ms = 0;
  // One present with so many waiting before it; true when the frame in the picture is the right one.
  bool Present(uint64_t waiting, double took = 40) {
    ++presents;
    ms += took;
    frame = presents - 3338 + waiting;
    return picture.Present(presents, frame, frame, ms) == presents - 3338;
  }
};

void TestTheFrameInThePictureAtTheLimitAndBelowIt() {
  Game game;
  // At the frame rate's limit two wait, from the first present on.
  for (int i = 0; i < 100; ++i) CHECK(game.Present(2));
  // Below it none does, and it comes and goes.
  for (int i = 0; i < 100; ++i) CHECK(game.Present(0));
  for (int i = 0; i < 100; ++i) CHECK(game.Present(static_cast<uint64_t>(i * 7 % 3)));
}

void TestTheFrameInThePictureIsLearned() {
  // Started below the limit it is not known at first, and is from the limit on.
  Game game;
  CHECK(!game.Present(0));
  for (int i = 0; i < 10; ++i) game.Present(2);
  CHECK(game.Present(2));
  for (int i = 0; i < 100; ++i) CHECK(game.Present(0));
  // The game counts on without its scripts (its pause menu): nothing is learned from the last tick, which stays.
  const uint64_t tick = game.frame;
  for (uint64_t i = 1; i <= 50; ++i) game.picture.Present(game.presents + i, tick, tick + i, game.ms);
  game.presents += 50;
  CHECK(game.Present(0));
  CHECK(game.Present(2));
  // Presents without a frame of the game: right again once the limit and what is below it were seen.
  game.presents += 5;
  const auto moved = [&](uint64_t waiting) {
    ++game.presents;
    const uint64_t shown = game.presents - 3343;
    return game.picture.Present(game.presents, shown + waiting, shown + waiting, game.ms += 40) == shown;
  };
  moved(2);
  moved(0);
  CHECK(moved(0));
  CHECK(moved(2));
  CHECK(moved(1));
}

void TestOneMoreThatWaitedForAMoment() {
  Game game;
  CHECK(game.Present(2));
  for (int i = 0; i < 5; ++i) CHECK(game.Present(3));
  CHECK(game.Present(2));
  // For longer: one short from there on.
  for (int i = 0; i < 20; ++i) game.Present(3);
  CHECK(!game.Present(2));
  // Uneven frames say nothing of how many wait; even ones for a while do.
  for (int i = 0; i < 200; ++i) game.Present(1, i % 2 ? 34 : 39);
  CHECK(!game.Present(1));
  for (int i = 0; i < 200; ++i) game.Present(2, i % 40 == 9 ? 45 : i % 3 ? 33.1 : 33.7);   // a hitch now and then
  CHECK(game.Present(2, 33.3));
  CHECK(game.Present(0, 40));
  // Even with none waiting, or for a moment with one: not taken for the limit.
  for (int i = 0; i < 300; ++i) CHECK(game.Present(0, 40));
  for (int i = 0; i < 40; ++i) CHECK(game.Present(1, 33.3));
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::TestThePictureIsDrawnWithAnOlderPose();
  gta6d::TestTwoPosesInOneFrameAndNoneInAnother();
  gta6d::TestTheFrameInThePictureAtTheLimitAndBelowIt();
  gta6d::TestTheFrameInThePictureIsLearned();
  gta6d::TestOneMoreThatWaitedForAMoment();
  return test::Finish("seen_pose_tests");
}
