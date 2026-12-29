#include "core/camera_track.h"
#include "core/fly_camera.h"
#include "core/view_cuts.h"

#include <algorithm>
#include <cmath>

namespace gta6d {

CameraView ViewOf(const FlyPose& pose, float fov) {
  CameraView view;
  for (int i = 0; i < 3; ++i) view.position[i] = pose.position[i];
  view.yaw = pose.yaw;
  view.pitch = pose.pitch;
  view.roll = pose.roll;
  view.fov = fov;
  return view;
}

FlyPose PoseOf(const CameraView& view) {
  FlyPose pose;
  for (int i = 0; i < 3; ++i) pose.position[i] = view.position[i];
  pose.yaw = view.yaw;
  pose.pitch = view.pitch;
  pose.roll = view.roll;
  return pose;
}

bool StillTheKey(const CameraView& shown, const CameraView& key) {
  CameraView keyed = key;
  keyed.fov = ShownLens(key.fov);
  return SameView(shown, keyed);
}

float KeyLens(const Item& camera, int frame, int fps, float shown) {
  if (camera.keys.empty() || frame < camera.keys.front() || frame > camera.keys.back()) return shown;
  FlyPose pose;
  float own = 0;
  if (!PathOf(camera, fps).OnCurve(static_cast<float>(frame) / static_cast<float>(std::max(1, fps)), &pose, &own)) return shown;
  constexpr float kDegrees = 0.01f;   // as near as two views are the same (SameView)
  return own != ShownLens(own) && std::fabs(ShownLens(own) - shown) <= kDegrees ? own : shown;
}

CameraPath PathOf(const Item& camera, int fps) {
  CameraPath path;
  if (camera.kind != ItemKind::Camera) return path;
  const float rate = static_cast<float>(std::max(1, fps));
  // A player view's path is its moments, straight from one to the next (core/film.h PlayedView), but where it cuts: there
  // the one before is held (core/view_cuts.h).
  if (IsPlayerView(camera)) {
    const float smooth = std::clamp(camera.smooth, 0.0f, 1.0f);
    const KeyEase ease = camera.phone_seed ? KeyEase::Smooth : KeyEase::Linear;
    const size_t n = camera.played.size();
    // A take of the phone is one shot: a jump in it is its tracking's, and is smoothed.
    const std::vector<bool> cuts = camera.phone_seed ? std::vector<bool>(n, false) : CutsInto(camera.played, rate);
    const auto leaves = [&](size_t i) { return i + 1 < n && cuts[i + 1] ? KeyEase::Hold : ease; };
    if (!(smooth > 0.0f) || n < 3) {
      for (size_t k = 0; k < n; ++k) {
        const PlayedView& seen = camera.played[k];
        FlyPose pose;
        for (int i = 0; i < 3; ++i) pose.position[i] = seen.position[i];
        pose.yaw = seen.yaw;
        pose.pitch = seen.pitch;
        pose.roll = seen.roll;
        path.Set(static_cast<float>(seen.frame / rate), pose, seen.fov, leaves(k));
      }
      return path;
    }
    // Zero-phase Gaussian smoothing in film time: removes sharp mouse flicks,
    // abrupt WASD starts/stops and hard roll edges without lagging behind the shot. Each shot by itself: never over a cut.
    constexpr float kTurn = 6.28318530718f;
    const double sigma = static_cast<double>(smooth) * 0.28;
    const double radius = 3.2 * sigma;
    const double inv2s2 = 0.5 / (sigma * sigma);
    std::vector<double> times(n), yaws(n), rolls(n);
    times[0] = camera.played[0].frame / rate;
    yaws[0] = camera.played[0].yaw;
    rolls[0] = camera.played[0].roll;
    for (size_t i = 1; i < n; ++i) {
      times[i] = camera.played[i].frame / rate;
      yaws[i] = yaws[i - 1] + std::remainder(static_cast<double>(camera.played[i].yaw) - yaws[i - 1], kTurn);
      rolls[i] = rolls[i - 1] + std::remainder(static_cast<double>(camera.played[i].roll) - rolls[i - 1], kTurn);
    }
    size_t lo = 0, hi = 0;
    for (size_t i = 0; i < n; ++i) {
      const double ti = times[i];
      if (cuts[i]) lo = hi = i;
      while (lo < i && ti - times[lo] > radius) ++lo;
      if (hi < i) hi = i;
      while (hi + 1 < n && !cuts[hi + 1] && times[hi + 1] - ti <= radius) ++hi;
      double wsum = 0, px = 0, py = 0, pz = 0, yw = 0, pt = 0, rl = 0, lf = 0;
      for (size_t j = lo; j <= hi; ++j) {
        const double dt = times[j] - ti;
        const double w = std::exp(-dt * dt * inv2s2);
        wsum += w;
        px += w * camera.played[j].position[0];
        py += w * camera.played[j].position[1];
        pz += w * camera.played[j].position[2];
        yw += w * yaws[j];
        pt += w * camera.played[j].pitch;
        rl += w * rolls[j];
        lf += w * std::log(std::max(1.0, static_cast<double>(camera.played[j].fov)));
      }
      FlyPose pose;
      pose.position[0] = static_cast<float>(px / wsum);
      pose.position[1] = static_cast<float>(py / wsum);
      pose.position[2] = static_cast<float>(pz / wsum);
      pose.yaw = static_cast<float>(std::remainder(yw / wsum, kTurn));
      pose.pitch = static_cast<float>(pt / wsum);
      pose.roll = static_cast<float>(std::remainder(rl / wsum, kTurn));
      const float fov = static_cast<float>(std::exp(lf / wsum));
      path.Set(static_cast<float>(ti), pose, fov, leaves(i));
    }
    return path;
  }
  const size_t count = std::min(camera.keys.size(), camera.views.size());
  for (size_t i = 0; i < count; ++i) {
    const float time = static_cast<float>(camera.keys[i]) / rate;
    path.Set(time, PoseOf(camera.views[i]), camera.views[i].fov, camera.views[i].ease);
    BendKey(camera.views[i], CameraRig::Own, time, fps, &path);
  }
  return path;
}

bool FliesValue(CameraRig rig, ViewValue value) {
  if (rig == CameraRig::Own || value == ViewValue::Roll || value == ViewValue::Fov) return true;
  return rig == CameraRig::Watch && value <= ViewValue::Z;
}

void BendKey(const CameraView& view, CameraRig rig, float time, int fps, CameraPath* path) {
  const float rate = static_cast<float>(std::max(1, fps));
  for (int i = 0; i < kViewValueCount; ++i) {
    const ViewValue value = static_cast<ViewValue>(i);
    if (!view.bends[i].bent() || !FliesValue(rig, value)) continue;
    KeyBend bend = view.bends[i];
    bend.in_slope *= rate;
    bend.out_slope *= rate;
    path->Bend(time, value, bend);
  }
}

bool BentCameraAt(const Item& camera, int frame) {
  const auto after = std::upper_bound(camera.keys.begin(), camera.keys.end(), frame);
  if (after == camera.keys.begin() || after == camera.keys.end() || camera.views.size() != camera.keys.size()) return false;
  const size_t i = static_cast<size_t>(after - camera.keys.begin());
  if (camera.keys[i - 1] == frame || camera.views[i - 1].ease == KeyEase::Hold) return false;
  for (int k = 0; k < kViewValueCount; ++k) {
    if (camera.views[i - 1].bends[k].out_reach > 0 || camera.views[i].bends[k].in_reach > 0) return true;
  }
  return false;
}

bool InsertCameraKey(Item* camera, int frame, int fps) {
  if (camera->kind != ItemKind::Camera || IsPlayerView(*camera)) return false;
  const size_t count = std::min(camera->keys.size(), camera->views.size());
  if (count < 2 || frame <= camera->keys.front() || frame >= camera->keys[count - 1]) return false;
  size_t i = 0;
  while (i + 2 < count && frame >= camera->keys[i + 1]) ++i;
  if (camera->keys[i] == frame) return false;
  const float rate = static_cast<float>(std::max(1, fps));
  const CameraPath path = PathOf(*camera, fps);
  if (path.size() != count) return false;
  FlyPose pose;
  float fov = 0;
  if (!path.OnCurve(static_cast<float>(frame) / rate, &pose, &fov)) return false;
  CameraView view = ViewOf(pose, fov);
  CameraView& before = camera->views[i];
  CameraView& after = camera->views[i + 1];
  if (before.ease == KeyEase::Hold || before.ease == KeyEase::Linear) view.ease = before.ease;   // what is cut stays straight
  for (int k = 0; k < kViewValueCount; ++k) {
    const ViewValue value = static_cast<ViewValue>(k);
    if (!path.BentAfter(i, value)) continue;
    BendSpan left, right;
    CutBend(path.SpanAt(i, value), static_cast<double>(frame - camera->keys[i]) / rate, &left, &right);
    before.bends[k].out_slope = static_cast<float>(left.out_slope / rate);
    before.bends[k].out_reach = static_cast<float>(left.out_reach);
    view.bends[k] = KeyBend{static_cast<float>(left.in_slope / rate), static_cast<float>(left.in_reach),
                            static_cast<float>(right.out_slope / rate), static_cast<float>(right.out_reach)};
    after.bends[k].in_slope = static_cast<float>(right.in_slope / rate);
    after.bends[k].in_reach = static_cast<float>(right.in_reach);
  }
  camera->keys.insert(camera->keys.begin() + static_cast<std::ptrdiff_t>(i) + 1, frame);
  camera->views.insert(camera->views.begin() + static_cast<std::ptrdiff_t>(i) + 1, view);
  return true;
}

}  // namespace gta6d
