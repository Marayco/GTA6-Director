#include "core/light_lamp.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <utility>

#include "core/fly_camera.h"
#include "core/light_preset.h"
#include "core/studio_light.h"

namespace gta6d {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kNear = 0.08f;    // metres in front of the camera a line or a plate is cut at
constexpr float kBeside = 4.0f;   // half pictures from the middle it is cut at, so that no place is thousands of pictures away
constexpr float kBackEdge = 0.32f;
constexpr float kCircleMost = 1.5f;   // metres, the radius of the largest circle

using Point = std::array<float, 3>;

float Dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Point Cross(const Point& a, const Point& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

// The camera's own terms: x and y in half pictures at a metre's depth, z how far in front of it.
struct Eye {
  CameraView view;
  float aspect = 1, tall = 1;
  float right[3], up[3], ahead[3];

  Eye(const CameraView& of, float wide) : view(of), aspect(wide > 0 ? wide : 1) {
    FlyPose pose;
    pose.yaw = of.yaw;
    pose.pitch = of.pitch;
    pose.roll = of.roll;
    float m[16];
    WriteFlyMatrix(pose, m);
    for (int i = 0; i < 3; ++i) {
      right[i] = m[i];
      up[i] = m[4 + i];
      ahead[i] = -m[8 + i];
    }
    tall = std::tan((of.fov > 1.0f && of.fov < 179.0f ? of.fov : 55.0f) * kPi / 360.0f);
  }
  Point In(const Point& world) const {
    const float to[3] = {world[0] - view.position[0], world[1] - view.position[1], world[2] - view.position[2]};
    return {Dot(to, right) / (tall * aspect), Dot(to, up) / tall, Dot(to, ahead)};
  }
  void Show(const Point& in, std::vector<float>* uv) const {
    float u = 0.5f + 0.5f * in[0] / in[2], v = 0.5f - 0.5f * in[1] / in[2];
    BendInPicture(view, aspect, &u, &v);
    uv->push_back(u);
    uv->push_back(v);
  }
  float Metre(float depth) const { return 1.0f / (2.0f * tall * std::max(depth, kNear)); }
};

// How far inside each of the five planes a place is.
float Inside(const Point& p, int plane) {
  switch (plane) {
    case 0: return p[2] - kNear;
    case 1: return kBeside * p[2] - p[0];
    case 2: return kBeside * p[2] + p[0];
    case 3: return kBeside * p[2] - p[1];
    default: return kBeside * p[2] + p[1];
  }
}
Point Between(const Point& a, const Point& b, float t) {
  return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

std::vector<Point> Cut(std::vector<Point> shape) {
  for (int plane = 0; plane < 5 && shape.size() > 2; ++plane) {
    std::vector<Point> kept;
    for (size_t i = 0; i < shape.size(); ++i) {
      const Point &a = shape[i], &b = shape[(i + 1) % shape.size()];
      const float in_a = Inside(a, plane), in_b = Inside(b, plane);
      if (in_a >= 0) kept.push_back(a);
      if ((in_a >= 0) != (in_b >= 0)) kept.push_back(Between(a, b, in_a / (in_a - in_b)));
    }
    shape = std::move(kept);
  }
  return shape.size() > 2 ? shape : std::vector<Point>();
}
bool Cut(Point* a, Point* b) {
  for (int plane = 0; plane < 5; ++plane) {
    const float in_a = Inside(*a, plane), in_b = Inside(*b, plane);
    if (in_a < 0 && in_b < 0) return false;
    if (in_a < 0) *a = Between(*a, *b, in_a / (in_a - in_b));
    else if (in_b < 0) *b = Between(*a, *b, in_a / (in_a - in_b));
  }
  return true;
}

class Drawing {
 public:
  Drawing(const Eye& eye, LampPicture* out) : eye_(eye), out_(out) {}

  void Plate(const std::vector<Point>& world, float alpha) {
    std::vector<Point> shape;
    for (const Point& p : world) shape.push_back(eye_.In(p));
    shape = Cut(std::move(shape));
    if (shape.empty() || alpha <= 0) return;
    LampPlate plate;
    plate.alpha = alpha;
    for (const Point& p : shape) eye_.Show(p, &plate.uv);
    float area = 0;
    const size_t n = plate.uv.size() / 2;
    for (size_t i = 0; i < n; ++i) {
      const size_t j = (i + 1) % n;
      area += plate.uv[2 * i] * plate.uv[2 * j + 1] - plate.uv[2 * j] * plate.uv[2 * i + 1];
    }
    if (area < 0) {
      for (size_t i = 0; i < n / 2; ++i) {
        std::swap(plate.uv[2 * i], plate.uv[2 * (n - 1 - i)]);
        std::swap(plate.uv[2 * i + 1], plate.uv[2 * (n - 1 - i) + 1]);
      }
    }
    if (std::abs(area) > 1e-8f) out_->plates.push_back(std::move(plate));
  }

  // A line through the points, in as many pieces as the camera's surroundings leave of it.
  void Line(const std::vector<Point>& world, bool closed, float alpha) {
    if (alpha <= 0 || world.size() < 2) return;
    std::vector<Point> in;
    for (const Point& p : world) in.push_back(eye_.In(p));
    const size_t pieces = closed ? in.size() : in.size() - 1;
    std::vector<LampLine> runs;
    float depth = 0;
    int counted = 0;
    const auto finish = [&]() {
      if (!runs.empty() && counted > 0) runs.back().metre = eye_.Metre(depth / static_cast<float>(counted));
      depth = 0;
      counted = 0;
    };
    bool open = false;
    bool whole = closed;
    for (size_t i = 0; i < pieces; ++i) {
      Point a = in[i], b = in[(i + 1) % in.size()];
      const Point was_a = a, was_b = b;
      if (!Cut(&a, &b)) {
        open = whole = false;
        continue;
      }
      if (!open || a != was_a) {
        finish();
        runs.push_back({});
        runs.back().alpha = alpha;
        eye_.Show(a, &runs.back().uv);
      }
      whole = whole && a == was_a && b == was_b;
      open = b == was_b;
      if (!(whole && i + 1 == pieces)) eye_.Show(b, &runs.back().uv);
      depth += (a[2] + b[2]) * 0.5f;
      ++counted;
    }
    finish();
    if (whole && runs.size() == 1) runs[0].closed = true;
    for (LampLine& run : runs) out_->lines.push_back(std::move(run));
  }

  void Dots(const std::vector<Point>& world, float alpha) {
    LampLine dots;
    dots.dots = true;
    dots.alpha = alpha;
    float depth = 0;
    for (const Point& p : world) {
      const Point in = eye_.In(p);
      bool inside = true;
      for (int plane = 0; plane < 5; ++plane) inside = inside && Inside(in, plane) >= 0;
      if (!inside) continue;
      eye_.Show(in, &dots.uv);
      depth += in[2];
    }
    if (dots.uv.empty()) return;
    dots.metre = eye_.Metre(depth / static_cast<float>(dots.uv.size() / 2));
    out_->lines.push_back(std::move(dots));
  }

  // A solid's faces, their corners the same way round seen from outside. Edges of a face that is turned to the camera are
  // bright, those behind it faint.
  void Solid(const std::vector<Point>& corners, const std::vector<std::vector<int>>& faces, float alpha) {
    std::map<std::pair<int, int>, bool> edges;
    for (const std::vector<int>& face : faces) {
      std::vector<Point> shape;
      for (const int at : face) shape.push_back(corners[static_cast<size_t>(at)]);
      const Point ab{shape[1][0] - shape[0][0], shape[1][1] - shape[0][1], shape[1][2] - shape[0][2]};
      const Point ac{shape[2][0] - shape[0][0], shape[2][1] - shape[0][1], shape[2][2] - shape[0][2]};
      const Point out = Cross(ab, ac);
      const float to[3] = {eye_.view.position[0] - shape[0][0], eye_.view.position[1] - shape[0][1], eye_.view.position[2] - shape[0][2]};
      const bool faces_us = Dot(out.data(), to) > 0;
      if (faces_us) Plate(shape, alpha);
      for (size_t i = 0; i < face.size(); ++i) {
        const int a = face[i], b = face[(i + 1) % face.size()];
        bool& bright = edges[{std::min(a, b), std::max(a, b)}];
        bright = bright || faces_us;
      }
    }
    for (const auto& [edge, bright] : edges) {
      Line({corners[static_cast<size_t>(edge.first)], corners[static_cast<size_t>(edge.second)]}, false, bright ? alpha : alpha * kBackEdge);
    }
  }

 private:
  const Eye& eye_;
  LampPicture* out_;
};

// Places in the lamp's own terms: to its right, up, and the way it shines.
struct Terms {
  Point origin, right, up, ahead;
  Point At(float x, float y, float z) const {
    Point out;
    for (size_t i = 0; i < 3; ++i) out[i] = origin[i] + right[i] * x + up[i] * y + ahead[i] * z;
    return out;
  }
  std::vector<Point> Circle(float radius, float z, int count) const {
    std::vector<Point> out;
    for (int i = 0; i < count; ++i) {
      const float angle = 2 * kPi * static_cast<float>(i) / static_cast<float>(count);
      out.push_back(At(std::cos(angle) * radius, std::sin(angle) * radius, z));
    }
    return out;
  }
};

// A box between two rectangles, given by half of their sides.
void Box(Drawing* to, const Terms& at, float back_x, float back_y, float back, float front_x, float front_y, float front, float alpha) {
  const std::vector<Point> corners = {
      at.At(-back_x, -back_y, back),    at.At(back_x, -back_y, back),    at.At(back_x, back_y, back),    at.At(-back_x, back_y, back),
      at.At(-front_x, -front_y, front), at.At(front_x, -front_y, front), at.At(front_x, front_y, front), at.At(-front_x, front_y, front)};
  // right x up is against the way it shines, so these go round the other way than their numbers read.
  to->Solid(corners, {{0, 1, 2, 3}, {4, 7, 6, 5}, {0, 4, 5, 1}, {1, 5, 6, 2}, {2, 6, 7, 3}, {3, 7, 4, 0}}, alpha);
}

void Flaps(Drawing* to, const Terms& at, float size, float alpha) {
  Box(to, at, 0.40f * size, 0.40f * size, -0.72f * size, 0.5f * size, 0.5f * size, 0, alpha);
  // Each flap hangs a little off its edge of the front and leans outwards, its far corners cut.
  constexpr float kLean = 0.72f;
  static constexpr float kFlap[][2] = {{-0.40f, 0}, {0.40f, 0}, {0.47f, 0.30f}, {0.32f, 0.66f}, {-0.32f, 0.66f}, {-0.47f, 0.30f}};
  for (int side = 0; side < 4; ++side) {
    const float turn = kPi * 0.5f * static_cast<float>(side);
    const float c = std::cos(turn), s = std::sin(turn);
    std::vector<Point> flap;
    for (const auto& corner : kFlap) {
      const float along = corner[0] * size, out = (0.56f + corner[1] * std::sin(kLean)) * size;
      flap.push_back(at.At(along * c - out * s, along * s + out * c, (0.08f + corner[1] * std::cos(kLean)) * size));
    }
    to->Plate(flap, alpha);
    to->Line(flap, true, alpha);
  }
}

void Ring(Drawing* to, const Terms& at, float size, float alpha) {
  constexpr int kSides = 32;
  const float outer = 0.78f * size, inner = 0.50f * size, back = -0.16f * size;
  const std::vector<Point> front_out = at.Circle(outer, 0, kSides), front_in = at.Circle(inner, 0, kSides),
                           back_out = at.Circle(outer, back, kSides), back_in = at.Circle(inner, back, kSides);
  for (size_t i = 0; i < kSides; ++i) {
    const size_t j = (i + 1) % kSides;
    to->Plate({front_out[i], front_out[j], front_in[j], front_in[i]}, alpha);
    to->Plate({front_out[i], front_out[j], back_out[j], back_out[i]}, alpha * 0.6f);
  }
  to->Line(front_out, true, alpha);
  to->Line(front_in, true, alpha);
  to->Line(back_out, true, alpha * 0.7f);
  to->Line(back_in, true, alpha * kBackEdge);
}

void Sheet(Drawing* to, const Terms& at, float width, float height, bool box, float alpha) {
  const float x = width * 0.5f, y = height * 0.5f, least = std::min(x, y);
  if (box) {   // a softbox: the sheet and the cloth behind it
    const float back = 0.35f * least;
    Box(to, at, back, back, -0.9f * least, x, y, 0, alpha);
    return;
  }
  // A reflector: a sheet with its corners cut, and the cross that holds it.
  const float cut = 0.28f * least;
  const std::vector<Point> sheet = {at.At(-x + cut, -y, 0), at.At(x - cut, -y, 0), at.At(x, -y + cut, 0), at.At(x, y - cut, 0),
                                    at.At(x - cut, y, 0),   at.At(-x + cut, y, 0), at.At(-x, y - cut, 0), at.At(-x, -y + cut, 0)};
  to->Plate(sheet, alpha);
  to->Line(sheet, true, alpha);
  to->Line({at.At(-x + cut * 0.5f, -y + cut * 0.5f, 0), at.At(x - cut * 0.5f, y - cut * 0.5f, 0)}, false, alpha * kBackEdge);
  to->Line({at.At(-x + cut * 0.5f, y - cut * 0.5f, 0), at.At(x - cut * 0.5f, -y + cut * 0.5f, 0)}, false, alpha * kBackEdge);
}

void Bulb(Drawing* to, const Terms& at, float size, float alpha) {
  // Twenty triangles.
  const float a = 0.28f * size, b = a * 1.618034f;
  const std::vector<Point> corners = {at.At(-a, b, 0),  at.At(a, b, 0),  at.At(-a, -b, 0), at.At(a, -b, 0),
                                      at.At(0, -a, b),  at.At(0, a, b),  at.At(0, -a, -b), at.At(0, a, -b),
                                      at.At(b, 0, -a),  at.At(b, 0, a),  at.At(-b, 0, -a), at.At(-b, 0, a)};
  std::vector<std::vector<int>> faces = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4},
                                         {11, 10, 2}, {10, 7, 6}, {7, 1, 8}, {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8},
                                         {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
  for (std::vector<int>& face : faces) std::swap(face[1], face[2]);   // the lamp's terms are left-handed
  to->Solid(corners, faces, alpha);
}

}  // namespace

LampPicture LampInPicture(const CameraView& view, float aspect, const Item& light, const LightAim& aim, double time) {
  LampPicture out;
  const Eye eye(view, aspect);
  const StudioLight as = StudioLightOf(light, aim, time);
  Terms at;
  for (size_t i = 0; i < 3; ++i) {
    at.origin[i] = as.position[i];
    at.right[i] = as.across[i];
    at.ahead[i] = as.forward[i];
  }
  at.up = Cross(at.right, at.ahead);
  Drawing to(eye, &out);

  const float away[3] = {at.origin[0] - view.position[0], at.origin[1] - view.position[1], at.origin[2] - view.position[2]};
  const float distance = std::sqrt(Dot(away, away));
  const float body = std::clamp((distance - kLampGone) / (kLampFades - kLampGone), 0.0f, 1.0f);
  const float size = std::max(kLampMetres, kLampLeast * 2.0f * eye.tall * distance);

  const bool sheet = HasSheet(light);
  const bool ring = light.light_preset == LightPreset::Ring;
  const bool points = HasDirection(light);
  if (sheet) Sheet(&to, at, as.width, as.height, light.light_preset != LightPreset::Reflector, body);
  else if (!points) Bulb(&to, at, size, body);
  else if (ring) Ring(&to, at, size, body);
  else Flaps(&to, at, size, body);
  if (!points) return out;

  // A wide cone is cut off nearer: its circle would be all round the picture.
  const float larger = std::max(1.0f, size / kLampMetres);
  const float far_out = std::min({kBeamDrawn * larger, std::max(as.reach, 1.0f),
                                  kCircleMost * larger / std::tan(std::clamp(as.outer * 0.5f, 0.01f, 1.45f))});
  // The way it shines, in short pieces: a bent picture bends it.
  std::vector<Point> line;
  const float front = sheet ? 0 : 0.12f * size;
  const float end = sheet ? std::max(0.6f * std::max(as.width, as.height), 0.5f) : far_out;
  for (int i = 0; i <= 8; ++i) line.push_back(at.At(0, 0, front + (end - front) * static_cast<float>(i) / 8.0f));
  to.Line(line, false, std::max(body, 0.0f));
  if (!HasBeam(light)) return out;

  const auto radius = [&](float whole) { return far_out * std::tan(std::min(whole * 0.5f, 1.45f)); };
  const float outer = radius(as.outer), inner = radius(as.inner);
  to.Line(at.Circle(outer, far_out, 96), true, 1);
  const float mouth = (ring ? 0.78f : 0.5f) * size;
  for (int i = 0; i < 4; ++i) {
    // From the lamp's own rim, where the cone is as wide as that, or from its middle where the beam is narrower.
    const float angle = kPi * (0.25f + 0.5f * static_cast<float>(i));
    const float c = std::cos(angle), s = std::sin(angle);
    const float start = std::min(mouth * far_out / std::max(outer, 0.01f), far_out * 0.45f);
    std::vector<Point> edge;
    for (int k = 0; k <= 6; ++k) {
      const float z = start + (far_out - start) * static_cast<float>(k) / 6.0f;
      edge.push_back(at.At(c * outer * z / far_out, s * outer * z / far_out, z));
    }
    to.Line(edge, false, 0.75f);
  }
  // Dots as far from each other as the circle's size asks for.
  if (inner < outer * 0.985f) to.Dots(at.Circle(inner, far_out, std::clamp(static_cast<int>(inner * 2 * kPi / 0.055f), 14, 72)), 1);
  return out;
}

}  // namespace gta6d
