// Exports finer than the game's picture (core/render_samples.h): the offsets within a pixel, a camera turned within
// its view, the shutter, the mean in linear light, a large still joined from parts of a made-up world drawn as the
// game would draw them (with an exposure and a vignette of each part's own), and the grade done to a finished
// picture as the editor's pass does it.

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/fly_camera.h"
#include "core/grade.h"
#include "core/render_samples.h"

#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) <= (eps))

using namespace gta6d;

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Dir {
  double x, y, z;
};

// Where a pose looks, and its right and up, as the engine's matrix has them.
void Axes(const FlyPose& pose, Dir* right, Dir* up, Dir* ahead) {
  float m[16];
  WriteFlyMatrix(pose, m);
  *right = {m[0], m[1], m[2]};
  *up = {m[4], m[5], m[6]};
  *ahead = {-m[8], -m[9], -m[10]};
}

double Dot(Dir a, Dir b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// A made-up world: a smooth pattern over every direction, in linear light.
void WorldLight(Dir d, float out[3]) {
  const double l = std::sqrt(Dot(d, d));
  const double x = d.x / l, y = d.y / l, z = d.z / l;
  out[0] = static_cast<float>(0.35 + 0.25 * std::sin(9.0 * x + 2.0 * y) * std::cos(7.0 * z));
  out[1] = static_cast<float>(0.30 + 0.20 * std::cos(11.0 * y - 3.0 * x));
  out[2] = static_cast<float>(0.25 + 0.15 * std::sin(5.0 * z + 6.0 * y));
}

// The world as the game would draw it from `pose`: `gain` times its light, darker toward the corners by
// `vignette` (as the game's own exposure and vignette would make one part unlike another).
Picture16 Draw(const FlyPose& pose, float fov, uint32_t width, uint32_t height, float gain, float vignette) {
  Dir right, up, ahead;
  Axes(pose, &right, &up, &ahead);
  const double tall = std::tan(fov * kPi / 360.0), wide = tall * width / height;
  Picture16 p;
  p.width = width;
  p.height = height;
  p.rgb.resize(static_cast<size_t>(width) * height * 3);
  for (uint32_t py = 0; py < height; ++py) {
    for (uint32_t px = 0; px < width; ++px) {
      const double x = ((px + 0.5) / width * 2.0 - 1.0) * wide, y = (1.0 - (py + 0.5) / height * 2.0) * tall;
      const Dir d{ahead.x + right.x * x + up.x * y, ahead.y + right.y * x + up.y * y, ahead.z + right.z * x + up.z * y};
      float light[3];
      WorldLight(d, light);
      const double u = (px + 0.5) / width - 0.5, v = (py + 0.5) / height - 0.5;
      const double shade = 1.0 - vignette * std::min(1.0, 2.0 * (u * u + v * v));
      for (int c = 0; c < 3; ++c) p.rgb[(static_cast<size_t>(py) * width + px) * 3 + c] = Coded16(light[c] * gain * shade);
    }
  }
  return p;
}

double MeanLightDifference(const Picture16& a, const Picture16& b) {
  double sum = 0;
  for (size_t i = 0; i < a.rgb.size(); ++i) sum += std::fabs(Linear16(a.rgb[i]) - Linear16(b.rgb[i]));
  return sum / static_cast<double>(a.rgb.size());
}

void OffsetsCoverThePixel() {
  float x = 1, y = 1;
  SampleOffset(0, &x, &y);
  CHECK(x == 0 && y == 0);
  double sx = 0, sy = 0;
  for (int i = 1; i <= 64; ++i) {
    SampleOffset(i, &x, &y);
    CHECK(x >= -0.5f && x < 0.5f && y >= -0.5f && y < 0.5f);
    sx += x;
    sy += y;
  }
  CHECK_NEAR(sx / 64, 0.0, 0.03);
  CHECK_NEAR(sy / 64, 0.0, 0.03);
  // No two of the first sixteen on one place.
  for (int i = 1; i <= 16; ++i) {
    for (int j = i + 1; j <= 16; ++j) {
      float ax, ay, bx, by;
      SampleOffset(i, &ax, &ay);
      SampleOffset(j, &bx, &by);
      CHECK(std::fabs(ax - bx) + std::fabs(ay - by) > 1e-3f);
    }
  }
}

void ATurnWithinTheView() {
  FlyPose pose;
  pose.position[0] = 4;
  pose.position[1] = 2;
  pose.position[2] = -7;
  pose.yaw = 0.7f;
  pose.pitch = -0.2f;
  pose.roll = 0.15f;
  // No turn: the same pose.
  const FlyPose same = TurnedInView(pose, 0, 0);
  CHECK_NEAR(same.yaw, pose.yaw, 1e-4);
  CHECK_NEAR(same.pitch, pose.pitch, 1e-4);
  CHECK_NEAR(same.roll, pose.roll, 1e-4);
  CHECK(same.position[0] == pose.position[0] && same.position[2] == pose.position[2]);
  // Turned toward a place of the picture: it looks straight at it, its place kept.
  Dir right, up, ahead;
  Axes(pose, &right, &up, &ahead);
  const double across = 0.3, above = -0.2;
  const Dir wanted{ahead.x + right.x * across + up.x * above, ahead.y + right.y * across + up.y * above,
                   ahead.z + right.z * across + up.z * above};
  const FlyPose turned = TurnedInView(pose, across, above);
  Dir r2, u2, a2;
  Axes(turned, &r2, &u2, &a2);
  const double cosine = Dot(wanted, a2) / std::sqrt(Dot(wanted, wanted));
  CHECK_NEAR(cosine, 1.0, 1e-5);
  CHECK(turned.position[1] == pose.position[1]);
  // The new right stays level to the old up: no roll of its own.
  CHECK_NEAR(Dot(r2, up), 0.0, 1e-4);
  // A nudge of a pixel moves the view by a pixel's angle.
  const FlyPose nudged = NudgedByPixels(pose, 40.0f, 1000, 1.0f, 0.0f);
  Dir r3, u3, a3;
  Axes(nudged, &r3, &u3, &a3);
  const double per_pixel = 2.0 * std::tan(20.0 * kPi / 180.0) / 1000.0;
  CHECK_NEAR(Dot(a3, right) / Dot(a3, ahead), per_pixel, 1e-6);
}

void TheShutter() {
  CHECK(ShutterOffset(0, 1, 0.5f) == 0.0);
  CHECK(ShutterOffset(2, 4, 0.0f) == 0.0);
  CHECK_NEAR(ShutterOffset(0, 4, 0.5f), -0.1875, 1e-12);
  CHECK_NEAR(ShutterOffset(1, 4, 0.5f), -0.0625, 1e-12);
  CHECK_NEAR(ShutterOffset(3, 4, 0.5f), 0.1875, 1e-12);
  CHECK_NEAR(ShutterOffset(7, 8, 1.0f), 0.4375, 1e-12);
}

void TheMeanIsOfLight() {
  LinearMean mean;
  const std::vector<uint16_t> black(12, 0), white(12, 65535), odd(6, 100);
  CHECK(mean.Add(black.data(), 2, 2));
  CHECK(mean.Add(white.data(), 2, 2));
  CHECK(!mean.Add(odd.data(), 1, 2));   // another size
  CHECK(mean.count() == 2);
  std::vector<uint16_t> out;
  CHECK(mean.Mean(&out));
  CHECK(out.size() == 12);
  // Half the light is 0.735 of white as the picture codes it, not a half.
  CHECK_NEAR(out[0] / 65535.0, 0.7354, 0.002);
  // A picture with itself is itself.
  LinearMean one;
  std::vector<uint16_t> shades(12);
  for (size_t i = 0; i < shades.size(); ++i) shades[i] = static_cast<uint16_t>(i * 5000 + 37);
  one.Add(shades.data(), 2, 2);
  one.Add(shades.data(), 2, 2);
  std::vector<uint16_t> back;
  one.Mean(&back);
  for (size_t i = 0; i < shades.size(); ++i) CHECK(std::abs(static_cast<int>(back[i]) - static_cast<int>(shades[i])) <= 2);
}

void PartsCoverTheWhole() {
  FlyPose pose;
  pose.yaw = 0.4f;
  pose.pitch = 0.1f;
  pose.roll = 0.05f;
  for (int parts = 1; parts <= 3; ++parts) {
    const std::vector<StillPart> plan = PlanStillParts(pose, 50.0f, 1.6f, parts, 0.12f);
    CHECK(plan.size() == static_cast<size_t>(parts * parts));
    for (const StillPart& part : plan) {
      // Narrower than the whole, wider than its share alone (one part is the whole and its overlap).
      if (parts > 1) CHECK(part.fov < 50.0f && part.fov > 50.0f / parts);
    }
  }
  const std::vector<StillPart> two = PlanStillParts(pose, 50.0f, 1.6f, 2, 0.12f);
  // Row by row from the top left: the first looks left of and above the middle.
  Dir right, up, ahead, r0, u0, a0;
  Axes(pose, &right, &up, &ahead);
  Axes(two[0].pose, &r0, &u0, &a0);
  CHECK(Dot(a0, right) < 0 && Dot(a0, up) > 0);
  CHECK(two[1].column == 1 && two[1].row == 0 && two[2].row == 1);
}

void AStillJoinedFromParts() {
  FlyPose pose;
  pose.position[1] = 3;
  pose.yaw = 1.1f;
  pose.pitch = 0.25f;
  pose.roll = -0.1f;
  const float fov = 45.0f;
  const uint32_t w = 96, h = 60;
  for (int parts = 2; parts <= 3; ++parts) {
    const float overlap = 0.12f;
    const std::vector<StillPart> plan = PlanStillParts(pose, fov, static_cast<float>(w) / h, parts, overlap);
    // Each part drawn brighter or darker than the whole and with a vignette of its own, as the game's exposure
    // and its lens would have it; the whole as it should be.
    std::vector<Picture16> pictures;
    for (size_t i = 0; i < plan.size(); ++i) {
      pictures.push_back(Draw(plan[i].pose, plan[i].fov, w, h, 0.8f + 0.15f * static_cast<float>(i % 3), 0.25f));
    }
    const Picture16 whole = Draw(pose, fov, w, h, 1.0f, 0.0f);
    Picture16 joined;
    CHECK(JoinStillParts(pose, fov, parts, overlap, plan, pictures, whole, &joined));
    CHECK(joined.width == w * parts && joined.height == h * parts);
    // Against the world drawn at that size at once.
    const Picture16 truth = Draw(pose, fov, w * parts, h * parts, 1.0f, 0.0f);
    const double off = MeanLightDifference(joined, truth);
    CHECK(off < 0.01);
    // Without the light matched it would be far off: the test can tell.
    Picture16 unmatched;
    std::vector<Picture16> plain = pictures;
    CHECK(JoinStillParts(pose, fov, parts, overlap, plan, plain, plain[0], &unmatched));
    CHECK(MeanLightDifference(unmatched, truth) > off * 2);
  }
  // Pictures that do not fit the plan.
  const std::vector<StillPart> plan = PlanStillParts(pose, fov, 1.6f, 2, 0.1f);
  Picture16 out;
  std::vector<Picture16> three(3, Draw(pose, fov, w, h, 1, 0));
  CHECK(!JoinStillParts(pose, fov, 2, 0.1f, plan, three, three[0], &out));
}

// The light of `a` over that of `b` in the outermost `band` pixels on every side, and in all that is further in.
void LightRatios(const Picture16& a, const Picture16& b, uint32_t band, double* edge, double* inside) {
  double sum[2][2] = {};
  for (uint32_t y = 0; y < a.height; ++y) {
    for (uint32_t x = 0; x < a.width; ++x) {
      const bool in = x >= band && y >= band && x + band < a.width && y + band < a.height;
      for (size_t c = 0; c < 3; ++c) {
        const size_t at = (static_cast<size_t>(y) * a.width + x) * 3 + c;
        sum[in][0] += Linear16(a.rgb[at]);
        sum[in][1] += Linear16(b.rgb[at]);
      }
    }
  }
  *edge = sum[0][0] / sum[0][1];
  *inside = sum[1][0] / sum[1][1];
}

// Parts lit unlike the whole (the game exposes each view for itself) join to its light right up to the edge, where a
// part's overlap reaches past all that the whole shows.
void TheEdgeOfAJoinedStill() {
  FlyPose pose;
  pose.yaw = -0.6f;
  const float fov = 40.0f, overlap = 0.12f;
  const uint32_t w = 128, h = 72;
  const Picture16 whole = Draw(pose, fov, w, h, 1.0f, 0.0f);
  for (int parts = 2; parts <= 3; ++parts) {
    const std::vector<StillPart> plan = PlanStillParts(pose, fov, static_cast<float>(w) / h, parts, overlap);
    const Picture16 truth = Draw(pose, fov, w * parts, h * parts, 1.0f, 0.0f);
    for (const float light : {0.6f, 0.9f, 1.15f, 1.5f}) {
      std::vector<Picture16> pictures;
      for (const StillPart& part : plan) pictures.push_back(Draw(part.pose, part.fov, w, h, light, 0.0f));
      Picture16 joined;
      CHECK(JoinStillParts(pose, fov, parts, overlap, plan, pictures, whole, &joined));
      double edge = 0, inside = 0;
      LightRatios(joined, truth, 4, &edge, &inside);
      const bool even = std::fabs(edge - 1.0) < 0.005 && std::fabs(inside - 1.0) < 0.005;
      CHECK(even);
      if (!even) std::printf("  %d x %d parts of %.2f times the light: the edge %.3f, inside %.3f\n", parts, parts, light, edge, inside);
    }
  }
}

void TheGradeAsThePassDoesIt() {
  Picture16 p;
  p.width = 8;
  p.height = 6;
  p.rgb.resize(8 * 6 * 3);
  for (size_t i = 0; i < p.rgb.size(); ++i) p.rgb[i] = static_cast<uint16_t>((i * 7919) % 65536);
  // No grade: nothing changes.
  Picture16 same = p;
  GradePicture(Grade{}, 3, &same);
  CHECK(same.rgb == p.rgb);
  // Exposure, brightness, sharpness, fade and a vignette: GradedPixel's arithmetic at every pixel.
  Grade g;
  g.exposure = 0.7f;
  g.brightness = 0.2f;
  g.sharpness = 1.6f;
  g.fade = 0.1f;
  g.vignette = true;
  Picture16 graded = p;
  GradePicture(g, 0, &graded);
  float k[kGradeFloats];
  GradeConstants(g, p.width, p.height, 0, k);
  int worst = 0;
  for (uint32_t y = 0; y < p.height; ++y) {
    for (uint32_t x = 0; x < p.width; ++x) {
      const auto at = [&](uint32_t px, uint32_t py, int c) { return p.rgb[(py * p.width + px) * 3 + c] / 65535.0f; };
      float colour[3], around[3], out[3];
      for (int c = 0; c < 3; ++c) {
        colour[c] = at(x, y, c);
        around[c] = (at(x > 0 ? x - 1 : 0, y, c) + at(std::min(x + 1, p.width - 1), y, c) + at(x, y > 0 ? y - 1 : 0, c) +
                     at(x, std::min(y + 1, p.height - 1), c)) * 0.25f;
      }
      GradedPixel(k, colour, around, (x + 0.5f) / p.width, (y + 0.5f) / p.height, out);
      for (int c = 0; c < 3; ++c) {
        worst = std::max(worst, std::abs(static_cast<int>(graded.rgb[(y * p.width + x) * 3 + c]) - static_cast<int>(std::lround(out[c] * 65535.0f))));
      }
    }
  }
  CHECK(worst <= 2);
  // Teal darks, cream lights and faded film: a dark grey turns teal, a light one cream, and black and white are lifted
  // and softened without a colour of their own in the black.
  Picture16 greys;
  greys.width = 4;
  greys.height = 1;
  for (const int grey : {0, 16000, 32768, 65535}) greys.rgb.insert(greys.rgb.end(), size_t{3}, static_cast<uint16_t>(grey));
  Grade film;
  film.shadow_tint = -1.0f;
  film.highlight_tint = 1.0f;
  CHECK(GradeActive(film));
  Picture16 tinted = greys;
  GradePicture(film, 0, &tinted);
  CHECK(tinted.rgb[0] == 0 && tinted.rgb[1] == 0 && tinted.rgb[2] == 0);
  CHECK(tinted.rgb[3] + 2000 < tinted.rgb[4] && tinted.rgb[3] + 1000 < tinted.rgb[5]);
  CHECK(tinted.rgb[11] + 10000 < tinted.rgb[9] && tinted.rgb[9] > 60000);
  film.shadow_tint = film.highlight_tint = 0;
  film.matte = 0.5f;
  Picture16 faded = greys;
  GradePicture(film, 0, &faded);
  CHECK(std::abs(faded.rgb[0] - static_cast<int>(0.08f * 65535)) <= 2 && faded.rgb[0] == faded.rgb[2]);
  CHECK(std::abs(faded.rgb[9] - static_cast<int>(0.90f * 65535)) <= 2);
  // Grain: the picture moves by at most the grain's strength, and another frame's grain is another.
  Grade grainy;
  grainy.grain = true;
  grainy.grain_amount = 6.0f;
  Picture16 a = p, b = p;
  GradePicture(grainy, 1, &a);
  GradePicture(grainy, 2, &b);
  CHECK(a.rgb != p.rgb);
  CHECK(a.rgb != b.rgb);
  int most = 0;
  for (size_t i = 0; i < p.rgb.size(); ++i) most = std::max(most, std::abs(static_cast<int>(a.rgb[i]) - static_cast<int>(p.rgb[i])));
  CHECK(most <= static_cast<int>(6.0f * kGrainStrength * 1.6f * 65535.0f) + 2);
  // Fisheye: best-quality CPU grading warps pixels radially toward the center (matching the D3D12 shader).
  Picture16 grid;
  grid.width = 64;
  grid.height = 36;
  grid.rgb.resize(static_cast<size_t>(grid.width) * grid.height * 3);
  for (uint32_t y = 0; y < grid.height; ++y) {
    for (uint32_t x = 0; x < grid.width; ++x) {
      const uint16_t rr = static_cast<uint16_t>((x * 65535u) / (grid.width - 1));
      const uint16_t gg = static_cast<uint16_t>((y * 65535u) / (grid.height - 1));
      grid.rgb[(y * grid.width + x) * 3 + 0] = rr;
      grid.rgb[(y * grid.width + x) * 3 + 1] = gg;
      grid.rgb[(y * grid.width + x) * 3 + 2] = 32768;
    }
  }
  Grade fish;
  fish.fisheye = 0.85f;
  Picture16 warped = grid;
  GradePicture(fish, 0, &warped);
  // Mid-edge pixel at (56, 18) samples closer to center than x=56, so its red channel drops noticeably.
  const uint16_t orig_r = grid.rgb[(18 * grid.width + 56) * 3 + 0];
  const uint16_t warp_r = warped.rgb[(18 * grid.width + 56) * 3 + 0];
  CHECK(warp_r < orig_r - 3000);
  // Center pixel stays unchanged.
  const uint16_t orig_mid = grid.rgb[(18 * grid.width + 32) * 3 + 0];
  const uint16_t warp_mid = warped.rgb[(18 * grid.width + 32) * 3 + 0];
  CHECK(std::abs(static_cast<int>(warp_mid) - static_cast<int>(orig_mid)) <= 600);
}

// The film's LUT comes after the tints and before the vignette and the grain, and without strength it is not there.
void TheLutInItsPlace() {
  std::string text = "LUT_3D_SIZE 2\n";
  for (int i = 0; i < 8; ++i) text += std::string(i & 4 ? "1 " : "0 ") + (i & 2 ? "0 " : "1 ") + (i & 1 ? "1\n" : "0\n");   // red and blue change places, green round
  CubeLut lut;
  CHECK(ReadCubeLut(text, &lut, nullptr));
  Picture16 p;
  p.width = 64;
  p.height = 36;
  p.rgb.resize(static_cast<size_t>(p.width) * p.height * 3);
  for (size_t i = 0; i < p.rgb.size(); i += 3) {
    p.rgb[i] = 10000;
    p.rgb[i + 1] = 20000;
    p.rgb[i + 2] = 50000;
  }
  Grade grade;
  grade.lut = std::make_shared<const CubeLut>(lut);
  CHECK(GradeActive(grade));
  Picture16 made = p;
  GradePicture(grade, 0, &made);
  const size_t middle = (18 * 64 + 32) * 3;
  CHECK_NEAR(made.rgb[middle], 50000, 2);
  CHECK_NEAR(made.rgb[middle + 1], 65535 - 20000, 2);
  CHECK_NEAR(made.rgb[middle + 2], 10000, 2);
  grade.lut_strength = 0.5f;
  made = p;
  GradePicture(grade, 0, &made);
  CHECK_NEAR(made.rgb[middle], 30000, 2);
  grade.lut_strength = 0;
  CHECK(!GradeActive(grade));
  // The tints first: the LUT takes the colour they made. The vignette after: its corners are dark whatever the LUT says.
  grade.lut_strength = 1;
  grade.temperature = 0.8f;
  Grade tint = grade;
  tint.lut = nullptr;
  Picture16 tinted = p;
  GradePicture(tint, 0, &tinted);
  made = p;
  GradePicture(grade, 0, &made);
  CHECK_NEAR(made.rgb[middle], tinted.rgb[middle + 2], 2);
  CHECK_NEAR(made.rgb[middle + 2], tinted.rgb[middle], 2);
  Grade dark = grade;
  dark.temperature = 0;
  dark.vignette = true;
  dark.vignette_amount = 2;
  Picture16 cornered = p;
  GradePicture(dark, 0, &cornered);
  CHECK(cornered.rgb[1] < 65535 - 20000 - 3000);
  float numbers[2];
  GradeLut(grade, numbers);
  CHECK(numbers[0] == 2 && numbers[1] == 1);
  GradeLut(tint, numbers);
  CHECK(numbers[0] == 0 && numbers[1] == 0);
}

// The frames' levels read in the game on 2026-12-17 (the green mean, thousandths, a frame each): a frame without its
// bounced light (78), the slow recovery after it, and a dip without a dark frame (218, ...).
void AFrameWithoutItsBouncedLight() {
  const double steady[] = {228, 228, 227, 228};
  CHECK(SteadyFrameOf(steady, 4) == 0);
  // Taken on the dark frame: passed, and every frame while the light comes back, until it stands.
  const double dark[] = {78, 222, 223, 225, 226, 226.4, 226.9, 227.2, 227.4, 227.5, 227.5, 227.6};
  const size_t taken = SteadyFrameOf(dark, 12);
  CHECK(taken >= 6);
  CHECK(dark[taken] > 226.8);
  // A good frame followed by a dark one is taken: only a frame the next one outshines is passed.
  const double before[] = {228, 78, 222};
  CHECK(SteadyFrameOf(before, 3) == 0);
  const double dip[] = {218, 222, 224, 225, 226, 226.3, 226.6, 226.8, 226.9, 227.0, 227.0};
  CHECK(SteadyFrameOf(dip, 11) >= 4);   // past the steep part: within half a percent of where it settles
  // A light that keeps rising (a lamp coming on) is taken after kSteadyTries frames anyway.
  std::vector<double> rising(40);
  for (size_t i = 0; i < rising.size(); ++i) rising[i] = 100.0 * std::pow(1.01, static_cast<double>(i));
  CHECK(SteadyFrameOf(rising.data(), rising.size()) == static_cast<size_t>(kSteadyTries));
  // A frame's level is its values' mean.
  std::vector<uint16_t> flat(1920 * 4 * 3, 30000);
  CHECK_NEAR(FrameLevel(flat.data(), flat.size()), 30000.0, 1e-6);
  CHECK(FrameLevel(nullptr, 0) == 0.0);
}

}  // namespace

int main() {
  AFrameWithoutItsBouncedLight();
  OffsetsCoverThePixel();
  ATurnWithinTheView();
  TheShutter();
  TheMeanIsOfLight();
  PartsCoverTheWhole();
  AStillJoinedFromParts();
  TheEdgeOfAJoinedStill();
  TheGradeAsThePassDoesIt();
  TheLutInItsPlace();
  return test::Finish("render_samples_tests");
}
