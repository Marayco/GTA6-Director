#include "core/render_samples.h"

#include <algorithm>
#include <cmath>

#include "core/over_rows.h"

namespace gta6d {

namespace {

constexpr double kDegrees = 3.14159265358979323846 / 180.0;

struct Vec {
  double x = 0, y = 0, z = 0;
};
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator-(Vec a) { return {-a.x, -a.y, -a.z}; }
Vec operator*(Vec a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec Cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec Unit(Vec a) {
  const double length = std::sqrt(Dot(a, a));
  return length > 1e-12 ? a * (1.0 / length) : a;
}

// A camera's axes as the engine's matrix has them (core/fly_camera.h WriteFlyMatrix); it looks along -back.
struct Basis {
  Vec right, up, back;
  Vec ahead() const { return -back; }
};

Basis BasisOf(const FlyPose& pose) {
  float m[16];
  WriteFlyMatrix(pose, m);
  Basis b;
  b.right = {m[0], m[1], m[2]};
  b.up = {m[4], m[5], m[6]};
  b.back = {m[8], m[9], m[10]};
  return b;
}

double Halton(int index, int base) {
  double f = 1, r = 0;
  for (int i = index; i > 0; i /= base) {
    f /= base;
    r += f * (i % base);
  }
  return r;
}

const std::vector<float>& LinearTable() {
  static const std::vector<float> table = [] {
    std::vector<float> out(65536);
    for (size_t i = 0; i < out.size(); ++i) {
      const double c = static_cast<double>(i) / 65535.0;
      out[i] = static_cast<float>(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4));
    }
    return out;
  }();
  return table;
}

// A picture's view: where a direction lands in it, in pixels from its top left corner (continuous: a pixel's middle
// is at +0.5).
struct View {
  Basis axes;
  double tall = 1;    // tan of half the field of view
  double wide = 1;    // tall times the picture's shape
  bool Land(Vec direction, uint32_t width, uint32_t height, double* x, double* y) const {
    const double ahead = Dot(direction, axes.ahead());
    if (!(ahead > 1e-9)) return false;
    const double across = Dot(direction, axes.right) / ahead;
    const double up = Dot(direction, axes.up) / ahead;
    *x = (across / wide + 1.0) * 0.5 * width;
    *y = (1.0 - up / tall) * 0.5 * height;
    return true;
  }
};

View ViewOf(const FlyPose& pose, float fov, double aspect) {
  View view;
  view.axes = BasisOf(pose);
  view.tall = std::tan(std::clamp(static_cast<double>(fov), 1.0, 179.0) * kDegrees * 0.5);
  view.wide = view.tall * aspect;
  return view;
}

// A picture's light at a place in pixels (continuous), each channel bilinear between its four nearest pixels, the
// edges held. False outside the picture.
bool LightAt(const Picture16& picture, const float* linear, double x, double y, float out[3]) {
  const double px = x - 0.5, py = y - 0.5;
  if (px < -0.5 || py < -0.5 || px > picture.width - 0.5 || py > picture.height - 0.5) return false;
  const int w = static_cast<int>(picture.width), h = static_cast<int>(picture.height);
  const int x0 = std::clamp(static_cast<int>(std::floor(px)), 0, w - 1), y0 = std::clamp(static_cast<int>(std::floor(py)), 0, h - 1);
  const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
  const float fx = static_cast<float>(std::clamp(px - x0, 0.0, 1.0)), fy = static_cast<float>(std::clamp(py - y0, 0.0, 1.0));
  const uint16_t* a = &picture.rgb[(static_cast<size_t>(y0) * w + x0) * 3];
  const uint16_t* b = &picture.rgb[(static_cast<size_t>(y0) * w + x1) * 3];
  const uint16_t* c = &picture.rgb[(static_cast<size_t>(y1) * w + x0) * 3];
  const uint16_t* d = &picture.rgb[(static_cast<size_t>(y1) * w + x1) * 3];
  for (int i = 0; i < 3; ++i) {
    const float top = linear[a[i]] + (linear[b[i]] - linear[a[i]]) * fx;
    const float bottom = linear[c[i]] + (linear[d[i]] - linear[c[i]]) * fx;
    out[i] = top + (bottom - top) * fy;
  }
  return true;
}

double Smooth(double t) {
  t = std::clamp(t, 0.0, 1.0);
  return t * t * (3.0 - 2.0 * t);
}

// A part's share of the whole, in tangents of the whole's view (x right, y up), and with its overlap.
struct Share {
  double x0 = 0, x1 = 0, y0 = 0, y1 = 0;   // its own
  double margin_x = 0, margin_y = 0;       // the overlap on each side
};

Share ShareOf(int column, int row, int parts, double wide, double tall, double overlap) {
  Share s;
  const double cw = 2.0 * wide / parts, ch = 2.0 * tall / parts;
  s.x0 = -wide + column * cw;
  s.x1 = s.x0 + cw;
  s.y1 = tall - row * ch;
  s.y0 = s.y1 - ch;
  s.margin_x = overlap * cw;
  s.margin_y = overlap * ch;
  return s;
}

// How much a part counts at a place of the whole: 1 inside its own share away from its edges, falling smoothly to 0
// over its overlap on each side, a half at its own share's edge (where its neighbour has the other half).
double Weight(const Share& s, double x, double y) {
  const double wx = Smooth((x - (s.x0 - s.margin_x)) / (2.0 * s.margin_x)) * Smooth(((s.x1 + s.margin_x) - x) / (2.0 * s.margin_x));
  const double wy = Smooth((y - (s.y0 - s.margin_y)) / (2.0 * s.margin_y)) * Smooth(((s.y1 + s.margin_y) - y) / (2.0 * s.margin_y));
  return wx * wy;
}

// How a part's light is matched to the whole's: a gain for each channel in each cell of a grid over its share and
// overlap.
struct Gains {
  static constexpr int kAcross = 16, kDown = 10;
  Share share;
  float gain[kDown][kAcross][3] = {};
  void At(double x, double y, float out[3]) const {
    const double gx = (x - (share.x0 - share.margin_x)) / ((share.x1 - share.x0) + 2.0 * share.margin_x) * kAcross - 0.5;
    const double gy = ((share.y1 + share.margin_y) - y) / ((share.y1 - share.y0) + 2.0 * share.margin_y) * kDown - 0.5;
    const int x0 = std::clamp(static_cast<int>(std::floor(gx)), 0, kAcross - 1), y0 = std::clamp(static_cast<int>(std::floor(gy)), 0, kDown - 1);
    const int x1 = std::min(x0 + 1, kAcross - 1), y1 = std::min(y0 + 1, kDown - 1);
    const float fx = static_cast<float>(std::clamp(gx - x0, 0.0, 1.0)), fy = static_cast<float>(std::clamp(gy - y0, 0.0, 1.0));
    for (int i = 0; i < 3; ++i) {
      const float top = gain[y0][x0][i] + (gain[y0][x1][i] - gain[y0][x0][i]) * fx;
      const float bottom = gain[y1][x0][i] + (gain[y1][x1][i] - gain[y1][x0][i]) * fx;
      out[i] = top + (bottom - top) * fy;
    }
  }
};

constexpr float kLeastGain = 0.25f, kMostGain = 4.0f;

// The cells of one channel that have no measure (below 0), as the mean of the measured ones beside them, and on from
// there until none is left: a part's light goes on past the edge of the whole as it was up to it. 1 when nothing is known.
void FillGains(float (*cell)[Gains::kAcross]) {
  for (;;) {
    float next[Gains::kDown][Gains::kAcross];
    bool found = false, left = false;
    for (int y = 0; y < Gains::kDown; ++y) {
      for (int x = 0; x < Gains::kAcross; ++x) {
        next[y][x] = cell[y][x];
        if (cell[y][x] >= 0) continue;
        float sum = 0;
        int n = 0;
        for (int j = std::max(0, y - 1); j <= std::min(Gains::kDown - 1, y + 1); ++j) {
          for (int i = std::max(0, x - 1); i <= std::min(Gains::kAcross - 1, x + 1); ++i) {
            if (cell[j][i] < 0) continue;
            sum += cell[j][i];
            ++n;
          }
        }
        if (n) {
          next[y][x] = sum / static_cast<float>(n);
          found = true;
        } else {
          left = true;
        }
      }
    }
    std::copy(&next[0][0], &next[0][0] + Gains::kDown * Gains::kAcross, &cell[0][0]);
    if (!left) return;
    if (!found) break;
  }
  for (int y = 0; y < Gains::kDown; ++y) std::replace_if(cell[y], cell[y] + Gains::kAcross, [](float one) { return one < 0; }, 1.0f);
}

void MatchLight(const View& whole_view, const Picture16& whole, const View& part_view, const Picture16& part, const float* linear, Gains* g) {
  const Share& s = g->share;
  const double left = s.x0 - s.margin_x, top = s.y1 + s.margin_y;
  const double cell_w = ((s.x1 - s.x0) + 2.0 * s.margin_x) / Gains::kAcross;
  const double cell_h = ((s.y1 - s.y0) + 2.0 * s.margin_y) / Gains::kDown;
  constexpr int kPoints = 12;
  float raw[3][Gains::kDown][Gains::kAcross];   // below 0: outside the whole, or too dark to tell
  for (int gy = 0; gy < Gains::kDown; ++gy) {
    for (int gx = 0; gx < Gains::kAcross; ++gx) {
      double from_whole[3] = {0, 0, 0}, from_part[3] = {0, 0, 0};
      for (int j = 0; j < kPoints; ++j) {
        for (int i = 0; i < kPoints; ++i) {
          const double x = left + (gx + (i + 0.5) / kPoints) * cell_w;
          const double y = top - (gy + (j + 0.5) / kPoints) * cell_h;
          const Vec d = whole_view.axes.ahead() + whole_view.axes.right * x + whole_view.axes.up * y;
          double wx = 0, wy = 0, px = 0, py = 0;
          float a[3], b[3];
          if (!whole_view.Land(d, whole.width, whole.height, &wx, &wy) || !LightAt(whole, linear, wx, wy, a)) continue;
          if (!part_view.Land(d, part.width, part.height, &px, &py) || !LightAt(part, linear, px, py, b)) continue;
          for (int c = 0; c < 3; ++c) {
            from_whole[c] += a[c];
            from_part[c] += b[c];
          }
        }
      }
      for (int c = 0; c < 3; ++c) {
        raw[c][gy][gx] = from_part[c] > 1e-4 && from_whole[c] > 1e-5
                             ? std::clamp(static_cast<float>(from_whole[c] / from_part[c]), kLeastGain, kMostGain)
                             : -1.0f;
      }
    }
  }
  for (auto& channel : raw) FillGains(channel);
  // Each cell with its neighbours, so that one cell's fine detail does not make a step of its own.
  for (int gy = 0; gy < Gains::kDown; ++gy) {
    for (int gx = 0; gx < Gains::kAcross; ++gx) {
      for (int c = 0; c < 3; ++c) {
        float sum = 0;
        int n = 0;
        for (int dy = -1; dy <= 1; ++dy) {
          for (int dx = -1; dx <= 1; ++dx) {
            const int y = gy + dy, x = gx + dx;
            if (y < 0 || x < 0 || y >= Gains::kDown || x >= Gains::kAcross) continue;
            sum += raw[c][y][x];
            ++n;
          }
        }
        g->gain[gy][gx][c] = sum / static_cast<float>(n);
      }
    }
  }
}

float Frac(float x) { return x - std::floor(x); }

// The grade pass's speck (src/shaders/grade.ps.hlsl): the same arithmetic, in floats. From "Hash
// without Sine" by Dave Hoskins (MIT, see THIRD_PARTY_NOTICES.md).
float Speck(float px, float py, float seed) {
  float p3[3] = {Frac(px * 0.1031f + seed * 0.0137f), Frac(py * 0.1031f + seed * 0.0137f), Frac(px * 0.1031f + seed * 0.0137f)};
  const float yzx[3] = {p3[1] + 33.33f, p3[2] + 33.33f, p3[0] + 33.33f};
  const float dot = p3[0] * yzx[0] + p3[1] * yzx[1] + p3[2] * yzx[2];
  for (float& v : p3) v += dot;
  return Frac((p3[0] + p3[1]) * p3[2]);
}

float SmoothSpeck(float cx, float cy, float seed) {
  const float ix = std::floor(cx), iy = std::floor(cy);
  float fx = cx - ix, fy = cy - iy;
  fx = fx * fx * (3.0f - 2.0f * fx);
  fy = fy * fy * (3.0f - 2.0f * fy);
  const float a = Speck(ix, iy, seed), b = Speck(ix + 1, iy, seed), c = Speck(ix, iy + 1, seed), d = Speck(ix + 1, iy + 1, seed);
  const float top = a + (b - a) * fx, bottom = c + (d - c) * fx;
  return top + (bottom - top) * fy;
}

float SmoothStep(float from, float to, float x) {
  const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

// What the pass makes of a pixel before its exposure and colours, in the same order (src/shaders/grade.ps.hlsl): the colour
// fringes, the phone's focus, the sharpening and the halation. `look(u, v, rgb)` is the picture at a place of it (0 to 1), (u, v)
// where this pixel is looked up, (from_x, from_y) how far it is from the frame's middle; `k` GradeConstants, `optics` GradeOptics and
// `pixels` the picture's to one of the game's.
template <typename Look>
void LensLight(const Look& look, const float k[kGradeFloats], const float optics[4], float pixels, float from_x, float from_y,
               float u, float v, float c[3]) {
  float s[3];
  look(u, v, c);
  if (optics[1] > 0.001f) {
    const float shift = (from_x * from_x + from_y * from_y) * optics[1] * 0.009f;
    look(u + from_x * shift, v + from_y * shift, s);
    c[0] = s[0];
    look(u - from_x * shift, v - from_y * shift, s);
    c[2] = s[2];
  }
  if (optics[2] > 0.001f) {
    static constexpr float kAround[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {0.7071f, 0.7071f}, {-0.7071f, 0.7071f}, {0.7071f, -0.7071f}, {-0.7071f, -0.7071f}};
    const float across = k[12] * pixels * optics[2] * 3.8f, down = k[13] * pixels * optics[2] * 3.8f;
    for (int i = 0; i < 3; ++i) c[i] *= 0.20f;
    for (const auto& at : kAround) {
      look(u + at[0] * across, v + at[1] * down, s);
      for (int i = 0; i < 3; ++i) c[i] += s[i] * 0.10f;
    }
  }
  if (k[2] != 0) {
    static constexpr float kBeside[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    float around[3] = {0, 0, 0};
    for (const auto& at : kBeside) {
      look(u + at[0] * k[12], v + at[1] * k[13], s);
      for (int i = 0; i < 3; ++i) around[i] += s[i];
    }
    for (int i = 0; i < 3; ++i) c[i] += (c[i] - around[i] * 0.25f) * k[2];
  }
  if (optics[0] > 0.001f) {
    static constexpr float kRound[8][2] = {{1, 0}, {0.7071f, 0.7071f}, {0, 1}, {-0.7071f, 0.7071f}, {-1, 0}, {-0.7071f, -0.7071f}, {0, -1}, {0.7071f, -0.7071f}};
    static constexpr float kInner[3] = {1.0f, 0.86f, 0.78f}, kOuter[3] = {1.0f, 0.36f, 0.14f};
    const float across = 1.0f / (1080.0f * std::max(0.1f, k[14])), down = 1.0f / 1080.0f;   // a pixel at 1080 lines
    float inner[3] = {0, 0, 0}, outer[3] = {0, 0, 0};
    for (const auto& at : kRound) {
      look(u + at[0] * across * 7.0f, v + at[1] * down * 7.0f, s);
      const float near_light = SmoothStep(0.56f, 1.0f, std::max(s[0], std::max(s[1], s[2]))) *
                               (0.65f + 0.85f * std::clamp((s[0] - s[2]) * 1.4f, 0.0f, 1.0f));
      for (int i = 0; i < 3; ++i) inner[i] += s[i] * near_light;
      const float turned_x = at[0] * 0.9239f - at[1] * 0.3827f, turned_y = at[0] * 0.3827f + at[1] * 0.9239f;
      look(u + turned_x * across * 20.0f, v + turned_y * down * 20.0f, s);
      const float far_light = SmoothStep(0.52f, 1.0f, std::max(s[0], std::max(s[1], s[2]))) *
                              (0.40f + 1.10f * std::clamp((s[0] - s[2]) * 1.6f, 0.0f, 1.0f));
      for (int i = 0; i < 3; ++i) outer[i] += s[i] * far_light;
    }
    for (int i = 0; i < 3; ++i) {
      const float halo = inner[i] * 0.125f * kInner[i] * 0.55f + outer[i] * 0.125f * kOuter[i] * 0.68f;
      c[i] += halo * optics[0] * (1.0f - c[i] * 0.45f);
    }
  }
}

}  // namespace

void SampleOffset(int index, float* across, float* down) {
  if (index <= 0) {
    *across = *down = 0;
    return;
  }
  *across = static_cast<float>(Halton(index, 2) - 0.5);
  *down = static_cast<float>(Halton(index, 3) - 0.5);
}

void SampleOffset(int index, int samples, float* across, float* down) {
  float a = 0, d = 0;
  double mean_a = 0, mean_d = 0;
  for (int i = 0; i < samples; ++i) {
    SampleOffset(i, &a, &d);
    mean_a += a / static_cast<double>(samples);
    mean_d += d / static_cast<double>(samples);
  }
  SampleOffset(index, across, down);
  *across -= static_cast<float>(mean_a);
  *down -= static_cast<float>(mean_d);
}

FlyPose TurnedInView(const FlyPose& pose, double across, double up) {
  const Basis b = BasisOf(pose);
  // Which way the engine's axes turn: right x up is back (1) or its opposite (-1).
  const double hand = Dot(Cross(b.right, b.up), b.back) >= 0 ? 1.0 : -1.0;
  const Vec ahead = Unit(b.ahead() + b.right * across + b.up * up);
  const Vec back = -ahead;
  Vec right = Cross(b.up, back) * hand;
  if (Dot(right, right) < 1e-12) right = b.right;   // straight up or down: the old right stays
  right = Unit(right);
  const Vec new_up = Unit(Cross(back, right) * hand);
  float m[16] = {};
  m[0] = static_cast<float>(right.x);
  m[1] = static_cast<float>(right.y);
  m[2] = static_cast<float>(right.z);
  m[4] = static_cast<float>(new_up.x);
  m[5] = static_cast<float>(new_up.y);
  m[6] = static_cast<float>(new_up.z);
  m[8] = static_cast<float>(back.x);
  m[9] = static_cast<float>(back.y);
  m[10] = static_cast<float>(back.z);
  for (int i = 0; i < 3; ++i) m[12 + i] = pose.position[i];
  m[15] = 1;
  return ReadFlyMatrix(m);
}

FlyPose NudgedByPixels(const FlyPose& pose, float fov, uint32_t height, float across, float down) {
  if (height == 0 || (across == 0 && down == 0)) return pose;
  const double per_pixel = 2.0 * std::tan(std::clamp(static_cast<double>(fov), 1.0, 179.0) * kDegrees * 0.5) / height;
  return TurnedInView(pose, across * per_pixel, -down * per_pixel);
}

double ShutterOffset(int index, int samples, float shutter) {
  if (samples <= 1 || !(shutter > 0)) return 0.0;
  const double open = std::clamp(static_cast<double>(shutter), 0.0, 1.0);
  return ((index + 0.5) / samples - 0.5) * open;
}

double FirstShutterOffset(int index, int samples, float shutter, double next) {
  if (samples <= 1 || !(shutter > 0)) return 0.0;
  const double open = std::clamp(static_cast<double>(shutter), 0.0, 1.0);
  return (index + 0.5) / samples * std::min(open, std::max(0.5 * open, 1.0 - 0.5 * open * next));
}

const float* Linear16Table() { return LinearTable().data(); }

const uint16_t* Coded16Table() {
  static const std::vector<uint16_t> table = [] {
    std::vector<uint16_t> out(65536);
    for (size_t i = 0; i < out.size(); ++i) out[i] = Coded16(static_cast<double>(i) / 65535.0);
    return out;
  }();
  return table.data();
}

float Linear16(uint16_t coded) { return LinearTable()[coded]; }

double FrameLevel(const uint16_t* rgb, size_t values) {
  if (!rgb || values < 3) return 0.0;
  double sum = 0;
  size_t n = 0;
  for (size_t i = 0; i + 2 < values; i += 3 * 97) {
    sum += static_cast<double>(rgb[i]) + rgb[i + 1] + rgb[i + 2];
    n += 3;
  }
  return n ? sum / static_cast<double>(n) : 0.0;
}

size_t SteadyFrameOf(const double* levels, size_t count) {
  if (!levels || count == 0) return 0;
  size_t at = 0;
  for (int tries = 0; tries < kSteadyTries && at + 1 < count; ++tries) {
    if (SteadyLight(levels[at], levels[at + 1])) return at;
    ++at;
  }
  return at;
}

uint16_t Coded16(double c) {
  c = std::clamp(c, 0.0, 1.0);
  const double s = c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1 / 2.4) - 0.055;
  return static_cast<uint16_t>(std::lround(std::clamp(s, 0.0, 1.0) * 65535));
}

namespace {
// How much of the way from where a light is changed up to white its rise is bent, so that it ends at kStreakPeak and begins as steep as
// what is below it.
constexpr float kStreakBend = 1.0f - (1.0f - kStreakFrom) / (kStreakPeak - kStreakFrom);
}  // namespace

float StreakLight(float light) {
  if (!(light > kStreakFrom)) return light;
  const float up = (light - kStreakFrom) / (1.0f - kStreakFrom);
  return kStreakFrom + (1.0f - kStreakFrom) * up / (1.0f - kStreakBend * up);
}

float StreakShown(float light) {
  if (!(light > kStreakFrom)) return light;
  const float up = (light - kStreakFrom) / (1.0f - kStreakFrom);
  return kStreakFrom + (1.0f - kStreakFrom) * up / (1.0f + kStreakBend * up);
}

bool LinearMean::Add(const uint16_t* rgb, uint32_t width, uint32_t height, bool streaks) {
  if (!rgb || width == 0 || height == 0) return false;
  if (count_ > 0 && (width != width_ || height != height_ || streaks != streaks_)) return false;
  const size_t row = static_cast<size_t>(width) * 3;
  const size_t n = row * height;
  const float* linear = Linear16Table();
  streaks_ = streaks;
  if (streaks) {
    const bool first_frame = count_ == 0;
    if (first_frame) {
      width_ = width;
      height_ = height;
      sum_.resize(n);
    }
    OverRows(height, [&](uint32_t first, uint32_t last) {
      for (size_t i = static_cast<size_t>(first) * row, end = static_cast<size_t>(last) * row; i < end; i += 3) {
        float c[3] = {linear[rgb[i]], linear[rgb[i + 1]], linear[rgb[i + 2]]};
        // All three by the same: a red light stays as red.
        if (const float most = std::max({c[0], c[1], c[2]}); most > kStreakFrom) {
          const float by = StreakLight(most) / most;
          for (float& one : c) one *= by;
        }
        for (int k = 0; k < 3; ++k) sum_[i + k] = first_frame ? c[k] : sum_[i + k] + c[k];
      }
    });
    ++count_;
    return true;
  }
  if (count_ == 0) {
    width_ = width;
    height_ = height;
    sum_.resize(n);
    OverRows(height, [&](uint32_t first, uint32_t last) {
      float* dst = sum_.data();
      for (size_t i = static_cast<size_t>(first) * row, end = static_cast<size_t>(last) * row; i < end; ++i) {
        dst[i] = linear[rgb[i]];
      }
    });
  } else {
    OverRows(height, [&](uint32_t first, uint32_t last) {
      float* dst = sum_.data();
      for (size_t i = static_cast<size_t>(first) * row, end = static_cast<size_t>(last) * row; i < end; ++i) {
        dst[i] += linear[rgb[i]];
      }
    });
  }
  ++count_;
  return true;
}

bool LinearMean::AddShining(const uint16_t* rgb, uint32_t width, uint32_t height, float highlights) {
  if (!rgb || width == 0 || height == 0) return false;
  const size_t pixels = static_cast<size_t>(width) * height;
  if (count_ > 0 && (width != width_ || height != height_ || weight_.size() != pixels)) return false;
  const bool first_frame = (count_ == 0);
  if (first_frame) {
    width_ = width;
    height_ = height;
    sum_.resize(pixels * 3);
    weight_.resize(pixels);
  }
  const float* linear = Linear16Table();
  const float most = 5.0f * std::max(0.0f, highlights);
  OverRows(height, [&](uint32_t first, uint32_t last) {
    for (size_t i = static_cast<size_t>(first) * width, end = static_cast<size_t>(last) * width; i < end; ++i) {
      const uint16_t* c = rgb + i * 3;
      const float t = std::clamp((static_cast<float>(std::max({c[0], c[1], c[2]})) / 65535.0f - 0.75f) * 4.0f, 0.0f, 1.0f);
      const float w = 1.0f + most * t * t * (3.0f - 2.0f * t);
      if (first_frame) {
        weight_[i] = w;
        for (int k = 0; k < 3; ++k) sum_[i * 3 + k] = w * linear[c[k]];
      } else {
        weight_[i] += w;
        for (int k = 0; k < 3; ++k) sum_[i * 3 + k] += w * linear[c[k]];
      }
    }
  });
  ++count_;
  return true;
}

bool LinearMean::Mean(std::vector<uint16_t>* out) const {
  if (count_ == 0 || !out) return false;
  out->resize(sum_.size());
  const uint16_t* coded = Coded16Table();
  const float inv_count = 1.0f / static_cast<float>(count_);
  const bool weighted = !weight_.empty();
  OverRows(height_, [&](uint32_t first, uint32_t last) {
    uint16_t* dst = out->data();
    const float* src = sum_.data();
    if (streaks_) {
      for (size_t p = static_cast<size_t>(first) * width_, end = static_cast<size_t>(last) * width_; p < end; ++p) {
        float c[3];
        for (int k = 0; k < 3; ++k) c[k] = src[p * 3 + k] * inv_count;
        if (const float most = std::max({c[0], c[1], c[2]}); most > kStreakFrom) {
          const float by = StreakShown(most) / most;
          for (float& one : c) one *= by;
        }
        for (int k = 0; k < 3; ++k) dst[p * 3 + k] = LinearToSrgb16(c[k], coded);
      }
    } else if (!weighted) {
      const size_t row = static_cast<size_t>(width_) * 3;
      for (size_t i = static_cast<size_t>(first) * row, end = static_cast<size_t>(last) * row; i < end; ++i) {
        dst[i] = LinearToSrgb16(src[i] * inv_count, coded);
      }
    } else {
      const float* weights = weight_.data();
      for (size_t p = static_cast<size_t>(first) * width_, end = static_cast<size_t>(last) * width_; p < end; ++p) {
        const float inv_w = 1.0f / weights[p];
        const size_t base = p * 3;
        dst[base + 0] = LinearToSrgb16(src[base + 0] * inv_w, coded);
        dst[base + 1] = LinearToSrgb16(src[base + 1] * inv_w, coded);
        dst[base + 2] = LinearToSrgb16(src[base + 2] * inv_w, coded);
      }
    }
  });
  return true;
}

void LinearMean::Clear() {
  sum_.clear();
  weight_.clear();
  width_ = height_ = 0;
  count_ = 0;
  streaks_ = false;
}

std::vector<StillPart> PlanStillParts(const FlyPose& pose, float fov, float aspect, int parts, float overlap) {
  std::vector<StillPart> plan;
  parts = std::clamp(parts, 1, kMostParts);
  if (!(aspect > 0)) aspect = 16.0f / 9.0f;
  const View whole = ViewOf(pose, fov, aspect);
  for (int row = 0; row < parts; ++row) {
    for (int column = 0; column < parts; ++column) {
      const Share s = ShareOf(column, row, parts, whole.wide, whole.tall, overlap);
      StillPart part;
      part.column = column;
      part.row = row;
      part.pose = TurnedInView(pose, (s.x0 + s.x1) * 0.5, (s.y0 + s.y1) * 0.5);
      // As wide as it has to be to see its share and its overlap.
      const Basis b = BasisOf(part.pose);
      double need = 0;
      for (const double x : {s.x0 - s.margin_x, s.x1 + s.margin_x}) {
        for (const double y : {s.y0 - s.margin_y, s.y1 + s.margin_y}) {
          const Vec d = whole.axes.ahead() + whole.axes.right * x + whole.axes.up * y;
          const double ahead = Dot(d, b.ahead());
          if (!(ahead > 1e-9)) continue;
          need = std::max(need, std::fabs(Dot(d, b.up) / ahead));
          need = std::max(need, std::fabs(Dot(d, b.right) / ahead) / aspect);
        }
      }
      part.fov = static_cast<float>(2.0 * std::atan(need * 1.01) / kDegrees);
      plan.push_back(part);
    }
  }
  return plan;
}

bool JoinStillParts(const FlyPose& pose, float fov, int parts, float overlap, const std::vector<StillPart>& plan,
                    const std::vector<Picture16>& pictures, const Picture16& whole, Picture16* out) {
  if (!out || parts < 1 || parts > kMostParts || plan.size() != static_cast<size_t>(parts * parts) ||
      pictures.size() != plan.size() || whole.width == 0 || whole.height == 0 ||
      whole.rgb.size() != static_cast<size_t>(whole.width) * whole.height * 3) {
    return false;
  }
  for (const Picture16& p : pictures) {
    if (p.width != whole.width || p.height != whole.height || p.rgb.size() != whole.rgb.size()) return false;
  }
  const float* linear16 = Linear16Table();
  const uint16_t* srgb16 = Coded16Table();
  const double aspect = static_cast<double>(whole.width) / whole.height;
  const View whole_view = ViewOf(pose, fov, aspect);
  std::vector<View> views;
  std::vector<Gains> gains(plan.size());
  for (size_t i = 0; i < plan.size(); ++i) {
    views.push_back(ViewOf(plan[i].pose, plan[i].fov, aspect));
    gains[i].share = ShareOf(plan[i].column, plan[i].row, parts, whole_view.wide, whole_view.tall, overlap);
    MatchLight(whole_view, whole, views[i], pictures[i], linear16, &gains[i]);
  }
  out->width = whole.width * static_cast<uint32_t>(parts);
  out->height = whole.height * static_cast<uint32_t>(parts);
  out->rgb.resize(static_cast<size_t>(out->width) * out->height * 3);
  const double cw = 2.0 * whole_view.wide / parts, ch = 2.0 * whole_view.tall / parts;
  OverRows(out->height, [&](uint32_t first, uint32_t last) {
    for (uint32_t oy = first; oy < last; ++oy) {
      const double y = (1.0 - (oy + 0.5) / out->height * 2.0) * whole_view.tall;
      const int row = std::clamp(static_cast<int>(std::floor((whole_view.tall - y) / ch)), 0, parts - 1);
      for (uint32_t ox = 0; ox < out->width; ++ox) {
        const double x = ((ox + 0.5) / out->width * 2.0 - 1.0) * whole_view.wide;
        const int column = std::clamp(static_cast<int>(std::floor((x + whole_view.wide) / cw)), 0, parts - 1);
        const Vec d = whole_view.axes.ahead() + whole_view.axes.right * x + whole_view.axes.up * y;
        double sum[3] = {0, 0, 0}, total = 0;
        for (int r = std::max(0, row - 1); r <= std::min(parts - 1, row + 1); ++r) {
          for (int c = std::max(0, column - 1); c <= std::min(parts - 1, column + 1); ++c) {
            const size_t i = static_cast<size_t>(r * parts + c);
            const double w = Weight(gains[i].share, x, y);
            if (w <= 0) continue;
            double px = 0, py = 0;
            float light[3], gain[3];
            if (!views[i].Land(d, whole.width, whole.height, &px, &py) || !LightAt(pictures[i], linear16, px, py, light)) continue;
            gains[i].At(x, y, gain);
            for (int k = 0; k < 3; ++k) sum[k] += w * light[k] * gain[k];
            total += w;
          }
        }
        uint16_t* to = &out->rgb[(static_cast<size_t>(oy) * out->width + ox) * 3];
        if (total > 1e-9) {
          const double inv_total = 1.0 / total;
          for (int k = 0; k < 3; ++k) to[k] = LinearToSrgb16(static_cast<float>(sum[k] * inv_total), srgb16);
        } else {
          // Nowhere in a part (it should not be): the whole's own.
          double wx = 0, wy = 0;
          float light[3] = {0, 0, 0};
          if (whole_view.Land(d, whole.width, whole.height, &wx, &wy)) LightAt(whole, linear16, wx, wy, light);
          for (int k = 0; k < 3; ++k) to[k] = LinearToSrgb16(light[k], srgb16);
        }
      }
    }
  });
  return true;
}

bool JoinStillPlanes(const FlyPose& pose, float fov, int parts, float overlap, const std::vector<StillPart>& plan,
                     const std::vector<Plane>& planes, bool depth, Plane* out) {
  if (!out || parts < 1 || parts > kMostParts || plan.size() != static_cast<size_t>(parts * parts) || planes.size() != plan.size()) {
    return false;
  }
  const uint32_t w = planes[0].width, h = planes[0].height;
  if (!w || !h) return false;
  for (const Plane& p : planes) {
    if (p.width != w || p.height != h || p.value.size() != static_cast<size_t>(w) * h) return false;
  }
  const double aspect = static_cast<double>(w) / h;
  const View whole_view = ViewOf(pose, fov, aspect);
  std::vector<View> views;
  std::vector<Share> shares;
  for (const StillPart& part : plan) {
    views.push_back(ViewOf(part.pose, part.fov, aspect));
    shares.push_back(ShareOf(part.column, part.row, parts, whole_view.wide, whole_view.tall, overlap));
  }
  out->width = w * static_cast<uint32_t>(parts);
  out->height = h * static_cast<uint32_t>(parts);
  out->value.assign(static_cast<size_t>(out->width) * out->height, 0.0f);
  const double cw = 2.0 * whole_view.wide / parts, ch = 2.0 * whole_view.tall / parts;
  OverRows(out->height, [&](uint32_t first, uint32_t last) {
    for (uint32_t oy = first; oy < last; ++oy) {
      const double y = (1.0 - (oy + 0.5) / out->height * 2.0) * whole_view.tall;
      const int row = std::clamp(static_cast<int>(std::floor((whole_view.tall - y) / ch)), 0, parts - 1);
      for (uint32_t ox = 0; ox < out->width; ++ox) {
        const double x = ((ox + 0.5) / out->width * 2.0 - 1.0) * whole_view.wide;
        const int column = std::clamp(static_cast<int>(std::floor((x + whole_view.wide) / cw)), 0, parts - 1);
        const Vec d = whole_view.axes.ahead() + whole_view.axes.right * x + whole_view.axes.up * y;
        float& to = out->value[static_cast<size_t>(oy) * out->width + ox];
        double px = 0, py = 0;
        if (depth) {   // its own part's: the others' hold no more of it
          const View& view = views[static_cast<size_t>(row * parts + column)];
          const Plane& plane = planes[static_cast<size_t>(row * parts + column)];
          const double ahead = Dot(d, view.axes.ahead());   // `d` is one metre along the whole's axis
          if (!view.Land(d, w, h, &px, &py)) continue;
          const uint32_t sx = static_cast<uint32_t>(std::clamp(px, 0.0, w - 1.0)), sy = static_cast<uint32_t>(std::clamp(py, 0.0, h - 1.0));
          to = static_cast<float>(plane.value[static_cast<size_t>(sy) * w + sx] / ahead);
          continue;
        }
        double sum = 0, total = 0;
        for (int r = std::max(0, row - 1); r <= std::min(parts - 1, row + 1); ++r) {
          for (int c = std::max(0, column - 1); c <= std::min(parts - 1, column + 1); ++c) {
            const size_t i = static_cast<size_t>(r * parts + c);
            const double weight = Weight(shares[i], x, y);
            if (weight <= 0 || !views[i].Land(d, w, h, &px, &py) || px < 0 || py < 0 || px > w || py > h) continue;
            sum += weight * PlaneAt(planes[i], px, py);
            total += weight;
          }
        }
        if (total > 1e-9) to = static_cast<float>(sum / total);
      }
    }
  });
  return true;
}

float PlaneAt(const Plane& plane, double x, double y) {
  const int w = static_cast<int>(plane.width), h = static_cast<int>(plane.height);
  const double px = std::clamp(x - 0.5, 0.0, w - 1.0), py = std::clamp(y - 0.5, 0.0, h - 1.0);
  const int x0 = static_cast<int>(px), y0 = static_cast<int>(py);
  const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
  const float fx = static_cast<float>(px - x0), fy = static_cast<float>(py - y0);
  const auto at = [&](int cx, int cy) { return plane.value[static_cast<size_t>(cy) * plane.width + cx]; };
  const float top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * fx;
  const float bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * fx;
  return top + (bottom - top) * fy;
}

void GradePicture(const Grade& grade, unsigned frame, Picture16* picture, bool portrait, int parts) {
  if (!picture || !GradeActive(grade) || picture->width == 0 || picture->height == 0) return;
  const uint32_t w = picture->width, h = picture->height;
  if (picture->rgb.size() != static_cast<size_t>(w) * h * 3) return;
  float k[kGradeFloats];
  GradeConstants(grade, w, h, frame, k);
  float optics[4];
  GradeOptics(grade, optics);
  const bool lens = optics[0] > 0.001f || optics[1] > 0.001f || optics[2] > 0.001f;
  const float gain = k[0] * optics[3], pixels = static_cast<float>(std::max(1, parts));
  const float ratio = portrait ? (static_cast<float>(w) / h) * (16.0f / 9.0f) : 1.0f;
  const float scale_x = std::max(ratio, 1.0f), scale_y = std::max(1.0f / ratio, 1.0f);
  const float fisheye = std::clamp(grade.fisheye, 0.0f, 1.0f);
  const float fish_aspect = portrait ? (9.0f / 16.0f) : std::max(0.1f, static_cast<float>(w) / static_cast<float>(h));
  const float lut = LutShows(grade);
  const bool need_source = lens || fisheye > 0.001f || k[2] != 0.0f;
  std::vector<uint16_t> source_copy;
  if (need_source) source_copy = picture->rgb;
  const uint16_t* source = need_source ? source_copy.data() : picture->rgb.data();
  const bool has_gamma = std::fabs(k[1] - 1.0f) > 1e-5f;
  constexpr uint32_t kGammaSteps = 4096u;
  float gamma_lut[kGammaSteps + 1] = {};
  if (has_gamma) {
    // Indexed by sqrt(x) so even gamma = 0.5 has zero singularity at black (<= 0.01 LSB across all gamma in [0.5, 2]).
    constexpr float kInvSteps = 1.0f / static_cast<float>(kGammaSteps);
    for (uint32_t i = 0; i <= kGammaSteps; ++i) {
      const float u = static_cast<float>(i) * kInvSteps;
      gamma_lut[i] = std::pow(std::max(u * u, 0.000001f), k[1]);
    }
  }
  const auto apply_gamma = [&](float value) -> float {
    if (!has_gamma) return value;
    const float u = value > 0.0f
                        ? (value < 1.0f ? std::sqrt(value) * static_cast<float>(kGammaSteps)
                                        : static_cast<float>(kGammaSteps))
                        : 0.0f;
    const uint32_t lo = static_cast<uint32_t>(u);
    const uint32_t hi = lo < kGammaSteps ? lo + 1u : kGammaSteps;
    const float f = u - static_cast<float>(lo);
    return gamma_lut[lo] + (gamma_lut[hi] - gamma_lut[lo]) * f;
  };
  constexpr float kInv65535 = 1.0f / 65535.0f;
  const bool has_vignette = k[4] > 0.0f;
  OverRows(h, [&](uint32_t first, uint32_t last) {
    const auto at = [&](uint32_t px, uint32_t py, int c) {
      return source[(static_cast<size_t>(py) * w + px) * 3 + c] * kInv65535;
    };
    const auto sample_uv = [&](float su, float sv, int c) {
      const float fx = std::clamp(su * static_cast<float>(w) - 0.5f, 0.0f, static_cast<float>(w - 1));
      const float fy = std::clamp(sv * static_cast<float>(h) - 0.5f, 0.0f, static_cast<float>(h - 1));
      const uint32_t x0 = static_cast<uint32_t>(fx), y0 = static_cast<uint32_t>(fy);
      const uint32_t x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
      const float tx = fx - static_cast<float>(x0), ty = fy - static_cast<float>(y0);
      const float top = at(x0, y0, c) * (1.0f - tx) + at(x1, y0, c) * tx;
      const float bot = at(x0, y1, c) * (1.0f - tx) + at(x1, y1, c) * tx;
      return top * (1.0f - ty) + bot * ty;
    };
    const auto look = [&](float su, float sv, float out[3]) {   // sample_uv for all three
      const float fx = std::clamp(su * static_cast<float>(w) - 0.5f, 0.0f, static_cast<float>(w - 1));
      const float fy = std::clamp(sv * static_cast<float>(h) - 0.5f, 0.0f, static_cast<float>(h - 1));
      const uint32_t x0 = static_cast<uint32_t>(fx), y0 = static_cast<uint32_t>(fy);
      const uint32_t x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
      const float tx = fx - static_cast<float>(x0), ty = fy - static_cast<float>(y0);
      for (int c = 0; c < 3; ++c) {
        const float top = at(x0, y0, c) * (1.0f - tx) + at(x1, y0, c) * tx;
        const float bot = at(x0, y1, c) * (1.0f - tx) + at(x1, y1, c) * tx;
        out[c] = top * (1.0f - ty) + bot * ty;
      }
    };
    for (uint32_t y = first; y < last; ++y) {
      const float v = (y + 0.5f) / h;
      const float frame_v = (v - 0.5f) * scale_y + 0.5f;
      for (uint32_t x = 0; x < w; ++x) {
        const float u = (x + 0.5f) / w;
        const float frame_u = (u - 0.5f) * scale_x + 0.5f;
        const float shade = has_vignette ? 1.0f - k[4] * VignetteShade(frame_u, frame_v) : 1.0f;
        float c[3];
        if (!need_source) {
          const uint16_t* px = &source[(static_cast<size_t>(y) * w + x) * 3];
          for (int i = 0; i < 3; ++i) {
            c[i] = apply_gamma(std::clamp((px[i] * kInv65535) * gain, 0.0f, 1.0f));
          }
        } else if (lens) {
          float wu = frame_u, wv = frame_v;
          FisheyeWarp(frame_u, frame_v, fisheye, fish_aspect, &wu, &wv);
          LensLight(look, k, optics, pixels, frame_u - 0.5f, frame_v - 0.5f, (wu - 0.5f) / scale_x + 0.5f, (wv - 0.5f) / scale_y + 0.5f, c);
          for (float& value : c) value = apply_gamma(std::clamp(value * gain, 0.0f, 1.0f));
        } else if (fisheye > 0.001f) {
          float wu = frame_u, wv = frame_v;
          FisheyeWarp(frame_u, frame_v, fisheye, fish_aspect, &wu, &wv);
          const float su = (wu - 0.5f) / scale_x + 0.5f;
          const float sv = (wv - 0.5f) / scale_y + 0.5f;
          const float du = 1.0f / static_cast<float>(w), dv = 1.0f / static_cast<float>(h);
          for (int i = 0; i < 3; ++i) {
            const float colour = sample_uv(su, sv, i);
            const float around = (sample_uv(su - du, sv, i) + sample_uv(su + du, sv, i) +
                                  sample_uv(su, sv - dv, i) + sample_uv(su, sv + dv, i)) * 0.25f;
            float value = colour + (colour - around) * k[2];
            value = std::clamp(value * gain, 0.0f, 1.0f);
            c[i] = apply_gamma(value);
          }
        } else {
          const uint32_t left = x > 0 ? x - 1 : 0, right = std::min(x + 1, w - 1);
          const uint32_t above = y > 0 ? y - 1 : 0, below = std::min(y + 1, h - 1);
          for (int i = 0; i < 3; ++i) {
            const float colour = at(x, y, i);
            const float around = (at(left, y, i) + at(right, y, i) + at(x, above, i) + at(x, below, i)) * 0.25f;
            float value = colour + (colour - around) * k[2];
            value = std::clamp(value * gain, 0.0f, 1.0f);
            c[i] = apply_gamma(value);
          }
        }
        c[0] *= 1.f + .18f * grade.temperature;
        c[2] *= 1.f - .18f * grade.temperature;
        const float grey = .2126f*c[0] + .7152f*c[1] + .0722f*c[2];
        for (float& channel : c) {
          channel += (channel - grey) * grade.saturation;
          channel = std::clamp(channel + (channel - .5f) * grade.contrast, 0.f, 1.f);
        }
        TintColour(grade, c);
        if (lut > 0) {
          for (float& channel : c) channel = std::clamp(channel, 0.f, 1.f);
          ApplyLut(*grade.lut, lut, c);
        }
        for (float& channel : c) channel = Matted(std::clamp(channel, 0.f, 1.f) * shade, grade.matte);
        if (k[5] > 0) {
          const float cx = (x + 0.5f) / k[6], cy = (y + 0.5f) / k[6];
          float n = 0;
          if (k[11] > 0.5f) {
            n = (SmoothSpeck(cx, cy, k[7]) - 0.5f) * 1.1f + (SmoothSpeck(cx * 2.0f + 17.0f, cy * 2.0f + 17.0f, k[7] + 3.0f) - 0.5f) * 0.7f;
          } else {
            n = Speck(std::floor(cx), std::floor(cy), k[7]) - 0.5f;
          }
          const float luma = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
          const float amount = n * 2.0f * k[5] * (1.0f - 0.6f * luma) * (0.35f + 0.65f * std::clamp(luma * 5.0f, 0.0f, 1.0f));
          for (int i = 0; i < 3; ++i) c[i] += amount * k[8 + i];
        }
        uint16_t* to = &picture->rgb[(static_cast<size_t>(y) * w + x) * 3];
        for (int i = 0; i < 3; ++i) {
          const float scaled = c[i] * k[3];
          const float clamped = scaled > 0.0f ? (scaled < 1.0f ? scaled : 1.0f) : 0.0f;
          to[i] = static_cast<uint16_t>(clamped * 65535.0f + 0.5f);
        }
      }
    }
  });
}

}  // namespace gta6d
