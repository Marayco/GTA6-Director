#include "core/ground_marks.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/cast.h"
#include "core/fly_camera.h"

namespace gta6d {
namespace {

constexpr float kPi = 3.14159265f;

float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
float Smooth(float a, float b, float x) {
  const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}

// How far in from its line everything of a mark ends: at its corners' middles, where the ways in meet.
float ReachIn(const GroundMark& mark) { return std::min({mark.corner, mark.half[0], mark.half[1]}); }

// The glow at `d` metres outside the line.
float GlowAt(const MarkLook& look, float d) {
  if (d >= 0) return std::exp(-d / look.outside_metres) * look.outside;
  const float end = std::exp(-look.reach / look.inside_metres);
  return std::max(0.0f, std::exp(d / look.inside_metres) - end) / std::max(1e-3f, 1 - end) * look.inside;
}
float ReachOut(const MarkLook& look) { return std::max(look.shade > 0 ? look.shade_metres : 0.0f, look.outside > 0 ? 4 * look.outside_metres : 0.0f); }

// How strong the line is at a place on it: its corners, or all of it.
float Sides(const GroundMark& mark, const MarkLook& look, float x, float y) {
  if (look.sides >= 1) return 1;
  const float a = std::fabs(x) / mark.half[0], b = std::fabs(y) / mark.half[1];
  return look.sides + (1 - look.sides) * Smooth(0.36f, 0.62f, a) * Smooth(0.66f, 0.79f, b);
}

uint32_t Colour(const float rgb[3], float alpha) {
  const auto byte = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f); };
  return byte(rgb[0]) | byte(rgb[1]) << 8 | byte(rgb[2]) << 16 | byte(alpha) << 24;
}

// The ground a mark lies on, in its own axes: x to its right, y ahead. How far to the right of the camera, above it and
// ahead of it a place of it is grows evenly with both, but for the bend.
struct Plane {
  Plane(const MarkCamera& seen, const GroundMark& mark) : camera(seen) {
    const float s = std::sin(mark.heading), c = std::cos(mark.heading);
    const float to_right[3] = {c, mark.slope[0], -s}, to_front[3] = {-s, mark.slope[1], -c};
    float middle[3];
    camera.Relative(mark.middle, middle);
    const float* axes[3] = {camera.right, camera.up, camera.ahead};
    for (int i = 0; i < 3; ++i) {
      from[i] = Dot(middle, axes[i]);
      along[i][0] = Dot(to_right, axes[i]);
      along[i][1] = Dot(to_front, axes[i]);
      rise[i] = axes[i][1];
    }
    std::copy(mark.bend, mark.bend + 2, bend);
  }
  float Axis(int i, float x, float y) const { return from[i] + along[i][0] * x + along[i][1] * y + rise[i] * (bend[0] * x * x + bend[1] * y * y); }
  float Depth(float x, float y) const { return Axis(2, x, y); }
  void Pixel(float x, float y, float depth, float* px, float* py) const { camera.Pixel(Axis(0, x, y), Axis(1, x, y), depth, px, py); }
  const MarkCamera& camera;
  float from[3], along[3][2], rise[3], bend[2];
};

struct Corner {
  float x, y, depth;   // on the ground, and before the camera
  float alpha;
};

struct Mesher {
  const Plane& plane;
  MarkMesh* mesh;

  void Add(const Corner& corner, const float rgb[3]) {
    MarkVertex vertex;
    plane.Pixel(corner.x, corner.y, corner.depth, &vertex.x, &vertex.y);
    vertex.rgba = Colour(rgb, corner.alpha);
    mesh->vertices.push_back(vertex);
  }
  // What of a triangle is in front of the camera.
  void Triangle(const Corner& a, const Corner& b, const Corner& c, const float rgb[3]) {
    const Corner* in[3] = {&a, &b, &c};
    Corner out[4];
    int count = 0;
    for (int i = 0; i < 3; ++i) {
      const Corner &p = *in[i], &q = *in[(i + 1) % 3];
      if (p.depth >= kMarkNearest) out[count++] = p;
      if ((p.depth >= kMarkNearest) == (q.depth >= kMarkNearest)) continue;
      const float t = (kMarkNearest - p.depth) / (q.depth - p.depth);
      out[count++] = {p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, kMarkNearest, p.alpha + (q.alpha - p.alpha) * t};
    }
    if (count < 3) return;
    const uint32_t first = static_cast<uint32_t>(mesh->vertices.size());
    for (int i = 0; i < count; ++i) Add(out[i], rgb);
    for (int i = 2; i < count; ++i) mesh->indices.insert(mesh->indices.end(), {first, first + static_cast<uint32_t>(i) - 1, first + static_cast<uint32_t>(i)});
  }
};

// How many pixels of the picture a metre outwards (nx, ny) takes at a place of the plane, across the line there.
float PixelsAcross(const Plane& plane, float x, float y, float nx, float ny) {
  constexpr float kStep = 0.02f;
  constexpr float kFlat = 0.04f;   // seen so flat that out goes along the line, it ends nowhere
  const auto at = [&](float ax, float ay, float* px, float* py) { plane.Pixel(ax, ay, std::max(kMarkNearest, plane.Depth(ax, ay)), px, py); };
  float x0, y0, x1, y1, x2, y2;
  at(x, y, &x0, &y0);
  at(x + nx * kStep, y + ny * kStep, &x1, &y1);
  at(x - ny * kStep, y + nx * kStep, &x2, &y2);
  const float ax = x1 - x0, ay = y1 - y0, bx = x2 - x0, by = y2 - y0;
  const float out = std::sqrt(ax * ax + ay * ay), along = std::sqrt(bx * bx + by * by);
  const float across = along > 1e-5f ? std::fabs(ax * by - ay * bx) / along : out;
  return std::max({across, out * kFlat, 1e-3f}) / kStep;
}

// A mark across its line, from its middle outwards, in two layers: the shade on the ground and the colour over it. Each is
// of one colour, or its edges, which fade between two vertices, would be darker than they are.
struct Step {
  float metres;     // outside the line, on the ground
  float side;       // -1 and 1: at the line's edges, `soft` pixels further out; the metres are none then
  float soft;
  float strength;
};
struct Profile {
  static constexpr int kMost = 21;
  Step steps[kMost];
  int count = 0, shade = 0;   // the first `shade` of them are the shade's
  void Add(float metres, float side, float soft, float strength) { steps[count++] = {metres, side, soft, strength}; }
};
Profile ProfileOf(const MarkLook& look, float fade) {
  Profile profile;
  if (look.shade > 0) {
    const float in = std::min(look.shade_metres, look.reach);
    for (const float share : {-1.0f, -0.6f, -0.3f, 0.0f, 0.3f, 0.6f, 1.0f}) {
      profile.Add(share * (share < 0 ? in : look.shade_metres), 0, 0, (1 - Smooth(0, 1, std::fabs(share))) * look.shade * fade);
    }
    profile.shade = profile.count;
  }
  const auto glow = [&](float share, float reach) { profile.Add(share * reach, 0, 0, std::fabs(share) == 1 ? 0 : GlowAt(look, share * reach) * fade); };
  if (look.inside > 0) {
    for (const float share : {-1.0f, -0.62f, -0.36f, -0.18f, -0.07f}) glow(share, look.reach);
  }
  const float inner = look.inside * fade, outer = look.outside * fade, line = look.line * fade;
  profile.Add(0, -1, -0.5f, inner);
  profile.Add(0, -1, 0.5f, std::max(line, inner));
  profile.Add(0, 1, -0.5f, std::max(line, outer));
  profile.Add(0, 1, 0.5f, outer);
  if (look.outside > 0) {
    for (const float share : {0.06f, 0.16f, 0.33f, 0.6f, 1.0f}) glow(share, 4 * look.outside_metres);
  }
  return profile;
}
// How far outside the line a step is where a metre takes so many pixels.
float PlaceOf(const Step& step, const MarkLook& look, float pixels) {
  const float half = std::clamp(look.line_metres * pixels, look.line_least, look.line_most);
  if (step.side < 0) return -std::max(0.0f, half - step.soft) / pixels;
  if (step.side > 0) return std::max(0.0f, half + step.soft) / pixels;
  return step.metres;
}

struct OnLine {
  float x, y, nx, ny;   // a place on the line, and the way out from there
};

// Places along a mark's line, near enough to each other for its picture.
void Outline(const GroundMark& mark, float pixels, std::vector<OnLine>* out) {
  const float round = std::min(mark.corner, std::min(mark.half[0], mark.half[1]));
  const float inner[2] = {mark.half[0] - round, mark.half[1] - round};
  // `pixels`: what a metre takes at the most. An arc's piece stays within a quarter of a pixel of it.
  const float bend = std::acos(std::clamp(1 - 0.25f / std::max(0.5f, round * pixels), 0.0f, 0.9999f));
  const int arc = std::clamp(static_cast<int>(std::ceil(kPi / 4 / std::max(bend, 0.01f))), 4, 24);
  static constexpr float kWay[4][2] = {{1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
  // Between two corners, where the strength of the line changes (Sides).
  static constexpr float kAcross[] = {-0.62f, -0.53f, -0.45f, -0.36f, 0, 0.36f, 0.45f, 0.53f, 0.62f};
  static constexpr float kAlong[] = {-0.79f, -0.75f, -0.70f, -0.66f, -0.33f, 0, 0.33f, 0.66f, 0.70f, 0.75f, 0.79f};
  for (int k = 0; k < 4; ++k) {
    const float cx = kWay[k][0] * inner[0], cy = kWay[k][1] * inner[1];
    for (int i = 0; i <= arc; ++i) {
      const float angle = (static_cast<float>(k) + static_cast<float>(i) / static_cast<float>(arc)) * kPi / 2;
      const float nx = std::cos(angle), ny = std::sin(angle);
      if (i == arc && inner[0] < 1e-4f && inner[1] < 1e-4f) break;   // a ring: the next one begins there
      out->push_back({cx + nx * round, cy + ny * round, nx, ny});
    }
    const OnLine end = out->back();
    const auto side = [&](const float* shares, int count, float half, float inner_half, bool ahead) {
      const float way = ahead ? (end.y > 0 ? -1.0f : 1.0f) : (end.x > 0 ? -1.0f : 1.0f);
      for (int i = 0; i < count; ++i) {
        const float at = way * shares[i] * half;
        if (std::fabs(at) >= inner_half * 0.999f) continue;
        out->push_back(ahead ? OnLine{end.x, at, end.nx, end.ny} : OnLine{at, end.y, end.nx, end.ny});
      }
    };
    if (k % 2 == 0) side(kAcross, 9, mark.half[0], inner[0], false);
    else side(kAlong, 11, mark.half[1], inner[1], true);
  }
}

// A small arrowhead with round corners, its foot at y = 0 and its point ahead; `grow` metres larger on every side.
constexpr int kArrowCorner = 4;
constexpr int kArrowPoints = 3 * kArrowCorner;
constexpr float kArrowShade = 0.6f;   // the ground around it is darkened as far as this share of its size
void Arrow(float size, OnLine out[kArrowPoints]) {
  const float r = size * 0.16f, w = size * 0.80f - r, h = size * 0.95f - 2 * r;
  const float middle[3][2] = {{w, r}, {0, r + h}, {-w, r}};
  const float lean = std::atan2(w, h);   // of its sides' way out, up from level
  const float from[3] = {-kPi / 2, lean, kPi - lean};
  const float to[3] = {lean, kPi - lean, kPi * 1.5f};
  for (int k = 0; k < 3; ++k) {
    for (int i = 0; i < kArrowCorner; ++i) {
      const float angle = from[k] + (to[k] - from[k]) * static_cast<float>(i) / (kArrowCorner - 1);
      out[k * kArrowCorner + i] = {middle[k][0] + std::cos(angle) * r, middle[k][1] + std::sin(angle) * r, std::cos(angle), std::sin(angle)};
    }
  }
}

}  // namespace

GroundMark RingMark(const float middle[3], float radius, float heading) {
  GroundMark mark;
  std::copy(middle, middle + 3, mark.middle);
  mark.half[0] = mark.half[1] = mark.corner = radius;
  mark.heading = heading;
  return mark;
}

GroundMark BoxMark(const float middle[3], float width, float length, float heading) {
  GroundMark mark;
  std::copy(middle, middle + 3, mark.middle);
  const float least = std::max(0.02f, std::min(width, length) * 0.5f);
  const float clear = std::clamp(least * 0.2f, 0.035f, 0.16f);
  mark.half[0] = std::max(0.02f, width * 0.5f) + clear;
  mark.half[1] = std::max(0.02f, length * 0.5f) + clear;
  mark.corner = std::min(0.42f, (least + clear) * 0.45f);
  mark.heading = heading;
  return mark;
}

MarkLook LookOfMark(const GroundMark& mark, uint32_t accent, float point) {
  MarkLook look;
  // A person's ring and a car's outline are the two it was drawn for; what is smaller or larger has it in proportion.
  const bool ring = mark.corner >= std::min(mark.half[0], mark.half[1]) * 0.999f && std::fabs(mark.half[0] - mark.half[1]) < 1e-3f;
  const float least = std::min(mark.half[0], mark.half[1]);
  const float size = ring ? std::clamp(mark.half[0] / kActorRing, 0.25f, 1.6f) : std::clamp(least / 1.1f, 0.12f, 1.0f);
  const bool picked = mark.state == MarkState::Picked, hovered = mark.state == MarkState::Hovered;
  const uint32_t rgb = mark.red ? 0xE5484D : picked ? accent : 0xFFFFFF;
  for (int i = 0; i < 3; ++i) look.rgb[i] = static_cast<float>(rgb >> (16 - 8 * i) & 255) / 255.0f;
  look.reach = ReachIn(mark);
  look.uneven = ring ? 0.03f : 0.03f + 0.02f * size;
  look.line_least = 0.8f * point;
  look.line_most = 1.5f * point;
  look.line_metres = (ring ? 0.009f : 0.016f) * std::sqrt(size);
  look.arrow_at = mark.half[1] + (ring ? 0.055f : 0.13f) * size;
  look.inside_metres = (ring ? 0.10f : 0.16f) * size;
  look.outside_metres = (ring ? 0.05f : 0.10f) * size;
  if (picked) {
    look.line = 0.95f;
    look.inside = ring ? 0.30f : 0.26f;
    look.outside = ring ? 0.22f : 0.20f;
    look.shade = ring ? 0.34f : 0.30f;
    look.shade_metres = (ring ? 0.22f : 0.55f) * size;
    look.arrow = 0.95f;
    look.arrow_size = (ring ? 0.13f : 0.24f) * size;
  } else {
    look.line_metres *= 0.8f;
    look.line_most = 1.25f * point;
    look.line = ring ? 0.60f : 0.75f;
    look.shade = ring ? 0.22f : 0.25f;
    look.shade_metres = (ring ? 0.22f : 0.20f) * size;
    look.arrow = ring ? 0.65f : 0.70f;
    look.arrow_size = (ring ? 0.11f : 0.20f) * size;
    if (mark.open) look.sides = 0;
    if (hovered) {
      look.line = look.arrow = 0.95f;
      look.line_most = 1.5f * point;
      look.sides = mark.open ? 0.45f : 1.0f;
    }
    if (mark.red) {   // to be seen though it is not picked
      look.line = look.arrow = 0.95f;
      look.sides = 1;
      look.inside = 0.16f;
      look.outside = 0.12f;
    }
    if (mark.state == MarkState::Faint) {
      look.line = mark.red ? 0.5f : 0.30f;
      look.line_most = look.line_least;
      look.arrow = look.line;
      look.sides = 1;
      look.shade *= 0.4f;
      look.inside = look.outside = 0;
    }
  }
  if (!mark.arrow) look.arrow = 0;
  return look;
}

MarkCamera::MarkCamera(const CameraView& seen, float w, float h, float shown) : view(seen), width(w), height(h) {
  aspect = shown > 0 ? shown : h > 0 ? w / h : 1.0f;
  FlyPose pose;
  pose.yaw = seen.yaw;
  pose.pitch = seen.pitch;
  pose.roll = seen.roll;
  float m[16];
  WriteFlyMatrix(pose, m);
  for (int i = 0; i < 3; ++i) {
    right[i] = m[i];
    up[i] = m[4 + i];
    ahead[i] = -m[8 + i];
  }
  const float fov = seen.fov > 1.0f && seen.fov < 179.0f ? seen.fov : 55.0f;
  tall = std::tan(fov * kPi / 360);
  wide = tall * aspect;
}

void MarkCamera::Relative(const float world[3], float out[3]) const {
  for (int i = 0; i < 3; ++i) out[i] = world[i] - view.position[i];
}

float MarkCamera::Depth(const float relative[3]) const { return Dot(relative, ahead); }

void MarkCamera::Pixel(float to_right, float above, float depth, float* x, float* y) const {
  float u = 0.5f + 0.5f * to_right / (depth * wide), v = 0.5f - 0.5f * above / (depth * tall);
  if (view.fisheye > 0.001f) BendInPicture(view, aspect, &u, &v);
  *x = u * width;
  *y = v * height;
}

bool MarkBounds(const MarkCamera& camera, const GroundMark& mark, const MarkLook& look, float out[4]) {
  const Plane plane(camera, mark);
  const float reach = std::max(ReachOut(look), look.line_metres);
  const float arrow = look.arrow_at + look.arrow_size * (look.shade > 0 ? 1 + kArrowShade : 1);
  const float ahead = look.arrow > 0 ? std::max(mark.half[1] + reach, arrow) : mark.half[1] + reach;
  const float corners[4][2] = {{-mark.half[0] - reach, -mark.half[1] - reach},
                               {mark.half[0] + reach, -mark.half[1] - reach},
                               {mark.half[0] + reach, ahead},
                               {-mark.half[0] - reach, ahead}};
  float depth[4];
  bool any = false;
  for (int i = 0; i < 4; ++i) {
    depth[i] = plane.Depth(corners[i][0], corners[i][1]);
    any = any || depth[i] > kMarkNearest;
  }
  if (!any) return false;
  float box[4] = {1e9f, 1e9f, -1e9f, -1e9f};
  // Along its sides: a bent picture's are curves, and so are those on a hump.
  const int pieces = camera.view.fisheye > 0.001f || mark.bend[0] != 0 || mark.bend[1] != 0 ? 8 : 1;
  for (int i = 0; i < 4; ++i) {
    const int next = (i + 1) % 4;
    const auto take = [&](float t, float least) {
      const float at[2] = {corners[i][0] + (corners[next][0] - corners[i][0]) * t, corners[i][1] + (corners[next][1] - corners[i][1]) * t};
      const float d = std::max(plane.Depth(at[0], at[1]), least);
      if (d < kMarkNearest) return;
      float x = 0, y = 0;
      plane.Pixel(at[0], at[1], d, &x, &y);
      box[0] = std::min(box[0], x);
      box[1] = std::min(box[1], y);
      box[2] = std::max(box[2], x);
      box[3] = std::max(box[3], y);
    };
    for (int p = 0; p <= pieces; ++p) take(static_cast<float>(p) / static_cast<float>(pieces), 0);
    if ((depth[i] > kMarkNearest) != (depth[next] > kMarkNearest)) take((kMarkNearest - depth[i]) / (depth[next] - depth[i]), kMarkNearest);
  }
  // The line is as many points wide however small the mark is.
  const float line = look.line_most + 1.5f;
  box[0] = std::max(0.0f, std::floor(box[0] - line));
  box[1] = std::max(0.0f, std::floor(box[1] - line));
  box[2] = std::min(camera.width, std::ceil(box[2] + line));
  box[3] = std::min(camera.height, std::ceil(box[3] + line));
  if (!(box[0] < box[2] && box[1] < box[3])) return false;
  std::copy(box, box + 4, out);
  return true;
}

float MarkFade(const MarkCamera& camera, const GroundMark& mark) {
  float relative[3];
  camera.Relative(mark.middle, relative);
  const float depth = camera.Depth(relative), size = std::max(mark.half[0], mark.half[1]);
  // Nor is it more than a stroke when the camera lies in its plane.
  const float s = std::sin(mark.heading), c = std::cos(mark.heading);
  const float over = std::fabs(relative[1] - mark.slope[0] * (c * relative[0] - s * relative[2]) + mark.slope[1] * (s * relative[0] + c * relative[2]));
  const float flat = Smooth(0.003f, 0.015f, over / std::max(size, depth));
  if (depth < 2 * size) return flat;
  const float across = size * camera.height / (depth * camera.tall);   // its width in pixels
  const float shown = Smooth(4.0f, 18.0f, across) * flat;
  return mark.state == MarkState::Picked || mark.red ? std::min(flat, 0.5f + 0.5f * shown) : shown;
}

void AddMark(const MarkCamera& camera, const GroundMark& mark, const MarkLook& look, MarkMesh* mesh) {
  float bounds[4];
  const float fade = MarkFade(camera, mark);
  if (fade <= 0.01f || mark.half[0] <= 0 || mark.half[1] <= 0 || !MarkBounds(camera, mark, look, bounds)) return;
  const Plane plane(camera, mark);
  // What a metre takes at its nearest place.
  const float nearest = std::max(0.4f, plane.Depth(0, 0) - std::hypot(mark.half[0], mark.half[1]));
  static thread_local std::vector<OnLine> line;
  line.clear();
  Outline(mark, camera.height / (2 * nearest * camera.tall), &line);
  const Profile profile = ProfileOf(look, fade);
  static constexpr float kBlack[3] = {0, 0, 0};
  struct Row {
    Corner across[Profile::kMost];
    bool front;         // none of it behind the camera: its vertices are in the mesh, from `first`
    uint32_t first;
  };
  Mesher mesher{plane, mesh};
  const auto make = [&](const OnLine& on, Row* row) {
    const float pixels = PixelsAcross(plane, on.x, on.y, on.nx, on.ny);
    const float edge = PlaceOf({0, 1, 0.5f, 0}, look, pixels), most = look.reach * 0.98f;
    const float sides = Sides(mark, look, on.x, on.y);
    row->front = true;
    for (int i = 0; i < profile.count; ++i) {
      const Step& step = profile.steps[i];
      float d = PlaceOf(step, look, pixels);
      if (i >= profile.shade && step.side == 0) d = d < 0 ? std::min(d, -edge) : std::max(d, edge);
      // A line as wide as the mark itself, far away and seen flat, ends in its middle.
      d = std::max(d, -most);
      Corner& corner = row->across[i];
      corner.x = on.x + on.nx * d;
      corner.y = on.y + on.ny * d;
      corner.depth = plane.Depth(corner.x, corner.y);
      corner.alpha = step.strength * sides;
      row->front = row->front && corner.depth >= kMarkNearest;
    }
    row->first = static_cast<uint32_t>(mesh->vertices.size());
    if (!row->front) return;
    for (int i = 0; i < profile.count; ++i) mesher.Add(row->across[i], i < profile.shade ? kBlack : look.rgb);
  };
  Row rows[2], begin;
  make(line.front(), &begin);
  // The shade all around first, then the colour over it.
  static thread_local std::vector<uint32_t> over;
  over.clear();
  rows[0] = begin;
  for (size_t i = 1; i <= line.size(); ++i) {
    const Row& before = rows[(i - 1) % 2];
    Row& now = rows[i % 2];
    if (i < line.size()) make(line[i], &now);
    else now = begin;
    for (int k = 0; k + 1 < profile.count; ++k) {
      if (k + 1 == profile.shade) continue;
      const Corner &a = before.across[k], &b = before.across[k + 1], &c = now.across[k + 1], &d = now.across[k];
      if (std::max({a.alpha, b.alpha, c.alpha, d.alpha}) < 0.002f) continue;
      const bool shade = k < profile.shade;
      std::vector<uint32_t>* to = shade ? &mesh->indices : &over;
      if (before.front && now.front) {
        const uint32_t p = before.first + static_cast<uint32_t>(k), q = now.first + static_cast<uint32_t>(k);
        to->insert(to->end(), {p, p + 1, q + 1, p, q + 1, q});
        continue;
      }
      if (!shade) mesh->indices.swap(over);
      mesher.Triangle(a, b, c, shade ? kBlack : look.rgb);
      mesher.Triangle(a, c, d, shade ? kBlack : look.rgb);
      if (!shade) mesh->indices.swap(over);
    }
  }
  mesh->indices.insert(mesh->indices.end(), over.begin(), over.end());
  if (look.arrow > 0) {
    OnLine points[kArrowPoints];
    Arrow(look.arrow_size, points);
    Corner inner[kArrowPoints], outer[kArrowPoints], dark[kArrowPoints], clear[kArrowPoints];
    for (int i = 0; i < kArrowPoints; ++i) {
      const OnLine& on = points[i];
      const float x = on.x, y = on.y + look.arrow_at;
      const float edge = 0.5f / PixelsAcross(plane, x, y, on.nx, on.ny);
      const float in_by = std::min(edge, look.arrow_size * 0.3f);
      inner[i] = {x - on.nx * in_by, y - on.ny * in_by, 0, look.arrow * fade};
      outer[i] = {x + on.nx * edge, y + on.ny * edge, 0, 0};
      inner[i].depth = plane.Depth(inner[i].x, inner[i].y);
      outer[i].depth = plane.Depth(outer[i].x, outer[i].y);
      const float far_out = look.arrow_size * kArrowShade;
      dark[i] = {x, y, plane.Depth(x, y), look.shade * fade};
      clear[i] = {x + on.nx * far_out, y + on.ny * far_out, plane.Depth(x + on.nx * far_out, y + on.ny * far_out), 0};
    }
    for (int i = 0; look.shade > 0 && i < kArrowPoints; ++i) {
      const int next = (i + 1) % kArrowPoints;
      if (i > 0 && next > i) mesher.Triangle(dark[0], dark[i], dark[next], kBlack);
      mesher.Triangle(dark[i], clear[i], clear[next], kBlack);
      mesher.Triangle(dark[i], clear[next], dark[next], kBlack);
    }
    for (int i = 0; i < kArrowPoints; ++i) {
      const int next = (i + 1) % kArrowPoints;
      if (i > 0 && next > i) mesher.Triangle(inner[0], inner[i], inner[next], look.rgb);
      mesher.Triangle(inner[i], outer[i], outer[next], look.rgb);
      mesher.Triangle(inner[i], outer[next], inner[next], look.rgb);
    }
  }
}

void AddRoundMark(float x, float y, float radius, const MarkLook& look, MarkMesh* mesh) {
  constexpr int kAround = 48;
  const float pixels = radius / kActorRing;   // a metre: its glow is an actor's ring's, as large as it is
  const Profile profile = ProfileOf(look, 1);
  const float edge = PlaceOf({0, 1, 0.5f, 0}, look, pixels);
  float at[Profile::kMost];
  uint32_t rgba[Profile::kMost];
  static constexpr float kBlack[3] = {0, 0, 0};
  for (int i = 0; i < profile.count; ++i) {
    const Step& step = profile.steps[i];
    float d = PlaceOf(step, look, pixels);
    if (i >= profile.shade && step.side == 0) d = d < 0 ? std::min(d, -edge) : std::max(d, edge);
    at[i] = std::max(0.0f, radius + d * pixels);
    rgba[i] = Colour(i < profile.shade ? kBlack : look.rgb, step.strength);
  }
  const uint32_t first = static_cast<uint32_t>(mesh->vertices.size()), across = static_cast<uint32_t>(profile.count);
  for (int k = 0; k < kAround; ++k) {
    const float angle = static_cast<float>(k) / kAround * 2 * kPi, c = std::cos(angle), s = std::sin(angle);
    for (int i = 0; i < profile.count; ++i) mesh->vertices.push_back({x + c * at[i], y + s * at[i], rgba[i]});
  }
  for (uint32_t i = 0; i + 1 < across; ++i) {
    if (static_cast<int>(i) + 1 == profile.shade) continue;
    for (uint32_t k = 0; k < kAround; ++k) {
      const uint32_t a = first + k * across + i, b = first + (k + 1) % kAround * across + i;
      mesh->indices.insert(mesh->indices.end(), {a, a + 1, b + 1, a, b + 1, b});
    }
  }
}

MarkPass PassOf(const MarkCamera& camera, float left, float top) {
  MarkPass pass{};
  for (int i = 0; i < 3; ++i) {
    pass.right[i] = camera.right[i] * camera.wide;
    pass.up[i] = camera.up[i] * camera.tall;
    pass.ahead[i] = camera.ahead[i];
  }
  const float aspect = std::max(0.1f, camera.aspect);
  pass.right[3] = camera.view.fisheye > 0.001f ? camera.view.fisheye : 0.0f;
  pass.up[3] = camera.view.upright ? 9.0f / 16.0f : aspect;
  pass.ahead[3] = camera.view.upright ? aspect * 16.0f / 9.0f : 1.0f;
  pass.picture[0] = left;
  pass.picture[1] = top;
  pass.picture[2] = 1 / std::max(1.0f, camera.width);
  pass.picture[3] = 1 / std::max(1.0f, camera.height);
  return pass;
}

bool ConstantsOf(const MarkCamera& camera, const GroundMark& mark, const MarkLook& look, float left, float top,
                 float target_width, float target_height, MarkConstants* out) {
  float box[4];
  const float fade = MarkFade(camera, mark);
  if (fade <= 0.01f || mark.half[0] <= 0 || mark.half[1] <= 0 || !MarkBounds(camera, mark, look, box)) return false;
  float middle[3];
  camera.Relative(mark.middle, middle);
  const float constants[9][4] = {
      {middle[0], middle[1], middle[2], std::min(mark.corner, std::min(mark.half[0], mark.half[1]))},
      {mark.slope[0], mark.slope[1], std::sin(mark.heading), std::cos(mark.heading)},
      {mark.half[0], mark.half[1], look.line_metres, look.line * fade},
      {look.line_least, look.line_most, look.inside * fade, look.inside_metres},
      {look.outside * fade, look.outside_metres, look.reach, look.sides},
      {look.shade * fade, std::max(1e-3f, look.shade_metres), look.arrow * fade, look.arrow_size},
      {look.rgb[0], look.rgb[1], look.rgb[2], look.arrow_at},
      {(left + box[0]) / target_width * 2 - 1, 1 - (top + box[1]) / target_height * 2, (left + box[2]) / target_width * 2 - 1,
       1 - (top + box[3]) / target_height * 2},
      {mark.bend[0], mark.bend[1], look.uneven, 0}};
  static_assert(sizeof(constants) == sizeof(*out));
  std::memcpy(out, constants, sizeof(constants));
  return true;
}

}  // namespace gta6d
