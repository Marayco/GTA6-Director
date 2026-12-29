// A walk's or a drive's bar dragged over the timeline: the others are pushed ahead of it, and are where they were once it is past.

#include <string>
#include <vector>

#include "check.h"
#include "core/bar_drag.h"
#include "core/drive_plan.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr int kFps = 60;

Walk AWalk(int start, float x) {
  Walk walk;
  walk.start = start;
  walk.points.push_back({x, 0, -3});
  return walk;
}
std::vector<Walk> Settled(std::vector<Walk> walks) {
  SettleWalks(&walks, {0, 0, 0}, 0, kFps, MeasuredGaits());
  return walks;
}
int StartOf(const std::vector<Walk>& walks, float x) {
  for (const Walk& walk : walks) {
    if (walk.points.front()[0] == x) return walk.start;
  }
  return -1;
}

// Two walks with a gap. The first is dragged over the second to behind it, a few frames at a time, and back. Fails if each step goes on
// from what the last one left: the second was pushed ahead for good, and the first never got past it.
void AWalkGetsPast() {
  std::vector<Walk> now = Settled({AWalk(0, 1), AWalk(0, 2)});
  now[1].start += 60;
  const int long_first = WalkBlocks(now, {0, 0, 0}, 0, kFps, MeasuredGaits())[0].frames;
  const int second = StartOf(now, 2);
  CHECK(long_first > 30 && second >= long_first + 60);
  BarDrag<Walk> drag;
  drag.Take(now, 0);
  CHECK(!drag.moved() && !drag.To(0, &now));
  int pushed = 0;
  for (int start = 4; start <= second + 400; start += 4) {
    CHECK(drag.To(start, &now) && drag.moved());
    now = Settled(now);
    pushed = std::max(pushed, StartOf(now, 2));
    if (start + long_first <= second) CHECK(StartOf(now, 1) == start && StartOf(now, 2) == second);
  }
  CHECK(pushed > second);                                                 // while it was in the way
  CHECK(StartOf(now, 2) == second && StartOf(now, 1) >= second + 390);   // past it: the other is where it was
  CHECK(!drag.To(second + 400, &now) || second % 4 != 0);
  CHECK(drag.To(0, &now) && StartOf(Settled(now), 1) == 0 && StartOf(Settled(now), 2) == second);
  drag.End();
  CHECK(!drag.held() && !drag.To(50, &now));
}

// The same of a vehicle's drives.
void ADriveGetsPast() {
  Item car;
  car.kind = ItemKind::Vehicle;
  car.kit = "Vehicles/Cars/tailgater/Tailgater";
  for (const float x : {10.0f, 20.0f}) {
    Drive drive;
    drive.start = x > 15 ? 2000 : 0;
    drive.points.push_back({x, 0, -30});
    car.drives.push_back(drive);
  }
  SettleDrives(&car, kFps);
  CHECK(car.drives.size() == 2 && car.drives[1].start == 2000);
  BarDrag<Drive> drag;
  drag.Take(car.drives, 0);
  for (int start = 10; start <= 2600; start += 10) {
    CHECK(drag.To(start, &car.drives));
    SettleDrives(&car, kFps);
  }
  const Drive& other = car.drives[0].points.front()[0] == 20 ? car.drives[0] : car.drives[1];
  CHECK(other.start == 2000);
}

// None held: a click beside every bar.
void NoneHeld() {
  std::vector<Walk> walks = {AWalk(0, 1)};
  BarDrag<Walk> drag;
  CHECK(!drag.To(5, &walks));
  drag.Take(walks, 3);
  CHECK(!drag.held() && !drag.To(5, &walks) && walks[0].start == 0);
}

}  // namespace

int main() {
  AWalkGetsPast();
  ADriveGetsPast();
  NoneHeld();
  return test::Finish("bar_drag_tests");
}
