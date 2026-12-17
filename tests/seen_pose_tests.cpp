// The camera's pose the presented picture was drawn from (core/seen_pose.h).

#include "check.h"
#include "core/seen_pose.h"

namespace gta6d {
namespace {

void TestThePictureIsDrawnWithAnOlderPose() {
  PoseHistory<int, 8> history;
  int pose = -1;
  CHECK(!history.Seen(10, 3, &pose));   // nothing given yet
  // One pose a presented frame: pose n given when n frames had been presented.
  for (int n = 0; n < 20; ++n) history.Push(static_cast<uint64_t>(n), n);
  CHECK(history.Seen(19, 0, &pose) && pose == 19);
  CHECK(history.Seen(19, 3, &pose) && pose == 16);
  CHECK(history.Seen(20, 3, &pose) && pose == 17);
  // Further back than is kept: none.
  CHECK(!history.Seen(19, 12, &pose));
}

void TestTwoPosesInOneFrameAndNoneInAnother() {
  // The scripts may run twice between two presents (or not at all): the newest old enough is taken.
  PoseHistory<int, 8> history;
  history.Push(5, 50);
  history.Push(5, 51);
  history.Push(7, 70);
  int pose = -1;
  CHECK(history.Seen(8, 3, &pose) && pose == 51);
  CHECK(history.Seen(10, 3, &pose) && pose == 70);
  CHECK(history.Seen(9, 3, &pose) && pose == 51);
  CHECK(history.count() == 3);
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::TestThePictureIsDrawnWithAnOlderPose();
  gta6d::TestTwoPosesInOneFrameAndNoneInAnother();
  return test::Finish("seen_pose_tests");
}
