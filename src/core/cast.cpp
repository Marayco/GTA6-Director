#include "core/cast.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "core/fly_camera.h"
#include "core/grade.h"

namespace gta6d {
namespace {

constexpr float kNearest = 0.1f;          // metres in front of the camera: anything closer is not seen
constexpr float kHalf = 0.00872664626f;   // radians in half a degree of field of view

float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

}  // namespace

NotMade AfterNotMade(const PersonNotMade& failed, const std::string& kit, uint64_t film, uint64_t now_ms) {
  if (failed.times <= 0 || failed.film != film || failed.kit != kit) return NotMade::kAsk;
  if (failed.times >= kPersonAsks) return NotMade::kGivenUp;
  return now_ms - failed.at_ms < kPersonAskAgainMs ? NotMade::kLater : NotMade::kAsk;
}

PersonNotMade NotMadeAgain(const PersonNotMade& before, const std::string& kit, uint64_t film, uint64_t now_ms) {
  PersonNotMade now;
  now.kit = kit;
  now.film = film;
  now.at_ms = now_ms;
  now.times = before.film == film && before.kit == kit ? before.times + 1 : 1;
  return now;
}

NotMade NotMadeBook::Now(int item, const std::string& kit, uint64_t film, uint64_t now_ms, bool pictures) const {
  if (!kit.empty() && (kit_given_up_.count({film, kit}) != 0 || kit_late_.count({film, kit}) != 0)) return NotMade::kGivenUp;
  const auto found = failed_.find(item);
  if (found == failed_.end()) return NotMade::kAsk;
  const PersonNotMade& asks = found->second.asks;
  if (found->second.late && asks.film == film && asks.kit == kit) return NotMade::kGivenUp;
  const NotMade now = AfterNotMade(asks, kit, film, now_ms);
  return now == NotMade::kAsk && pictures && asks.film == film ? NotMade::kLater : now;
}

bool NotMadeBook::Failed(int item, const std::string& kit, uint64_t film, uint64_t now_ms, std::string why, uint32_t late,
                         bool may_give_up) {
  One& one = failed_[item];
  one.asks = NotMadeAgain(one.asks, kit, film, now_ms);
  if (!may_give_up && one.asks.times >= kPersonAsks) one.asks.times = kPersonAsks - 1;
  one.why = std::move(why);
  one.late = late;
  if (!kit.empty()) {
    const KitKey key{film, kit};
    if (kit_made_.count(key) == 0) {
      if (may_give_up) {
        const int count = ++kit_failures_[key];
        if (count >= kPersonAsks || one.asks.times >= kPersonAsks) kit_given_up_[key] = one.why;
      }
      if (late != 0) kit_late_[key] = {late, one.why};
    }
  }
  return one.asks.times < kPersonAsks && (kit.empty() || kit_given_up_.count({film, kit}) == 0);
}

void NotMadeBook::Ended(const std::function<bool(uint32_t)>& runs) {
  for (auto& [item, one] : failed_) {
    if (one.late && !runs(one.late)) one.late = 0;
  }
  for (auto it = kit_late_.begin(); it != kit_late_.end();) {
    it = runs(it->second.late) ? std::next(it) : kit_late_.erase(it);
  }
}

void NotMadeBook::Made(int item, const std::string& kit, uint64_t film) {
  const auto found = failed_.find(item);
  if (found != failed_.end()) {
    if (kit.empty() && !found->second.asks.kit.empty()) {
      const KitKey prev{found->second.asks.film, found->second.asks.kit};
      if (kit_given_up_.count(prev) == 0) {
        if (const auto kf = kit_failures_.find(prev); kf != kit_failures_.end()) {
          kf->second -= found->second.asks.times;
          if (kf->second <= 0) kit_failures_.erase(kf);
        }
      }
    }
    failed_.erase(found);
  }
  if (!kit.empty()) {
    const KitKey key{film, kit};
    kit_made_.insert(key);
    kit_failures_.erase(key);
    kit_given_up_.erase(key);
    kit_late_.erase(key);
  }
}

bool NotMadeBook::Late(int item, const std::string& kit, uint64_t film) const {
  if (kit_given_up_.count({film, kit}) != 0) return false;
  const auto found = failed_.find(item);
  const bool its = found != failed_.end() && found->second.asks.film == film && found->second.asks.kit == kit;
  if (its && found->second.asks.times >= kPersonAsks) return false;
  return (its && found->second.late != 0) || kit_late_.count({film, kit}) != 0;
}

const std::string* NotMadeBook::Why(int item, const std::string& kit, uint64_t film) const {
  const auto found = failed_.find(item);
  if (found != failed_.end() && found->second.asks.film == film && found->second.asks.kit == kit) return &found->second.why;
  if (!kit.empty()) {
    const auto given_up = kit_given_up_.find({film, kit});
    if (given_up != kit_given_up_.end()) return &given_up->second;
    const auto late = kit_late_.find({film, kit});
    if (late != kit_late_.end()) return &late->second.why;
  }
  return nullptr;
}

namespace {

constexpr float kHeight = 1.8f;      // metres from a soldier's feet to the top of his head
constexpr float kHalfWidth = 0.3f;   // metres either side of his middle

struct Axes {
  float right[3];
  float up[3];
  float back[3];
  float tall;   // tan of half the field of view
};

// The view's axes with its roll, as the engine's matrix has them (core/fly_camera.h).
Axes AxesOf(const CameraView& view) {
  FlyPose pose;
  pose.yaw = view.yaw;
  pose.pitch = view.pitch;
  pose.roll = view.roll;
  float m[16];
  WriteFlyMatrix(pose, m);
  Axes axes;
  for (int i = 0; i < 3; ++i) {
    axes.right[i] = m[i];
    axes.up[i] = m[4 + i];
    axes.back[i] = m[8 + i];
  }
  const float fov = view.fov > 1.0f && view.fov < 179.0f ? view.fov : 55.0f;
  axes.tall = std::tan(fov * kHalf);
  return axes;
}

float Wide(float aspect) { return aspect > 0.0f ? aspect : 1.0f; }

// The point in the picture, in units of the picture's height from its top left (x across, y
// down), and how far in front of the camera it is.
bool Project(const CameraView& view, const Axes& axes, float aspect, const float world[3], float* x, float* y,
             float* depth) {
  const float to[3] = {world[0] - view.position[0], world[1] - view.position[1], world[2] - view.position[2]};
  const float d = -Dot(to, axes.back);
  if (!(d > kNearest)) return false;
  const float across = Dot(to, axes.right) / (d * axes.tall);   // -1..1 over the height
  const float above = Dot(to, axes.up) / (d * axes.tall);
  *x = (across + Wide(aspect)) * 0.5f;
  *y = (1.0f - above) * 0.5f;
  *depth = d;
  return true;
}

// How the fisheye's picture lies in the whole one (src/shaders/grade.ps.hlsl): upright, it is the 9:16 in its middle.
struct BentPicture {
  float aspect = 1, wide = 1, tall = 1;
};
BentPicture BentPictureOf(const CameraView& view, float aspect) {
  if (!view.upright) return {std::max(0.1f, aspect), 1, 1};
  const float ratio = std::max(0.1f, aspect) * 16.0f / 9.0f;
  return {9.0f / 16.0f, std::max(ratio, 1.0f), std::max(1.0f / ratio, 1.0f)};
}

// The place of the straight picture that the bent one shows at (u, v).
void Straighten(const CameraView& view, float aspect, float* u, float* v) {
  if (view.fisheye <= 0.001f) return;
  const BentPicture bent = BentPictureOf(view, aspect);
  float to_u = 0, to_v = 0;
  FisheyeWarp((*u - 0.5f) * bent.wide + 0.5f, (*v - 0.5f) * bent.tall + 0.5f, view.fisheye, bent.aspect, &to_u, &to_v);
  *u = (to_u - 0.5f) / bent.wide + 0.5f;
  *v = (to_v - 0.5f) / bent.tall + 0.5f;
}

}  // namespace

void BendInPicture(const CameraView& view, float aspect, float* u, float* v) {
  if (view.fisheye <= 0.001f) return;
  const BentPicture bent = BentPictureOf(view, aspect);
  const float a = bent.aspect;
  const float x = (*u - 0.5f) * bent.wide, y = (*v - 0.5f) * bent.tall;
  const float across = a >= 1 ? x * a : x, down = a >= 1 ? y : y / a;
  const double most = a >= 1 ? 0.25 * a * a + 0.25 : 0.25 + 0.25 / (a * a);
  // FisheyeWarp takes a place r from the middle to r (1 + k r^2) / (1 + k), r of the corner's 1: the r it takes to where this
  // place is, from above, where each step of Newton's comes nearer without passing it.
  const double k = std::clamp(view.fisheye, 0.0f, 1.0f) * 1.6;
  const double out = std::sqrt((static_cast<double>(across) * across + static_cast<double>(down) * down) / most);
  if (!(out > 1e-9) || !std::isfinite(out)) return;
  const double wanted = out * (1 + k);
  double r = std::min(wanted, std::cbrt(wanted / k));
  for (int i = 0; i < 12; ++i) r -= (r + k * r * r * r - wanted) / (1 + 3 * k * r * r);
  const float by = static_cast<float>(r / out);
  *u = x * by / bent.wide + 0.5f;
  *v = y * by / bent.tall + 0.5f;
}

bool PictureSegment(const CameraView& view, float aspect, const float a[3], const float b[3], float uv[4]) {
  const Axes axes = AxesOf(view);
  // Homogeneous coordinates with the origin at the centre of the image.
  double p[2][3];
  for (int i = 0; i < 2; ++i) {
    const float* v = i ? b : a;
    const float to[3] = {v[0] - view.position[0], v[1] - view.position[1], v[2] - view.position[2]};
    p[i][0] = Dot(to, axes.right) / (axes.tall * Wide(aspect));
    p[i][1] = -Dot(to, axes.up) / axes.tall;
    p[i][2] = -Dot(to, axes.back);
  }
  double lo = 0, hi = 1;
  const auto cut = [&](double x, double y) {
    if (x < 0 && y < 0) return false;
    if (x < 0) lo = std::max(lo, x / (x - y));
    if (y < 0) hi = std::min(hi, x / (x - y));
    return lo <= hi;
  };
  if (!cut(p[0][2] - kNearest, p[1][2] - kNearest)) return false;
  for (int axis = 0; axis < 2; ++axis) {
    for (int sign : {-1, 1}) {
      if (!cut(p[0][2] + sign * p[0][axis], p[1][2] + sign * p[1][axis])) return false;
    }
  }
  for (int i = 0; i < 2; ++i) {
    const double f = i ? hi : lo;
    const auto at = [&](int j) { return p[0][j] + (p[1][j] - p[0][j]) * f; };
    for (int axis = 0; axis < 2; ++axis) {
      const double n = 0.5 + 0.5 * at(axis) / at(2);
      if (!std::isfinite(n)) return false;
      uv[2 * i + axis] = static_cast<float>(n);
    }
  }
  return true;
}

float FocusDepth(const CameraView& view, float aspect, const float world[3]) {
  float x = 0, y = 0, depth = 0;
  if (!Project(view, AxesOf(view), aspect, world, &x, &y, &depth) ||
      !(x >= 0 && x <= Wide(aspect) && y >= 0 && y <= 1 && depth <= 500)) return 0;
  return depth;
}

bool PictureOf(const CameraView& view, float aspect, const float world[3], float* u, float* v) {
  const Axes axes = AxesOf(view);
  float x = 0, y = 0, depth = 0;
  if (!Project(view, axes, aspect, world, &x, &y, &depth)) return false;
  *u = x / Wide(aspect);
  *v = y;
  BendInPicture(view, aspect, u, v);
  return true;
}

bool GroundAt(const CameraView& view, float aspect, float u, float v, float height, float farthest, float out[3]) {
  Straighten(view, aspect, &u, &v);
  const Axes axes = AxesOf(view);
  const float across = (u * 2.0f - 1.0f) * axes.tall * Wide(aspect);
  const float above = (1.0f - v * 2.0f) * axes.tall;
  float direction[3];
  for (int i = 0; i < 3; ++i) direction[i] = -axes.back[i] + axes.right[i] * across + axes.up[i] * above;
  if (std::fabs(direction[1]) < 1e-6f) return false;
  const float t = (height - view.position[1]) / direction[1];
  if (!(t > 0.0f)) return false;
  if (t * std::sqrt(Dot(direction, direction)) > farthest) return false;
  for (int i = 0; i < 3; ++i) out[i] = view.position[i] + direction[i] * t;
  out[1] = height;
  return true;
}

void RayThrough(const CameraView& view, float aspect, float u, float v, float origin[3], float direction[3]) {
  Straighten(view, aspect, &u, &v);
  const Axes axes = AxesOf(view);
  const float across = (u * 2.0f - 1.0f) * axes.tall * Wide(aspect);
  const float above = (1.0f - v * 2.0f) * axes.tall;
  for (int i = 0; i < 3; ++i) {
    origin[i] = view.position[i];
    direction[i] = -axes.back[i] + axes.right[i] * across + axes.up[i] * above;
  }
  const float length = std::sqrt(Dot(direction, direction));
  for (int i = 0; i < 3; ++i) direction[i] /= length;
}

bool FigureInPicture(const CameraView& view, float aspect, const float feet[3], Figure* out) {
  // A standing soldier's outline, metres across and up from between his feet: up one side to the
  // shoulder, across the neck, down the other, and the gap between his legs.
  static constexpr float kOutline[][2] = {
      {-0.21f, 0.0f},  {-0.19f, 0.5f}, {-0.20f, 0.95f}, {-0.28f, 1.40f}, {-0.20f, 1.50f}, {-0.08f, 1.53f},
      {0.08f, 1.53f},  {0.20f, 1.50f}, {0.28f, 1.40f},  {0.20f, 0.95f},  {0.19f, 0.5f},   {0.21f, 0.0f},
      {0.04f, 0.0f},   {0.0f, 0.82f},  {-0.04f, 0.0f}};
  constexpr float kHeadAt = 1.67f, kHeadRadius = 0.13f;   // the top of his head 1.8 m up
  const Axes axes = AxesOf(view);
  // Flat towards the camera: across is level and square to the line from the camera to him.
  float across[3] = {feet[2] - view.position[2], 0.0f, -(feet[0] - view.position[0])};
  float length = std::sqrt(across[0] * across[0] + across[2] * across[2]);
  if (length < 1e-4f) {   // straight above or below him: the camera's own right, levelled
    across[0] = axes.right[0], across[2] = axes.right[2];
    length = std::sqrt(across[0] * across[0] + across[2] * across[2]);
    if (length < 1e-4f) across[0] = 1.0f, across[2] = 0.0f, length = 1.0f;
  }
  across[0] /= length, across[2] /= length;
  const auto at = [&](float x, float y, float* u, float* v) {
    const float world[3] = {feet[0] + across[0] * x, feet[1] + y, feet[2] + across[2] * x};
    float px = 0, py = 0, depth = 0;
    if (!Project(view, axes, aspect, world, &px, &py, &depth)) return false;
    *u = px / Wide(aspect);
    *v = py;
    BendInPicture(view, aspect, u, v);
    return true;
  };
  out->body.clear();
  for (const auto& point : kOutline) {
    float u = 0, v = 0;
    if (!at(point[0], point[1], &u, &v)) return false;
    out->body.push_back(u);
    out->body.push_back(v);
  }
  float top_u = 0, top_v = 0;
  if (!at(0.0f, kHeadAt, &out->head[0], &out->head[1]) || !at(0.0f, kHeadAt + kHeadRadius, &top_u, &top_v)) return false;
  const float du = (top_u - out->head[0]) * Wide(aspect), dv = top_v - out->head[1];
  out->head_radius = std::sqrt(du * du + dv * dv);
  return true;
}

uint64_t SoldierAt(const CameraView& view, float aspect, float u, float v, const std::vector<Candidate>& soldiers,
                   float reach) {
  Straighten(view, aspect, &u, &v);
  const Axes axes = AxesOf(view);
  const float px = u * Wide(aspect);
  const float py = v;
  uint64_t chosen = 0;
  float chosen_depth = 0;
  for (const Candidate& soldier : soldiers) {
    const float head[3] = {soldier.position[0], soldier.position[1] + kHeight, soldier.position[2]};
    float fx = 0, fy = 0, hx = 0, hy = 0, feet_depth = 0, head_depth = 0;
    if (!Project(view, axes, aspect, soldier.position, &fx, &fy, &feet_depth) ||
        !Project(view, axes, aspect, head, &hx, &hy, &head_depth)) {
      continue;
    }
    // The distance from the click to the line from his feet to his head, in the picture.
    const float sx = hx - fx, sy = hy - fy;
    const float length2 = sx * sx + sy * sy;
    float along = length2 > 0.0f ? ((px - fx) * sx + (py - fy) * sy) / length2 : 0.0f;
    along = std::fmax(0.0f, std::fmin(1.0f, along));
    const float dx = px - (fx + sx * along), dy = py - (fy + sy * along);
    const float distance = std::sqrt(dx * dx + dy * dy);
    const float half_width = std::sqrt(length2) * (kHalfWidth / kHeight);
    if (distance > half_width + reach) continue;
    const float depth = (feet_depth + head_depth) * 0.5f;
    if (!chosen || depth < chosen_depth) {
      chosen = soldier.id;
      chosen_depth = depth;
    }
  }
  return chosen;
}

namespace {
constexpr float kPi = 3.14159265358979f;

// Into (-pi, pi].
float Wrapped(float angle) {
  angle = std::fmod(angle, 2 * kPi);
  if (angle > kPi) angle -= 2 * kPi;
  if (angle <= -kPi) angle += 2 * kPi;
  return angle;
}
}  // namespace

// Measured: the stored turn is half a turn past the heading the client shows.
void HeadingRotation(float heading, float q[4]) {
  const float half = (heading + kPi) * 0.5f;
  q[0] = 0;
  q[1] = std::sin(half);
  q[2] = 0;
  q[3] = std::cos(half);
}

float HeadingOfRotation(const float q[4]) { return Wrapped(2 * std::atan2(q[1], q[3]) - kPi); }

float FacingToward(const float from[3], const float to[3]) {
  return std::atan2(-(to[0] - from[0]), -(to[2] - from[2]));
}

float HeadingApart(float a, float b) { return std::fabs(Wrapped(a - b)); }

bool LetGoOfSoldier(std::string_view actor_kit, bool made, std::string_view made_kit) {
  return !actor_kit.empty() && made && !made_kit.empty() && made_kit != actor_kit;
}

}  // namespace gta6d
