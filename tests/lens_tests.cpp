// The Look page's blur amount as the game's aperture (core/lens.h).

#include "core/lens.h"
#include "core/scene_depth.h"
#include "core/cast.h"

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
  FocusPull pull;
  CHECK(Near(pull.Sample(0, 2, 0.4f), 2));
  CHECK(Near(pull.Sample(0, 8, 0.4f), 2));
  const float halfway = pull.Sample(0.2, 8, 0.4f);
  CHECK(halfway > 2 && halfway < 8);
  CHECK(Near(pull.Sample(0.2, 8, 0.4f), halfway));
  CHECK(Near(pull.Sample(0.3, 0, 0.4f), halfway));
  CHECK(Near(pull.Sample(0.31, 5, 0), 5));
  CHECK(Near(pull.Sample(0.0, 9, 0.4f), 9));
  CHECK(Near(pull.Sample(3, 2, 0.4f), 2));
  for (int fps : {24, 60, 120}) {
    FocusPull track;
    track.Sample(0, 2, 0.5f);
    float at = 0;
    for (int i = 1; i <= fps / 2; ++i) at = track.Sample(double(i) / fps, 8, 0.5f);
    CHECK(Near(1.0f / at, 0.125f + 0.375f * 0.05f));
  }
  CameraView view;
  const float side[3] = {1, 0, -5}, behind[3] = {0, 0, 5}, outside[3] = {30, 0, -5};
  CHECK(Near(FocusDepth(view, 1.5f, side), 5));
  CHECK(!FocusDepth(view, 1.5f, behind) && !FocusDepth(view, 1.5f, outside));
  for (int inverted : {0, 1}) {
    DepthRange range{0.1f, 1000.f, inverted};
    CHECK(Near(range.Metres(float(inverted)), 0.1f));
    CHECK(Near(range.Metres(float(!inverted)), 1000.f));
    CHECK(range.Preview(float(!inverted)) == 0);
    CHECK(range.Preview(float(inverted)) > range.Preview(inverted ? .01f : .99f));
    CHECK(range.Metres(-0.5f) < 0);
    CHECK(range.Metres(std::numeric_limits<float>::quiet_NaN()) < 0);
  }
  // Centre samples taken one metre apart during a two-metre dolly.
  const DepthRange street{0.15f, 10000.f, 1};
  CHECK(std::fabs(street.Metres(.03089f) - street.Metres(.03891f) - 1.f) < .01f);
  CHECK(std::fabs(street.Metres(.03891f) - street.Metres(.05254f) - 1.f) < .01f);
  CHECK(!DepthRange{}.Valid());
  return test::Finish("lens_tests");
}
