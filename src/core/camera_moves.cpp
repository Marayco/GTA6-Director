#include "core/camera_moves.h"

#include <algorithm>
#include <cmath>

#include "core/camera_track.h"
#include "core/cast.h"
#include "core/fly_camera.h"

namespace gta6d {
namespace {

constexpr double kDegree = 0.017453292519943295;
constexpr double kWhole = 6.283185307179586;
constexpr double kNearest = 0.6;        // metres: no move takes the lens nearer to its subject
constexpr double kPitchLimit = 1.553;   // as far as the camera looks up or down
constexpr double kNarrowest = 5.0, kWidest = 120.0;   // degrees of lens a dolly zoom goes to
constexpr double kDegreesAKey = 15.0;   // of a turn around the subject between two keys
constexpr double kShiftAKey = 0.25;     // of its distance, that a subject shifts before the camera between two keys
constexpr float kInViewMost = 120.0f;   // metres: farther off, a subject is no more than a dot
constexpr float kCarHeight = 0.7f;      // metres over the ground: about the middle of a car

struct V3 {
  double x = 0, y = 0, z = 0;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double Length(V3 a) { return std::sqrt(Dot(a, a)); }
V3 At(const float p[3]) { return {p[0], p[1], p[2]}; }

// The view's axes without its roll.
struct Axes {
  V3 right, up, forward;
};
Axes AxesOf(double yaw, double pitch) {
  const double sy = std::sin(yaw), cy = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
  return {{cy, 0, -sy}, {sy * sp, cp, cy * sp}, {-sy * cp, sp, -cy * cp}};
}

// The yaw and the pitch from which `to` (seen from the camera, any length) lies where `seen` does: a direction in the
// view's own terms, right, up and forward, as another aim had it. With the same roll it is then at the same place in the
// picture.
void KeepInPicture(V3 seen, V3 to, double* yaw, double* pitch) {
  seen = seen * (1 / Length(seen));
  const double level = std::sqrt(seen.y * seen.y + seen.z * seen.z);
  if (level < 1e-6) return;
  const double height = std::clamp(to.y / Length(to), -level, level);
  *pitch = std::clamp(std::asin(height / level) - std::atan2(seen.y, seen.z), -kPitchLimit, kPitchLimit);
  // Where it lies on the ground with a yaw of 0; the yaw is what is left to turn.
  const double back = seen.y * std::sin(*pitch) - seen.z * std::cos(*pitch);
  *yaw = std::atan2(to.x, to.z) - std::atan2(seen.x, back);
}

// How far along the move is, 0 to 1, `t` of the way through its time.
double Eased(double t, ReadyMoveEase ease) {
  const double out = ease == ReadyMoveEase::Both || ease == ReadyMoveEase::Start ? 0.0 : 1.0;
  const double in = ease == ReadyMoveEase::Both || ease == ReadyMoveEase::End ? 0.0 : 1.0;
  const double t2 = t * t, t3 = t2 * t;
  return (t3 - 2 * t2 + t) * out + (3 * t2 - 2 * t3) + (t3 - t2) * in;
}

}  // namespace

std::string ReadyMoveName(ReadyMoveKind kind, bool other_way) {
  switch (kind) {
    case ReadyMoveKind::Push: return other_way ? "Pull out" : "Push in";
    case ReadyMoveKind::Slide: return other_way ? "Slide right" : "Slide left";
    case ReadyMoveKind::Crane: return other_way ? "Crane down" : "Crane up";
    case ReadyMoveKind::Orbit: return other_way ? "Orbit right" : "Orbit left";
    case ReadyMoveKind::DollyZoom: return other_way ? "Dolly zoom out" : "Dolly zoom in";
    case ReadyMoveKind::Roll: return other_way ? "Roll right" : "Roll left";
  }
  return "Camera move";
}

bool ReadyMoveInDegrees(ReadyMoveKind kind) { return kind == ReadyMoveKind::Orbit || kind == ReadyMoveKind::Roll; }

ReadyMoveRange ReadyMoveAmounts(ReadyMoveKind kind) {
  switch (kind) {
    case ReadyMoveKind::Orbit: return {5.0f, 720.0f, 90.0f};
    case ReadyMoveKind::Roll: return {1.0f, 360.0f, 15.0f};
    case ReadyMoveKind::Crane: return {0.1f, 50.0f, 3.0f};
    default: return {0.1f, 50.0f, 2.0f};
  }
}

MoveAim AimOf(const Shot& shot, int subject, const PlanSource& source) {
  const SubjectPlan plan = PlanOf(shot, subject, source);
  if (!plan) return {};
  const auto item = std::find_if(shot.items.begin(), shot.items.end(), [&](const Item& one) { return one.id == subject; });
  const float height = item != shot.items.end() && item->kind == ItemKind::Vehicle ? kCarHeight : kChestHeight;
  return [plan, height](double frame, float point[3]) {
    const SubjectAt at = plan(frame);
    if (!at.known) return false;
    for (int i = 0; i < 3; ++i) {
      if (!std::isfinite(at.place.position[i])) return false;
      point[i] = at.place.position[i];
    }
    point[1] += height;
    return true;
  };
}

bool MovesBetween(const MoveAim& subject, int first, int last) {
  float from[3];
  if (!subject || !subject(first, from)) return false;
  constexpr int kLooks = 12;
  for (int i = 1; i <= kLooks; ++i) {
    float to[3];
    if (subject(first + static_cast<double>(last - first) * i / kLooks, to) && Length(At(to) - At(from)) > 0.05) return true;
  }
  return false;
}

int SubjectInView(const Shot& shot, const CameraView& view, float aspect, int frame, const PlanSource& source) {
  int best = 0;
  double least = 0;
  for (const Item& item : shot.items) {
    if (item.hidden || (item.kind != ItemKind::Actor && item.kind != ItemKind::Vehicle)) continue;
    const MoveAim aim = AimOf(shot, item.id, source);
    float point[3], u = 0, v = 0;
    if (!aim || !aim(frame, point) || !PictureOf(view, aspect, point, &u, &v)) continue;
    if (u < 0 || u > 1 || v < 0 || v > 1) continue;
    const double far = Length(At(point) - At(view.position));
    if (far > kInViewMost || far < kNearest) continue;
    // Off the middle, and a little for being farther off: of two in line the nearer one.
    const double off = std::hypot((u - 0.5) * aspect, v - 0.5) + far * 0.004;
    if (best == 0 || off < least) {
      best = item.id;
      least = off;
    }
  }
  return best;
}

bool MakeReadyMove(const CameraView& start, const ReadyMove& move, int first, int last, int fps, const MoveAim& subject,
                   MoveKeys* out, std::string* error) {
  *out = {};
  if (last <= first) {
    *error = "There is no room for the move here.";
    return false;
  }
  const ReadyMoveRange range = ReadyMoveAmounts(move.kind);
  double amount = std::isfinite(move.amount) ? std::clamp(move.amount, 0.0f, range.most) : range.usual;
  const Axes axes = AxesOf(start.yaw, start.pitch);
  const V3 from = At(start.position);
  const bool rolls = move.kind == ReadyMoveKind::Roll;   // about nothing: it stands where it is

  float seen[3] = {};
  const bool about = !rolls && subject && subject(first, seen);
  const V3 ahead = from + axes.forward * std::clamp(static_cast<double>(move.ahead), kNearest * 2, 1000.0);
  const V3 there = about ? At(seen) : ahead;
  const V3 to = there - from;
  const double distance = Length(to);
  const double depth = Dot(to, axes.forward);
  const bool depth_counts = move.kind == ReadyMoveKind::DollyZoom;
  if (!rolls && (distance < kNearest || (depth_counts && depth < kNearest))) {
    *error = "Move the camera farther from the subject.";
    return false;
  }

  // What it may be at most from here.
  const double lens = std::clamp(static_cast<double>(start.fov), 1.0, 170.0);
  const double tangent = std::tan(lens * kDegree * 0.5);
  if (move.kind == ReadyMoveKind::Push && !move.other_way && about) amount = std::min(amount, distance - kNearest);
  if (move.kind == ReadyMoveKind::DollyZoom) {
    const double nearest = std::max(kNearest, depth * tangent / std::tan(std::max(kWidest, lens) * kDegree * 0.5));
    const double farthest = depth * tangent / std::tan(std::min(kNarrowest, lens) * kDegree * 0.5);
    amount = std::min(amount, std::max(0.0, move.other_way ? farthest - depth : depth - nearest));
  }
  out->amount = static_cast<float>(amount);
  const double way = move.other_way ? -amount : amount;

  // A straight way with one aim is two keys. A curve, a lens that changes with the distance and a subject that moves
  // need more: one for each part of the turn, and some for the ease.
  const bool turns = about && move.framed && (move.kind == ReadyMoveKind::Slide || move.kind == ReadyMoveKind::Crane);
  const bool walks = about && (move.along || turns) && MovesBetween(subject, first, last);
  int parts = 1;
  if (move.kind == ReadyMoveKind::Orbit) parts = std::max(8, static_cast<int>(std::ceil(amount / kDegreesAKey)));
  if (turns || move.kind == ReadyMoveKind::DollyZoom) parts = 10;
  if (rolls && amount > 170) parts = std::max(8, static_cast<int>(std::ceil(amount / 45)));
  if (walks) parts = std::max(parts, static_cast<int>(std::ceil(4.0 * (last - first) / std::max(1, fps))));
  if (turns) {
    // The nearer the two pass each other, the faster the camera turns: enough keys for where it is fastest.
    constexpr int kLooks = 60;
    const V3 side = move.kind == ReadyMoveKind::Slide ? axes.right * -way : V3{0, way, 0};
    double fastest = 0;
    V3 at = there, before = to;
    for (int i = 1; i <= kLooks; ++i) {
      const double t = static_cast<double>(i) / kLooks;
      float point[3];
      if (subject(first + (last - first) * t, point)) at = At(point);
      const V3 arm = (move.along ? there : at) - from - side * Eased(t, move.ease);
      fastest = std::max(fastest, Length(arm - before) / std::max(Length(arm), kNearest * 0.5));
      before = arm;
    }
    parts = std::max(parts, static_cast<int>(std::ceil(fastest * kLooks / kShiftAKey)));
  }
  parts = std::clamp(parts, 1, std::min(last - first, 240));

  const V3 in_view{Dot(to, axes.right), Dot(to, axes.up), Dot(to, axes.forward)};
  V3 now = there;   // the subject; where it was last known to be, when it is nowhere for a moment
  for (int i = 0; i <= parts; ++i) {
    const int frame = first + static_cast<int>(std::llround(static_cast<double>(last - first) * i / parts));
    const double t = static_cast<double>(frame - first) / (last - first);
    const double gone = way * Eased(t, move.ease);
    if (about) {
      float point[3];
      if (subject(frame, point)) now = At(point);
    }
    const V3 moved = about && move.along ? now - there : V3{};
    V3 place = from + moved;
    double yaw = start.yaw, pitch = start.pitch, roll = start.roll, fov = start.fov;
    switch (move.kind) {
      case ReadyMoveKind::Push:
        place = place + (about ? to * (1 / distance) : axes.forward) * gone;
        break;
      case ReadyMoveKind::Slide:
        place = place - axes.right * gone;
        break;
      case ReadyMoveKind::Crane:
        place.y += gone;
        break;
      case ReadyMoveKind::Orbit: {
        const double turn = -gone * kDegree;   // on its way to the left it turns to the right
        const double c = std::cos(turn), s = std::sin(turn);
        const V3 arm = from - there;
        place = there + moved + V3{arm.x * c + arm.z * s, arm.y, -arm.x * s + arm.z * c};
        yaw += turn;
        break;
      }
      case ReadyMoveKind::DollyZoom:
        // Along the lens, so that everything at the subject's depth keeps its size and its place.
        place = place + axes.forward * gone;
        fov = 2 * std::atan(tangent * depth / (depth - gone)) / kDegree;
        break;
      case ReadyMoveKind::Roll:
        roll -= gone * kDegree;
        break;
    }
    if (turns && Length(now - place) > kNearest * 0.5) KeepInPicture(in_view, now - place, &yaw, &pitch);
    CameraView key = start;
    if (i > 0) {   // the first is the view that is framed, untouched
      key.position[0] = static_cast<float>(place.x);
      key.position[1] = static_cast<float>(place.y);
      key.position[2] = static_cast<float>(place.z);
      key.yaw = static_cast<float>(std::remainder(yaw, kWhole));
      key.pitch = static_cast<float>(pitch);
      key.roll = static_cast<float>(std::remainder(roll, kWhole));
      key.fov = static_cast<float>(fov);
    }
    for (KeyBend& bend : key.bends) bend = {};
    key.anchored = false;
    key.ease = KeyEase::Smooth;
    // A key it rests on holds all of the camera back, also what goes along with one who walks or turns after them: then
    // the ease is in the keys' places alone.
    const bool rests = !walks && (i == 0 ? move.ease == ReadyMoveEase::Both || move.ease == ReadyMoveEase::Start
                                         : move.ease == ReadyMoveEase::Both || move.ease == ReadyMoveEase::End);
    if (i == 0 || i == parts) key.ease = rests ? KeyEase::Ease : KeyEase::Linear;
    if (!out->frames.empty() && out->frames.back() == frame) continue;
    out->frames.push_back(frame);
    out->views.push_back(key);
  }
  return true;
}

void PutMoveKeys(const MoveKeys& move, Item* camera) {
  if (move.frames.empty() || move.frames.size() != move.views.size()) return;
  std::vector<int> frames;
  std::vector<CameraView> views;
  const size_t count = std::min(camera->keys.size(), camera->views.size());
  const auto take = [&](size_t i) {
    frames.push_back(camera->keys[i]);
    views.push_back(camera->views[i]);
  };
  size_t i = 0;
  for (; i < count && camera->keys[i] < move.frames.front(); ++i) take(i);
  frames.insert(frames.end(), move.frames.begin(), move.frames.end());
  views.insert(views.end(), move.views.begin(), move.views.end());
  for (; i < count; ++i) {
    if (camera->keys[i] > move.frames.back()) take(i);
  }
  camera->keys = std::move(frames);
  camera->views = std::move(views);
}

}  // namespace gta6d
