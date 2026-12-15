// A line answered from the last floor found (core/floor_guess.h).

#include "core/floor_guess.h"

#include <cmath>

#include "check.h"

using namespace gta6d;

namespace {
bool Near(float a, float b) { return std::fabs(a - b) < 5e-3f; }
}  // namespace

int main() {
  float hit[3] = {};
  // The pointer's line from the camera, as it was in the game when the bug was seen: the camera
  // 1.41 m above the floor. It meets the floor, not a place 1.7 m under the camera.
  const float camera[3] = {-1298.71f, 6.7652f, -441.70f};
  const float far_end[3] = {-1298.71f - 2.515f * 20, 6.7652f - 1.411f * 20, -441.70f - 5.01f * 20};
  CHECK(CrossesFloor(camera, far_end, 5.3541f, hit));
  CHECK(Near(hit[1], 5.3541f));
  CHECK(Near(hit[0], -1301.225f) && Near(hit[2], -446.71f));
  // Straight down onto it: the same place, at the floor's height.
  const float above[3] = {3.0f, 8.0f, -2.0f}, below[3] = {3.0f, -50.0f, -2.0f};
  CHECK(CrossesFloor(above, below, 5.0f, hit));
  CHECK(Near(hit[0], 3.0f) && Near(hit[1], 5.0f) && Near(hit[2], -2.0f));
  // A line that ends above the floor, one that starts below it going down, a level one and one into
  // the sky do not meet it.
  const float short_end[3] = {3.0f, 6.0f, -2.0f};
  CHECK(!CrossesFloor(above, short_end, 5.0f, hit));
  const float under[3] = {3.0f, 4.0f, -2.0f};
  CHECK(!CrossesFloor(under, below, 5.0f, hit));
  const float level[3] = {40.0f, 8.0f, -2.0f};
  CHECK(!CrossesFloor(above, level, 5.0f, hit));
  const float sky[3] = {3.0f, 400.0f, 90.0f};
  CHECK(!CrossesFloor(above, sky, 5.0f, hit));
  // Up through a ceiling's height from under it does meet that height: the line says, not the way.
  CHECK(CrossesFloor(under, above, 5.0f, hit));
  return test::Finish("floor_guess_tests");
}
