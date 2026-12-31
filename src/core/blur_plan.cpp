#include "core/blur_plan.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace gta6d {
namespace {

constexpr double kDegrees = 57.29577951308232;
constexpr double kHalfLines = 540.0;    // half a picture's height, in the pixels this counts in
constexpr double kBehind = 0.3;         // metres: nearer than this in front of the camera, or behind it
constexpr double kRimShare = 0.75;      // where a wheel's spokes end, of its radius
constexpr double kWheel = 0.34;         // metres, a wheel's radius
constexpr double kPutBeyond = 0.5;      // metres: a step to the side of a recorded person is none
constexpr double kNone = std::numeric_limits<double>::quiet_NaN();

struct Eye {
  explicit Eye(const BlurView& view) {
    float m[16] = {};
    WriteFlyMatrix(view.pose, m);
    for (int i = 0; i < 3; ++i) {
      right[i] = m[i];
      up[i] = m[4 + i];
      back[i] = m[8 + i];
      place[i] = view.pose.position[i];
    }
    focal = kHalfLines / std::tan(std::clamp(static_cast<double>(view.fov), 1.0, 170.0) / 2 / kDegrees);
  }
  // How far in front, and where on the picture from its middle.
  double See(const double at[3], double* x, double* y) const {
    double r = 0, u = 0, b = 0;
    for (int i = 0; i < 3; ++i) {
      const double d = at[i] - place[i];
      r += d * right[i];
      u += d * up[i];
      b += d * back[i];
    }
    const double ahead = std::max(-b, kBehind);
    *x = r / ahead * focal;
    *y = u / ahead * focal;
    return -b;
  }
  // The place `metres` in front that is at `x`, `y` of the picture.
  void Place(double x, double y, double metres, double at[3]) const {
    for (int i = 0; i < 3; ++i) at[i] = place[i] + metres * (right[i] * x / focal + up[i] * y / focal - back[i]);
  }
  double right[3], up[3], back[3], place[3];
  double focal;
};

double Between(const float a[3], const float b[3]) {
  double sum = 0;
  for (int i = 0; i < 3; ++i) sum += (static_cast<double>(a[i]) - b[i]) * (static_cast<double>(a[i]) - b[i]);
  return std::sqrt(sum);
}

// The moment between two frames at which it is put from the one place to the other: halved until it is found.
double WhenPut(const BlurThing& thing, double from, double to) {
  float start[3], end[3], now[3], heading = 0;
  thing.at(from, start, &heading);
  thing.at(to, end, &heading);
  while (to - from > 0.002) {
    const double middle = (from + to) / 2;
    thing.at(middle, now, &heading);
    (Between(now, start) < Between(now, end) ? from : to) = middle;
  }
  return to;
}

}  // namespace

float PixelsMoved(const BlurPicture& picture, const std::vector<BlurThing>& things, int fps, double aspect, double* jump) {
  if (jump) *jump = kNone;
  const Eye from(picture.from), to(picture.to);
  const double wide = kHalfLines * std::max(0.1, aspect);
  const double seconds = std::max(0.0, picture.closes - picture.opens) / std::max(1, fps);
  double most = 0, nearest = kSurroundsUsual;
  for (const BlurThing& thing : things) {
    if (!thing.at) continue;
    float a[3] = {}, b[3] = {}, heading_a = 0, heading_b = 0;
    thing.at(picture.opens, a, &heading_a);
    thing.at(picture.closes, b, &heading_b);
    const double went = Between(a, b);
    if (!std::isfinite(went)) continue;
    // Its middle and, of a vehicle, its two ends, which a turn moves.
    double moved = 0, ahead = 0;
    bool seen = false;
    for (const double end : {0.0, 1.0, -1.0}) {
      if (end != 0 && !(thing.half > 0)) break;
      const double at_a[3] = {a[0] + end * thing.half * std::sin(heading_a), a[1], a[2] + end * thing.half * std::cos(heading_a)};
      const double at_b[3] = {b[0] + end * thing.half * std::sin(heading_b), b[1], b[2] + end * thing.half * std::cos(heading_b)};
      double xa = 0, ya = 0, xb = 0, yb = 0;
      const double far_a = from.See(at_a, &xa, &ya), far_b = to.See(at_b, &xb, &yb);
      const double near_one = std::max(kBehind, std::min(far_a, far_b));
      if (far_a < kBehind && far_b < kBehind) continue;
      const double room = (1.0 + thing.half) * to.focal / near_one;   // the thing itself is that large round the place
      if (std::min(std::fabs(xa), std::fabs(xb)) > wide + room || std::min(std::fabs(ya), std::fabs(yb)) > kHalfLines + room) continue;
      seen = true;
      ahead = ahead > 0 ? std::min(ahead, near_one) : near_one;
      moved = std::max(moved, std::hypot(xb - xa, yb - ya));
    }
    if (!seen) continue;
    const double metre = to.focal / ahead;   // pixels
    const bool put = went > kPutElsewhere * seconds + kPutBeyond;
    // The shutter is on one side of that alone, so it is no way it goes.
    if (put) moved = 0;
    if (thing.limbs && !put) moved += (kLimbs * picture.world + went) * metre;
    if (thing.rolled && !put && picture.world > 0) {
      // A spoke's end goes round at most once: after that all of the wheel is one smear, however fast it is.
      const double rolls = std::fabs(thing.rolled(picture.closes) - thing.rolled(picture.opens)) * kRimShare;
      if (std::isfinite(rolls)) moved = std::max(moved, std::min(rolls, kRimShare * kWheel * 2 * 3.14159265358979) * metre);
    }
    if (moved <= most && ahead >= nearest && !put) continue;   // it asks for nothing: whether it is there does not matter
    if (thing.there && !(thing.there(picture.opens) || thing.there(picture.closes))) continue;
    if (put && jump) *jump = WhenPut(thing, picture.opens, picture.closes);
    most = std::max(most, moved);
    nearest = std::min(nearest, ahead);
  }
  // What stands round them, for the camera's own way: near ones for where it goes, far ones for how it turns and zooms.
  nearest = std::clamp(nearest, static_cast<double>(kSurroundsNearest), static_cast<double>(kSurroundsUsual));
  for (const double metres : {nearest, 2000.0}) {
    for (const auto& [x, y] : {std::pair<double, double>{0, 0}, {0.7, 0.7}, {-0.7, 0.7}, {0.7, -0.7}, {-0.7, -0.7}}) {
      double at[3], seen_x = 0, seen_y = 0;
      from.Place(x * wide, y * kHalfLines, metres, at);
      if (to.See(at, &seen_x, &seen_y) < kBehind) continue;
      most = std::max(most, std::hypot(seen_x - x * wide, seen_y - y * kHalfLines));
    }
  }
  return static_cast<float>(std::min(most, 1e4));
}

int SamplesFor(float pixels, MotionBlurQuality quality) {
  if (!(pixels >= 1.0f)) return 1;
  const MotionBlurSpec spec = MotionBlurSpecOf(quality);
  const double steps = pixels <= kFittedEvenly ? pixels / spec.apart : std::sqrt(pixels * kFittedEvenly) / spec.apart;
  return std::clamp(1 + static_cast<int>(std::ceil(steps - 1e-4)), spec.min_samples, spec.max_samples);
}

FittedSamples::FittedSamples(int pictures, int fps, double aspect, std::vector<BlurThing> things, PictureAt picture_at, int least_running,
                             MotionBlurQuality quality)
    : known_(static_cast<size_t>(std::max(0, pictures))), things_(std::move(things)), picture_at_(std::move(picture_at)), fps_(fps),
      aspect_(aspect), least_running_(least_running), quality_(quality) {}

const FittedSamples::Known& FittedSamples::At(int index) {
  static const Known kNothing{1, kNone, true};
  if (index < 0 || index >= static_cast<int>(known_.size())) return kNothing;
  Known& one = known_[static_cast<size_t>(index)];
  if (one.samples == 0) {
    const BlurPicture picture = picture_at_(index);
    one.cuts = picture.cuts;
    const MotionBlurSpec spec = MotionBlurSpecOf(quality_);
    one.samples = SamplesFor(PixelsMoved(picture, things_, fps_, aspect_, &one.jump), quality_);
    if (picture.world > 0) one.samples = std::clamp(std::max(one.samples, least_running_), 1, spec.max_samples);
  }
  return one;
}

int FittedSamples::Of(int index) {
  int most = At(index).samples;
  const auto halved = [](int samples, int times) { return (samples + (1 << times) - 1) >> times; };
  constexpr int kReach = 5;   // the most there are, halved so often, is one
  static_assert((kMostFittedSamples >> kReach) <= 1);
  for (int k = 1; k <= kReach && !At(index + k).cuts; ++k) most = std::max(most, halved(At(index + k).samples, k));
  for (int k = 1; k <= kReach && index - k >= 0 && !At(index - k + 1).cuts; ++k) most = std::max(most, halved(At(index - k).samples, k));
  return most;
}

}  // namespace gta6d
