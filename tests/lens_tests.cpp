// The Look page's blur amount as the game's aperture (core/lens.h).

#include "core/lens.h"

#include <cmath>
#include <limits>

#include "check.h"

using namespace gta6d;

namespace {
bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }
}  // namespace

int main() {
  // The amounts the page and the film use, as apertures.
  CHECK(Near(FNumberOfBlur(1.0f), 1.4f));
  CHECK(Near(FNumberOfBlur(0.5f), 2.8f));
  CHECK(Near(FNumberOfBlur(0.1f), 14.0f));
  // More blur is a wider aperture, all the way down the range.
  float last = FNumberOfBlur(0.03f);
  for (float blur = 0.05f; blur <= 2.0f; blur += 0.05f) {
    const float now = FNumberOfBlur(blur);
    CHECK(now <= last);
    last = now;
  }
  // The widest the game shows a difference for: the top of the range is not asked for f/0.
  CHECK(Near(FNumberOfBlur(2.0f), 0.7f));
  CHECK(Near(FNumberOfBlur(50.0f), kWidestFNumber));
  // No blur is a sharp picture, and so is a number that is none.
  CHECK(FNumberOfBlur(0.0f) == kSharpFNumber);
  CHECK(FNumberOfBlur(-1.0f) == kSharpFNumber);
  CHECK(FNumberOfBlur(std::numeric_limits<float>::quiet_NaN()) == kSharpFNumber);
  return test::Finish("lens_tests");
}
