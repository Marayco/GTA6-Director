#include "core/fall_motion.h"

#include <cmath>

#include "check.h"

using namespace gta6d;

namespace {

constexpr double kStands = 1e-6, kStep = 1.0 / 24;

struct V { float v[3]; };
V Going(float x, float y, float z) { return {{x, y, z}}; }

// Somebody shot while a video is made. Fails if the push of a frame of no length is taken for how they fall, or if a
// step's own is not.
void NobodyIsFlungAway() {
  FallMotion fall;
  fall.Begin(100, Going(1, 0, 0).v);
  CHECK(!fall.Tick(kStands, Going(1, 0, 0).v));
  for (int i = 0; i < 40; ++i) CHECK(fall.Tick(kStands, Going(1, 45, -30).v));   // the shot's push, again in each of them
  CHECK(fall.velocity()[0] == 1 && fall.velocity()[1] == 0 && fall.velocity()[2] == 0);
  CHECK(!fall.Tick(kStep, Going(2, -3, 0).v));                                    // what a step makes of it is the fall
  CHECK(fall.velocity()[1] == -3);
  CHECK(fall.Tick(kStands, Going(2, 12, 0).v) && fall.velocity()[1] == -3);
}

// The game's own small corrections let a body come to lie.
void ItComesToLie() {
  FallMotion fall;
  fall.Begin(0, Going(0, 0, 0).v);
  CHECK(!fall.Tick(kStands, Going(0, 0.6f, 0).v));
  CHECK(!fall.Tick(kStands, Going(0.4f, -0.5f, 0).v));
  CHECK(fall.Tick(kStands, Going(0, NAN, 0).v));
  CHECK(fall.velocity()[1] == 0);
}

void ItEnds() {
  FallMotion fall;
  fall.Begin(50, Going(0, 0, 0).v);
  CHECK(!fall.Over(50) && !fall.Over(50 + FallMotion::kLasts));
  CHECK(fall.Over(50.1 + FallMotion::kLasts));
}

}  // namespace

int main() {
  NobodyIsFlungAway();
  ItComesToLie();
  ItEnds();
  return test::Finish("fall_motion_tests");
}
