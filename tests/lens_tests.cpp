// The Look page's blur amount as the game's aperture (core/lens.h).

#include "core/lens.h"
#include "core/camera_path.h"
#include "core/view_cuts.h"
#include "core/scene_depth.h"
#include "core/cast.h"
#include "core/render_samples.h"

#include <cmath>
#include <limits>
#include <utility>

#include "check.h"

using namespace gta6d;

namespace {
bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

// A place a view sees, from its metres right of, above and ahead of the camera.
struct Place { double at[3]; };
Place FromView(const FlyPose& pose, double right, double up, double ahead) {
  float m[16];
  WriteFlyMatrix(pose, m);
  Place p;
  for (int i = 0; i < 3; ++i) p.at[i] = pose.position[i] + m[i] * right + m[4 + i] * up - m[8 + i] * ahead;
  return p;
}
// Where a view sees it: -1 to 1 across and up, and its metres along the view's axis.
struct Seen { double x, y, depth; };
Seen InView(const FlyPose& pose, float fov, double aspect, const Place& p) {
  float m[16];
  WriteFlyMatrix(pose, m);
  double r = 0, u = 0, a = 0;
  for (int i = 0; i < 3; ++i) {
    const double d = p.at[i] - pose.position[i];
    r += d * m[i];
    u += d * m[4 + i];
    a -= d * m[8 + i];
  }
  const double tall = std::tan(fov * 0.00872664626);
  return {r / a / (tall * aspect), u / a / tall, a};
}
double DiscIn(const BokehLens& lens, const Seen& s) {
  return DiscOf(lens, static_cast<float>(1 / s.depth), static_cast<float>(s.x), static_cast<float>(s.y));
}

// A still of parts takes narrower, turned views of one shot. Whatever part sees a place, its disc must cover the
// share of the finished picture that it covers in the shot itself.
void StillPartsKeepTheShotsLens() {
  const float aspect = 16.f / 9;
  FlyPose shot;
  shot.position[0] = 12;
  shot.position[1] = 3;
  shot.yaw = 0.7f;
  shot.pitch = -0.2f;
  shot.roll = 0.1f;
  for (const float fov : {20.f, 37.f, 60.f}) {
    const LensView whole{shot, fov};
    // (metres in focus, the largest disc): one lens that never reaches its largest, and one that does.
    for (const float most : {500.f, 9.f}) {
      const BokehLens lens = BokehOf(most, 1.2f, 2.2f, whole, whole, aspect);
      for (int parts : {2, 3}) {
        for (const StillPart& part : PlanStillParts(shot, fov, aspect, parts, 0.12f)) {
          const BokehLens turned = BokehOf(most, 1.2f, 2.2f, whole, {part.pose, part.fov}, aspect);
          for (const double metres : {1.2, 2.2, 2.6, 5.0, 80.0}) {
            for (const double x : {-0.6, 0.0, 0.5}) {
              // A small square on the part's picture, and what it covers in the shot.
              const double tall = std::tan(part.fov * 0.00872664626), step = 1e-3;
              auto at = [&](double u, double v) {
                return InView(shot, fov, aspect, FromView(part.pose, u * tall * aspect * metres, v * tall * metres, metres));
              };
              const Seen here = at(x, 0.3), right = at(x + step, 0.3), up = at(x, 0.3 + step);
              const double area = std::fabs((right.x - here.x) * (up.y - here.y) - (right.y - here.y) * (up.x - here.x));
              const double shrink = std::sqrt(area) / step;   // a length on the part, on the shot
              const double wanted = DiscIn(lens, here);
              const double got = DiscIn(turned, {x, 0.3, metres}) * shrink;
              CHECK(std::fabs(got - wanted) < 0.05 + 0.02 * std::fabs(wanted));
            }
          }
        }
      }
    }
    // The game's own lens for a part: the same opening, and the shot's plane of focus through its middle.
    const StillPart corner = PlanStillParts(shot, fov, aspect, 2, 0.12f)[0];
    const NativeLens own = NativeOf(1.4f, 2.2f, whole, {corner.pose, corner.fov});
    const double grown = std::tan(fov * 0.00872664626) / std::tan(corner.fov * 0.00872664626);
    CHECK(std::fabs(own.f_number - 1.4 * grown) < 1e-3);
    CHECK(std::fabs(InView(shot, fov, aspect, FromView(corner.pose, 0, 0, own.focus)).depth - 2.2) < 1e-3);
    const NativeLens same = NativeOf(1.4f, 2.2f, whole, whole);
    CHECK(Near(same.f_number, 1.4f) && Near(same.focus, 2.2f));
    CHECK(NativeOf(kSharpFNumber, 2.2f, whole, {corner.pose, corner.fov}).f_number == kSharpFNumber);
  }
  // The shot's own picture is as it was: 35.9 mm at f/1.4 on 2.2 m, a far light.
  const LensView plain{shot, 37.f};
  const BokehLens lens = BokehOf(500, 1, 2.2f, plain, plain, aspect);
  const float mm = 12.f / std::tan(37.f * 0.00872664626f);
  const float far_disc = mm * mm / 1.4f / (2200 - mm) * 0.5f * 1080 / 24;
  CHECK(std::fabs(DiscOf(lens, 0, 0.9f, -0.9f) - far_disc) < 0.01f);
  CHECK(Near(DiscOf(lens, 1 / 2.2f, 0.9f, -0.9f), 0));
  CHECK(DiscOf(lens, 1, 0, 0) < 0);
}
// The disc of what is so many metres away, at the picture's middle.
float DiscAt(const BokehLens& lens, float metres) { return std::fabs(DiscOf(lens, 1 / metres, 0, 0)); }

void WhatTheFocusViewTints() {
  const LensView view{FlyPose(), 50};
  const auto at = [&](float f_number, float focus) { return BokehOf(24, kBlurOfFNumber / f_number, focus, view, view, 16.0f / 9); };
  CHECK(SharpBeyond(at(2.8f, 5)) < 0 && DiscAt(at(2.8f, 5), 1e6f) > kFocusTintFrom);
  CHECK(SharpBeyond(BokehLens()) == 0);   // no lens
  for (const auto& [f_number, focus] : {std::pair(11.0f, 5.0f), std::pair(22.0f, 5.0f), std::pair(5.6f, 10.0f), std::pair(1.4f, 500.0f)}) {
    const BokehLens lens = at(f_number, focus);
    const float beyond = SharpBeyond(lens);
    CHECK(beyond > 0 && beyond < focus);
    CHECK(DiscAt(lens, 1e6f) < kFocusTintFrom && DiscAt(lens, beyond * 1.01f) < kFocusTintFrom && DiscAt(lens, beyond * 0.99f) > kFocusTintFrom);
  }
  CHECK(std::fabs(SharpBeyond(at(11, 5)) - 2.4f) < 0.05f);

  CHECK(!DepthIsLate(100000, 0, 0));               // nothing asked for it
  CHECK(!DepthIsLate(100000, 99000, 0));           // asked for a second ago, whenever the last one was
  CHECK(DepthIsLate(100000, 98000, 0) && DepthIsLate(100000, 5000, 98000));
  CHECK(!DepthIsLate(100000, 5000, 99990) && !DepthIsLate(100000, 5000, 100010));
}

// The director's tick and the flight's step after it, for an autofocus on somebody who is 20 m off in the shot before 1.0 s and
// `after` metres in the one from there on: the pull as KeepLens has it.
struct Shoots {
  float after = 2;
  bool late = false;        // the scene puts them elsewhere with the cut, and the first look still finds them where they were
  bool jumps = false;       // ... and that is by a playhead somebody moved
  CameraPath path;
  FocusPull pull;
  FocusAtCuts cuts;
  uint64_t taken = 0;       // by the flight's steps
  double film = 0, shown = 0;
  Shoots() {
    FlyPose there;
    path.Set(0, there, 50, KeyEase::Hold);
    there.position[0] = 30;
    path.Set(1, there, 50, KeyEase::Hold);
  }
  // A tick in which the film goes on to `to`, or stays there.
  float Tick(double to) {
    const bool moves = to != film;
    film = to;
    const bool cut = moves && (jumps ? std::fabs(film - shown) > 0.4 : CutsTo(path, shown, film, true));
    if (moves) shown = film;
    const bool second = film >= 1.0 - 1e-9;
    const float depth = second && !(late && cut) ? after : 20;
    if (cuts.Anew(taken + (cut ? 1 : 0), film, depth > 0)) pull = {};
    const float focus = pull.Sample(film, depth, 0.32f);
    taken += cut ? 1 : 0;
    return focus;
  }
};

bool Within(float a, float b, float share) { return std::fabs(a / b - 1) <= share; }

// The first picture after a cut was out of focus, and the next 20.
void ACutIsInFocusAtOnce() {
  for (const bool late : {false, true}) {
    Shoots played;
    played.late = late;
    for (int k = 0; k < 60; ++k) CHECK(Within(played.Tick(k / 60.0), 20, 1e-3f));
    const float first = played.Tick(1.0);
    CHECK(late || Within(first, 2, .01f));
    for (int k = 61; k < 90; ++k) CHECK(Within(played.Tick(k / 60.0), 2, .01f));
    // A video, 30 pictures a second: each is moved to in one tick, and stands for some more.
    Shoots video;
    video.late = late;
    for (int i = 0; i < 45; ++i) {
      float focus = 0;
      for (int tick = 0; tick < 3; ++tick) focus = video.Tick(i / 30.0);
      CHECK(Within(focus, i < 30 ? 20.0f : 2.0f, .01f));
    }
  }
  // Nobody to be read for as long as the shot begins: the first distance there is, at once.
  Shoots empty;
  empty.after = 0;
  for (int k = 0; k < 70; ++k) empty.Tick(k / 60.0);
  CHECK(empty.Tick(70 / 60.0) == 0);
  empty.after = 3;
  CHECK(Within(empty.Tick(71 / 60.0), 3, .01f));
}

// In a shot that goes on the lens is pulled as before, and after a cut too once it has begun.
void APullWithoutACutTakesItsTime() {
  Shoots played;
  FocusPull as_before;
  for (int k = 61; k < 160; ++k) {
    played.after = k < 100 ? 2.0f : 8.0f;
    const float focus = played.Tick(k / 60.0);
    CHECK(Near(focus, as_before.Sample(k / 60.0, played.after, 0.32f)));
    if (k > 100 && k < 105) CHECK(focus > 2 && focus < 4);
  }
  // A playhead put into the other shot while it plays, and back.
  Shoots moved;
  moved.jumps = true;
  for (int k = 0; k < 20; ++k) moved.Tick(k / 60.0);
  CHECK(Within(moved.Tick(1.2), 2, .01f));
  CHECK(Within(moved.Tick(0.5), 20, .01f));
  // The film stands: what was pulled halfway stays, tick by tick.
  Shoots paused;
  for (int k = 61; k < 90; ++k) paused.Tick(k / 60.0);
  paused.after = 9;
  const float halfway = paused.Tick(93 / 60.0);
  CHECK(halfway > 2 && halfway < 8);
  for (int tick = 0; tick < 5; ++tick) CHECK(paused.Tick(93 / 60.0) == halfway);
}

}  // namespace

int main() {
  ACutIsInFocusAtOnce();
  APullWithoutACutTakesItsTime();
  // The pictures it is looked for behind: 16:10 to 32:9, windows of those screens too. Nothing upright, square or 4:3.
  CHECK(PictureShapeTaken(1280, 720) && PictureShapeTaken(2560, 1440) && PictureShapeTaken(1680, 1050) && PictureShapeTaken(1278, 800));
  CHECK(PictureShapeTaken(2560, 1080) && PictureShapeTaken(2560, 1072) && PictureShapeTaken(3440, 1440) && PictureShapeTaken(5120, 1440) && PictureShapeTaken(5120, 1369));
  CHECK(!PictureShapeTaken(1024, 1024) && !PictureShapeTaken(1600, 1200) && !PictureShapeTaken(1280, 1024) && !PictureShapeTaken(1080, 1920) && !PictureShapeTaken(5120, 1080));
  // The camera's depth behind a picture, whatever the upscaler's quality, and none of the other depth targets.
  CHECK(RenderedFor(1280, 720, 1920, 1080) && RenderedFor(2560, 1440, 3840, 2160) && RenderedFor(1712, 960, 2560, 1440) && RenderedFor(1707, 960, 2560, 1440));
  CHECK(RenderedFor(1488, 848, 2560, 1440) && RenderedFor(1280, 720, 2560, 1440) && RenderedFor(864, 480, 2560, 1440) && RenderedFor(2560, 1440, 2560, 1440));
  CHECK(!RenderedFor(1024, 1024, 2560, 1440) && !RenderedFor(1720, 720, 2560, 1440) && !RenderedFor(2048, 1024, 2560, 1440) && !RenderedFor(3840, 2160, 2560, 1440) && !RenderedFor(0, 0, 2560, 1440));
  // Of two sizes in one frame the wider is kept, whichever came first. A narrower one alone is taken after a while.
  CHECK(TakesOver(1712, 856, 0) && !TakesOver(856, 1712, 0) && !TakesOver(856, 1712, 30) && TakesOver(856, 1712, 31));
  // One frame has the pattern of looks as it is.
  CHECK(LookPatternOf(0, 1).turn == 0 && LookPatternOf(5, 1).inside == .5f && LookPatternOf(3, 0).turn == 0);
  for (int i = 0; i < 8; ++i) CHECK(Near(LookPatternOf(i, 8).inside, (i + .5f) / 8));
  CHECK(LookPatternOf(9, 8).turn == LookPatternOf(1, 8).turn && LookPatternOf(-1, 8).inside == LookPatternOf(7, 8).inside);
  // The looks of all the frames of a picture are one spiral: after the last frame comes the first one's next look. And nowhere
  // on a disc but near its middle do two of them lie close. A look `next` places on along it is `next` / `n` of a look's share
  // farther out and `off` of a circle round; squared, and in the room that each has, 1 would be a square's corners.
  for (int n = 2; n <= 64; ++n) {
    const double step = LookPatternOf(1, n).turn / 6.283185307, all = 4 * 3.14159265 * 256 * n;
    CHECK(std::fabs(std::remainder(n * step - 0.3819660113, 1.0)) < 1e-4);
    double least = 1;
    for (int next = 1; next < 1.2 * std::sqrt(all); ++next) {
      const double off = std::fabs(std::remainder(next * step, 1.0)), at = std::clamp(next / std::max(off, 1e-9), all * .1, all);
      least = std::min(least, next * next / at + at * off * off);
    }
    if (!(least > .37)) std::printf("%d frames: %.2f\n", n, least);
    CHECK(least > .37);
  }
  // An export is made pixel by pixel wherever its frames have the looks for it: a video of 8 always.
  CHECK(!TooFewLooks(256, 12) && TooFewLooks(256, 24) && !TooFewLooks(2 * 256, 24) && !TooFewLooks(8 * 256, 58) && TooFewLooks(4 * 256, 58));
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
  StillPartsKeepTheShotsLens();
  WhatTheFocusViewTints();
  return test::Finish("lens_tests");
}
