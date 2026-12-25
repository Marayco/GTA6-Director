#include "core/real_lens.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <numeric>

#include "core/over_rows.h"

namespace gta6d {
namespace {

constexpr double kHalfDegree = 0.00872664625997;   // half a degree in radians
constexpr double kGolden = 2.39996322972865;       // the angle that never repeats
constexpr double kAskewFrom = 0.3;                 // pixels a corner may be off before the frame is put straight

struct Vec {
  double x = 0, y = 0, z = 0;
};
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec operator*(Vec a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct Axes {
  Vec right, up, ahead;
};
Axes AxesOf(const FlyPose& pose) {
  float m[16];
  WriteFlyMatrix(pose, m);
  return {{m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {-static_cast<double>(m[8]), -static_cast<double>(m[9]), -static_cast<double>(m[10])}};
}
double Tall(float fov) { return std::tan(std::clamp(static_cast<double>(fov), 1.0, 179.0) * kHalfDegree); }

// Where a place of one picture is in another, by a GlassLook's `back`. False behind the camera.
bool Move(const double m[9], double x, double y, double* to_x, double* to_y) {
  const double w = m[6] * x + m[7] * y + m[8];
  if (!(w > 1e-6)) return false;
  *to_x = (m[0] * x + m[1] * y + m[2]) / w;
  *to_y = (m[3] * x + m[4] * y + m[5]) / w;
  return true;
}

// Four places' weights for a place `t` (0 to 1) between the middle two: a curve through all of them, which keeps the
// picture as sharp as it is.
void Weights(float t, float w[4]) {
  const float t2 = t * t, t3 = t2 * t;
  w[0] = -0.5f * t + t2 - 0.5f * t3;
  w[1] = 1.0f - 2.5f * t2 + 1.5f * t3;
  w[2] = 0.5f * t + 2.0f * t2 - 1.5f * t3;
  w[3] = -0.5f * t2 + 0.5f * t3;
}

}  // namespace

Glass GlassOf(const BokehLens& lens, float fov, float focus) {
  Glass glass;
  if (!(lens.most > 0) || !(lens.scale > 0) || !(lens.power > 0) || !(focus > 0)) return glass;
  // A camera moved by a metre moves what is 1/m out of focus by this many pixels of a picture 1080 high.
  const double pixels = 540.0 / Tall(fov);
  glass.radius = static_cast<float>(std::min<double>(lens.scale, static_cast<double>(lens.most) / lens.power) / pixels);
  glass.focus = focus;
  return glass;
}

bool ParseGlassFrames(std::string_view text, int* frames) {
  if (text == "off" || text == "0") {
    *frames = 0;
    return true;
  }
  int value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc() || end != text.data() + text.size() || value < kLeastGlassFrames || value > kMostGlassFrames) return false;
  *frames = value;
  return true;
}

GlassPoint GlassPointOf(int index, int count, int blades) {
  if (count <= 1) return {};
  // Even rings and turns by count, and a step through them that has no factor in common with it.
  int step = std::max(1, static_cast<int>(count * 0.38196601125 + 0.5));
  while (std::gcd(step, count) != 1) ++step;
  const int k = static_cast<int>((static_cast<int64_t>(((index % count) + count) % count) * step) % count);
  double r = std::sqrt((k + 0.5) / count);
  const double a = k * kGolden;
  if (blades >= 3) {
    const double sector = 4.0 * std::acos(0.0) / blades, turns = a / sector + 0.5;
    r *= std::cos(0.5 * sector) / std::cos((turns - std::floor(turns) - 0.5) * sector);
  }
  return {static_cast<float>(r * std::cos(a)), static_cast<float>(r * std::sin(a))};
}

float GlassGap(int count) { return count <= 1 ? 1.0f : static_cast<float>(std::min(1.0, 1.3 / std::sqrt(static_cast<double>(count)))); }

FlyPose CarriedTo(const FlyPose& pose, const FlyPose& from, const FlyPose& to) {
  const Axes was = AxesOf(from), now = AxesOf(to), it = AxesOf(pose);
  const auto carried = [&](Vec v) { return now.right * Dot(v, was.right) + now.up * Dot(v, was.up) + now.ahead * Dot(v, was.ahead); };
  const Vec aside = carried(Vec{static_cast<double>(pose.position[0]) - from.position[0], static_cast<double>(pose.position[1]) - from.position[1],
                                static_cast<double>(pose.position[2]) - from.position[2]});
  const Vec rows[3] = {carried(it.right), carried(it.up), carried(it.ahead) * -1.0};
  float m[16] = {};
  for (int i = 0; i < 3; ++i) {
    m[i * 4] = static_cast<float>(rows[i].x);
    m[i * 4 + 1] = static_cast<float>(rows[i].y);
    m[i * 4 + 2] = static_cast<float>(rows[i].z);
  }
  m[12] = static_cast<float>(to.position[0] + aside.x);
  m[13] = static_cast<float>(to.position[1] + aside.y);
  m[14] = static_cast<float>(to.position[2] + aside.z);
  m[15] = 1;
  return ReadFlyMatrix(m);
}

GlassLook LookThroughGlass(const LensView& shot, const LensView& view, const Glass& glass, GlassPoint point, float aspect, uint32_t height) {
  GlassLook look;
  look.pose = view.pose;
  look.fov = view.fov;
  if (!(glass.radius > 0) || !(glass.focus > 0) || height == 0) return look;
  const Axes whole = AxesOf(shot.pose), wanted = AxesOf(view.pose);
  const Vec aside = whole.right * (static_cast<double>(point.across) * glass.radius) + whole.up * (static_cast<double>(point.up) * glass.radius);
  const double focus = glass.focus;
  // The place in focus at the view's middle, and the camera turned to it from its new place.
  const double along = Dot(wanted.ahead, whole.ahead);
  if (!(along > 1e-3)) return look;
  const Vec to = wanted.ahead * (focus / along) - aside;
  const double ahead = Dot(to, wanted.ahead);
  if (!(ahead > 1e-3)) return look;
  // Turned in its own view by the little it needs, as a camera would be (its horizon kept).
  const Vec turned = to * (1.0 / std::sqrt(Dot(to, to)));
  const auto cross = [](Vec a, Vec b) { return Vec{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; };
  const auto unit = [](Vec v) { return v * (1.0 / std::sqrt(Dot(v, v))); };
  const double hand = Dot(cross(wanted.right, wanted.up), wanted.ahead * -1.0) >= 0 ? 1.0 : -1.0;
  Axes seen;
  seen.ahead = turned;
  seen.right = unit(cross(wanted.up, turned * -1.0) * hand);
  seen.up = unit(cross(turned * -1.0, seen.right) * hand);
  float m[16] = {};
  const Vec rows[3] = {seen.right, seen.up, seen.ahead * -1.0};
  for (int i = 0; i < 3; ++i) {
    m[i * 4] = static_cast<float>(rows[i].x);
    m[i * 4 + 1] = static_cast<float>(rows[i].y);
    m[i * 4 + 2] = static_cast<float>(rows[i].z);
  }
  m[12] = static_cast<float>(view.pose.position[0] + aside.x);
  m[13] = static_cast<float>(view.pose.position[1] + aside.y);
  m[14] = static_cast<float>(view.pose.position[2] + aside.z);
  m[15] = 1;
  look.pose = ReadFlyMatrix(m);
  // A place (x, y) of the picture wanted is the way ahead + right x + up y. It meets the plane in focus at focus / (its
  // share along the shot's axis); from the glass's point that is the way times the focus, less the step aside times
  // that share: the same sum for every place, so one 3 x 3 does it.
  const Vec ways[3] = {wanted.right, wanted.up, wanted.ahead};
  const Vec onto[3] = {seen.right, seen.up, seen.ahead};
  for (int column = 0; column < 3; ++column) {
    const Vec from = ways[column] * focus - aside * Dot(ways[column], whole.ahead);
    for (int row = 0; row < 3; ++row) look.back[row * 3 + column] = Dot(from, onto[row]);
  }
  // How far that is from the frame as it is, at the corners, and how much wider the frame has to be to have them.
  const double tall = Tall(view.fov), wide = tall * aspect, pixel = 2.0 * tall / height;
  double off = 0, need = tall;
  for (const double x : {-wide, wide}) {
    for (const double y : {-tall, tall}) {
      double at_x = 0, at_y = 0;
      if (!Move(look.back, x, y, &at_x, &at_y)) return look;
      off = std::max(off, std::hypot(at_x - x, at_y - y));
      need = std::max({need, std::fabs(at_y), std::fabs(at_x) / aspect});
    }
  }
  if (off / pixel < kAskewFrom) return look;
  look.askew = true;
  look.fov = static_cast<float>(std::atan(need + 2.0 * pixel) / kHalfDegree);
  return look;
}

void PutStraight(const GlassLook& look, float view_fov, const uint16_t* rgb, uint32_t width, uint32_t height, std::vector<uint16_t>* out) {
  const size_t row_values = static_cast<size_t>(width) * 3;
  out->resize(row_values * height);
  if (!rgb || width < 4 || height < 4) return;
  if (!look.askew) {
    std::copy_n(rgb, out->size(), out->data());
    return;
  }
  const double aspect = static_cast<double>(width) / height;
  const double tall = Tall(view_fov), seen = Tall(look.fov);
  const int last_x = static_cast<int>(width) - 1, last_y = static_cast<int>(height) - 1;
  OverRows(height, [&](uint32_t from, uint32_t to) {
    for (uint32_t y = from; y < to; ++y) {
      uint16_t* put = out->data() + row_values * y;
      const double up = (1.0 - 2.0 * (y + 0.5) / height) * tall;
      for (uint32_t x = 0; x < width; ++x, put += 3) {
        const double across = (2.0 * (x + 0.5) / width - 1.0) * tall * aspect;
        double at_x = 0, at_y = 0;
        Move(look.back, across, up, &at_x, &at_y);
        const float px = static_cast<float>((at_x / (seen * aspect) + 1.0) * 0.5 * width - 0.5);
        const float py = static_cast<float>((1.0 - at_y / seen) * 0.5 * height - 0.5);
        const int ix = static_cast<int>(std::floor(px)), iy = static_cast<int>(std::floor(py));
        float wx[4], wy[4];
        Weights(px - static_cast<float>(ix), wx);
        Weights(py - static_cast<float>(iy), wy);
        float sum[3] = {0, 0, 0};
        for (int j = 0; j < 4; ++j) {
          const uint16_t* line = rgb + row_values * static_cast<size_t>(std::clamp(iy - 1 + j, 0, last_y));
          for (int i = 0; i < 4; ++i) {
            const uint16_t* one = line + static_cast<size_t>(std::clamp(ix - 1 + i, 0, last_x)) * 3;
            const float w = wx[i] * wy[j];
            sum[0] += w * one[0];
            sum[1] += w * one[1];
            sum[2] += w * one[2];
          }
        }
        for (int c = 0; c < 3; ++c) put[c] = static_cast<uint16_t>(std::clamp(sum[c] + 0.5f, 0.0f, 65535.0f));
      }
    }
  });
}

}  // namespace gta6d
