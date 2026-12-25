// The real lens of stills and videos (core/real_lens.h): its points on the glass, how wide the glass is for a film's own
// blur, that what is in focus stays where it is from every point (the edges of a wide view too, once a frame is put
// straight), and that everything else moves by its disc in the editor's blur.

#include "core/real_lens.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

#include "check.h"
#include "core/render_samples.h"

#define CHECK_NEAR(a, b, eps) CHECK(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= (eps))

using namespace gta6d;

namespace {

constexpr float kAspect = 16.0f / 9.0f;

struct Place { double x, y, z; };

// `right`, `up` and `ahead` metres from a camera.
Place From(const FlyPose& pose, double right, double up, double ahead) {
  float m[16];
  WriteFlyMatrix(pose, m);
  return {pose.position[0] + m[0] * right + m[4] * up - m[8] * ahead, pose.position[1] + m[1] * right + m[5] * up - m[9] * ahead,
          pose.position[2] + m[2] * right + m[6] * up - m[10] * ahead};
}
// Where a camera has it in a picture 1080 pixels high, from its middle.
void Pixel(const FlyPose& pose, float fov, Place p, double* x, double* y) {
  float m[16];
  WriteFlyMatrix(pose, m);
  const double d[3] = {p.x - pose.position[0], p.y - pose.position[1], p.z - pose.position[2]};
  const auto on = [&](int row) { return d[0] * m[row * 4] + d[1] * m[row * 4 + 1] + d[2] * m[row * 4 + 2]; };
  const double tall = std::tan(fov * 0.00872664625997), ahead = -on(2);
  *x = on(0) / ahead / tall * 540.0;
  *y = on(1) / ahead / tall * 540.0;
}
// Where the picture put straight has it: the place whose way through `back` ends there.
void Straight(const GlassLook& look, float fov, Place p, double* x, double* y) {
  double seen_x = 0, seen_y = 0;
  Pixel(look.pose, look.fov, p, &seen_x, &seen_y);
  if (!look.askew) {
    *x = seen_x;
    *y = seen_y;
    return;
  }
  const double seen = std::tan(look.fov * 0.00872664625997), tall = std::tan(fov * 0.00872664625997);
  const double to_x = seen_x / 540.0 * seen, to_y = seen_y / 540.0 * seen;
  double at_x = to_x, at_y = to_y;
  for (int i = 0; i < 30; ++i) {   // it is nearly the same place, so stepping by what is left finds it
    const double* m = look.back;
    const double w = m[6] * at_x + m[7] * at_y + m[8];
    at_x += to_x - (m[0] * at_x + m[1] * at_y + m[2]) / w;
    at_y += to_y - (m[3] * at_x + m[4] * at_y + m[5]) / w;
  }
  *x = at_x / tall * 540.0;
  *y = at_y / tall * 540.0;
}

FlyPose Somewhere() {
  FlyPose pose;
  pose.position[0] = 12.0f;
  pose.position[1] = 3.0f;
  pose.position[2] = -40.0f;
  pose.yaw = 0.7f;
  pose.pitch = -0.1f;
  pose.roll = 0.12f;
  return pose;
}

void ThePointsShareTheGlassEvenly() {
  for (const int count : {32, 64, 128, 256}) {
    double x = 0, y = 0, far_away = 0, second = 0, early = 0;
    std::set<std::pair<float, float>> all;
    for (int i = 0; i < count; ++i) {
      const GlassPoint p = GlassPointOf(i, count);
      const double r = std::hypot(p.across, p.up);
      all.insert({p.across, p.up});
      x += p.across;
      y += p.up;
      far_away = std::max(far_away, r);
      second += r * r;
      early += (i - (count - 1) * 0.5) * r;
    }
    CHECK(static_cast<int>(all.size()) == count);
    CHECK(far_away <= 1.0 && far_away > 0.98);
    CHECK_NEAR(x / count, 0, 0.02);
    CHECK_NEAR(y / count, 0, 0.02);
    CHECK_NEAR(second / count, 0.5, 0.01);   // an even disc's
    CHECK_NEAR(early / count / count, 0, 0.02);   // the first frames are of no other ring than the last
  }
  CHECK(GlassPointOf(0, 1).across == 0 && GlassPointOf(0, 1).up == 0);
  // Six blades: nothing outside the hexagon, and its corners reached.
  double flat = 0, corner = 0;
  for (int i = 0; i < 256; ++i) {
    const GlassPoint p = GlassPointOf(i, 256, 6);
    flat = std::max(flat, static_cast<double>(p.across));
    corner = std::max(corner, static_cast<double>(std::hypot(p.across, p.up)));
  }
  CHECK(flat <= std::cos(3.14159265 / 6) + 1e-3);
  CHECK(corner > 0.93 && corner <= 1.0);
}

// What is in focus stays in its place from every point of the glass, to a fifth of a pixel of 1080.
void WhatIsInFocusStays() {
  struct Case { float fov, focus; bool askew; };
  for (const auto [fov, away, is_askew] : {Case{50.0f, 2.0f, true}, Case{15.0f, 2.0f, true}, Case{8.0f, 30.0f, false}}) {
    const Glass glass{0.03f, away};
    const LensView view{Somewhere(), fov};
    const double tall = std::tan(fov * 0.00872664625997);
    bool askew = false;
    for (int i = 0; i < 64; ++i) {
      const GlassLook look = LookThroughGlass(view, view, glass, GlassPointOf(i, 64), kAspect, 1080);
      askew = askew || look.askew;
      for (const double u : {-0.98, -0.5, 0.0, 0.6, 0.98}) {
        for (const double v : {-0.98, 0.0, 0.7}) {
          const Place p = From(view.pose, u * tall * kAspect * away, v * tall * away, away);
          double x = 0, y = 0, at_x = 0, at_y = 0;
          Pixel(view.pose, fov, p, &x, &y);
          Straight(look, fov, p, &at_x, &at_y);
          CHECK_NEAR(at_x, x, look.askew ? 0.01 : 0.35);
          CHECK_NEAR(at_y, y, look.askew ? 0.01 : 0.35);
          // And the frame has it: drawn wide enough for its edges.
          Pixel(look.pose, look.fov, p, &x, &y);
          CHECK(std::fabs(x) <= 960.5 && std::fabs(y) <= 540.5);
        }
      }
    }
    CHECK(askew == is_askew);   // far away through a long lens there is nothing to put straight
  }
}

// Nearer and farther places move by the disc the editor's blur has for them, and no light behind the focus by more than
// the largest disc allowed.
void TheRestMovesByItsDisc() {
  const LensView shot{Somewhere(), 28.0f};
  const float focus = 4.0f;
  for (const float most : {500.0f, 9.0f}) {
    const BokehLens lens = BokehOf(most, 1.0f, focus, shot, shot, kAspect);
    const Glass glass = GlassOf(lens, shot.fov, focus);
    CHECK(glass.radius > 0 && glass.focus == focus);
    for (const double ahead : {1.5, 3.0, 8.0, 5000.0}) {
      const Place p = From(shot.pose, 0, 0, ahead);
      double farthest = 0;
      for (int i = 0; i < 256; ++i) {
        const GlassLook look = LookThroughGlass(shot, shot, glass, GlassPointOf(i, 256), kAspect, 1080);
        double x = 0, y = 0;
        Straight(look, shot.fov, p, &x, &y);
        farthest = std::max(farthest, std::hypot(x, y));
      }
      const double disc = lens.scale * std::fabs(1.0 / ahead - 1.0 / focus);
      if (most > 100) CHECK_NEAR(farthest, disc, disc * 0.01 + 0.02);
      if (most < 100 && ahead > focus) CHECK(farthest <= most * 1.01);
      if (most < 100 && ahead > 1000) CHECK_NEAR(farthest, most, 0.1);
    }
  }
  CHECK(GlassOf(BokehLens{}, 50.0f, 3.0f).radius == 0);
  const GlassLook none = LookThroughGlass(shot, shot, Glass{}, GlassPointOf(3, 64), kAspect, 1080);
  CHECK(none.pose.yaw == shot.pose.yaw && none.pose.position[0] == shot.pose.position[0] && !none.askew);
}

// The parts of a large still see the same plane in focus as the whole: a place in it is where the part alone has it.
void PartsFocusAsTheWhole() {
  const LensView shot{Somewhere(), 40.0f};
  const Glass glass{0.03f, 3.0f};
  for (const StillPart& part : PlanStillParts(shot.pose, shot.fov, kAspect, 2, 0.06f)) {
    const LensView view{part.pose, part.fov};
    for (int i = 0; i < 32; ++i) {
      const GlassLook look = LookThroughGlass(shot, view, glass, GlassPointOf(i, 32), kAspect, 1440);
      for (const double u : {-0.9, 0.1, 0.9}) {
        for (const double v : {-0.9, 0.9}) {
          const double tall = std::tan(part.fov * 0.00872664625997);
          // The way through that place of the part, to the shot's plane in focus.
          const Place way = From(part.pose, u * tall * kAspect, v * tall, 1.0);
          float m[16];
          WriteFlyMatrix(shot.pose, m);
          const double d[3] = {way.x - shot.pose.position[0], way.y - shot.pose.position[1], way.z - shot.pose.position[2]};
          const double k = 3.0 / -(d[0] * m[8] + d[1] * m[9] + d[2] * m[10]);
          const Place p{shot.pose.position[0] + d[0] * k, shot.pose.position[1] + d[1] * k, shot.pose.position[2] + d[2] * k};
          double x = 0, y = 0;
          Straight(look, part.fov, p, &x, &y);
          CHECK_NEAR(x, u * 960.0, look.askew ? 0.02 : 0.35);
          CHECK_NEAR(y, v * 540.0, look.askew ? 0.02 : 0.35);
        }
      }
    }
  }
}

// A frame put straight is the picture wanted: a pattern on the plane in focus, drawn from a point of the glass.
void AFrameIsPutStraight() {
  const uint32_t w = 640, h = 360;
  const LensView shot{Somewhere(), 60.0f};
  const Glass glass{0.05f, 1.2f};
  const GlassLook look = LookThroughGlass(shot, shot, glass, {0.7f, -0.6f}, kAspect, h);
  CHECK(look.askew);
  const auto drawn = [&](const FlyPose& pose, float fov, std::vector<uint16_t>* out) {
    out->resize(static_cast<size_t>(w) * h * 3);
    const double tall = std::tan(fov * 0.00872664625997);
    float m[16], s[16];
    WriteFlyMatrix(pose, m);
    WriteFlyMatrix(shot.pose, s);
    for (uint32_t y = 0; y < h; ++y) {
      for (uint32_t x = 0; x < w; ++x) {
        const double r = (2.0 * (x + 0.5) / w - 1.0) * tall * kAspect, u = (1.0 - 2.0 * (y + 0.5) / h) * tall;
        double d[3], from[3];
        for (int i = 0; i < 3; ++i) {
          d[i] = m[i] * r + m[4 + i] * u - m[8 + i];
          from[i] = static_cast<double>(pose.position[i]) - shot.pose.position[i];
        }
        const auto on = [&](const double* v, int row) { return v[0] * s[row * 4] + v[1] * s[row * 4 + 1] + v[2] * s[row * 4 + 2]; };
        const double k = (1.2 + on(from, 2)) / -on(d, 2);
        const double right = on(from, 0) + on(d, 0) * k, up = on(from, 1) + on(d, 1) * k;
        const double light = 0.5 + 0.25 * std::sin(right * 25.0) + 0.2 * std::cos(up * 21.0);
        for (int c = 0; c < 3; ++c) (*out)[(static_cast<size_t>(y) * w + x) * 3 + c] = static_cast<uint16_t>(light * 60000.0 + c);
      }
    }
  };
  std::vector<uint16_t> wanted, frame, put;
  drawn(shot.pose, shot.fov, &wanted);
  drawn(look.pose, look.fov, &frame);
  PutStraight(look, shot.fov, frame.data(), w, h, &put);
  CHECK(put.size() == wanted.size());
  int before = 0, after = 0;
  for (size_t i = 0; i < wanted.size(); ++i) {
    before = std::max(before, std::abs(static_cast<int>(frame[i]) - wanted[i]));
    after = std::max(after, std::abs(static_cast<int>(put[i]) - wanted[i]));
  }
  CHECK(before > 1500);
  CHECK(after < 120);
}

void ABrightPlaceCountsForMore() {
  LinearMean plain, shining;
  const std::vector<uint16_t> dark(3 * 64, 6000), white(3 * 64, 65535);
  for (int i = 0; i < 8; ++i) {
    const std::vector<uint16_t>& one = i == 0 ? white : dark;
    CHECK(plain.Add(one.data(), 8, 8));
    CHECK(shining.AddShining(one.data(), 8, 8, 0.35f));
  }
  std::vector<uint16_t> a, b;
  CHECK(plain.Mean(&a) && shining.Mean(&b));
  CHECK(b[0] > a[0] + 3000 && b[0] < 65535);
  // The same picture again and again stays as it is, white and dark.
  for (const std::vector<uint16_t>& one : {dark, white}) {
    shining.Clear();
    for (int i = 0; i < 5; ++i) CHECK(shining.AddShining(one.data(), 8, 8, 1.0f));
    CHECK(shining.Mean(&b));
    CHECK_NEAR(b[10], one[10], 3);
  }
  CHECK(!shining.AddShining(dark.data(), 4, 4, 1.0f));
}

// A camera on someone's face: the plan has it here, the face is there, and the point of the glass goes along.
void APointGoesWithItsView() {
  LensView plan;
  plan.pose.position[0] = 10;
  plan.pose.position[1] = 2;
  plan.pose.position[2] = -30;
  plan.pose.yaw = 0.4f;
  plan.pose.pitch = -0.2f;
  plan.pose.roll = 0.1f;
  plan.fov = 25;
  LensView bone = plan;
  bone.pose.position[0] = 14.5f;
  bone.pose.position[2] = -28;
  bone.pose.yaw = -2.1f;
  bone.pose.pitch = 0.3f;
  Glass glass;
  glass.radius = 0.02f;
  glass.focus = 2;
  for (const int index : {0, 7, 40, 63}) {
    const GlassPoint point = GlassPointOf(index, 64);
    const GlassLook planned = LookThroughGlass(plan, plan, glass, point, 16.0f / 9, 1080);
    const GlassLook wanted = LookThroughGlass(bone, bone, glass, point, 16.0f / 9, 1080);
    const FlyPose carried = CarriedTo(planned.pose, plan.pose, bone.pose);
    for (int i = 0; i < 3; ++i) CHECK_NEAR(carried.position[i], wanted.pose.position[i], 1e-4);
    CHECK_NEAR(carried.yaw, wanted.pose.yaw, 1e-4);
    CHECK_NEAR(carried.pitch, wanted.pose.pitch, 1e-4);
    CHECK_NEAR(carried.roll, wanted.pose.roll, 1e-4);
    CHECK_NEAR(planned.fov, wanted.fov, 1e-4);
    for (int i = 0; i < 9; ++i) CHECK_NEAR(planned.back[i], wanted.back[i], 1e-4);
  }
}

void TheChoiceIsRead() {
  int frames = 7;
  CHECK(ParseGlassFrames("off", &frames) && frames == 0);
  CHECK(ParseGlassFrames("64", &frames) && frames == 64);
  CHECK(!ParseGlassFrames("16", &frames) && !ParseGlassFrames("300", &frames) && !ParseGlassFrames("", &frames) && !ParseGlassFrames("64x", &frames));
  CHECK(frames == 64);
  CHECK_NEAR(GlassGap(64), 0.1625, 1e-4);
  CHECK(GlassGap(1) == 1.0f);
}

}  // namespace

int main() {
  ThePointsShareTheGlassEvenly();
  WhatIsInFocusStays();
  TheRestMovesByItsDisc();
  PartsFocusAsTheWhole();
  AFrameIsPutStraight();
  ABrightPlaceCountsForMore();
  APointGoesWithItsView();
  TheChoiceIsRead();
  return test::Finish("real_lens_tests");
}
