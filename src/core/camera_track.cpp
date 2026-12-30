#include "core/camera_track.h"
#include "core/fly_camera.h"
#include "core/view_cuts.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace gta6d {
namespace {

// Tabulated exp(-u) on [0, kExpLutMax] for Gaussian camera path smoothing (max linear-interpolation error ~3e-6).
constexpr size_t kExpLutSize = 1024;
constexpr double kExpLutMax = 5.125;
constexpr double kExpLutScale = static_cast<double>(kExpLutSize) / kExpLutMax;

const std::array<double, kExpLutSize + 1>& ExpLut() {
  static const std::array<double, kExpLutSize + 1> lut = [] {
    std::array<double, kExpLutSize + 1> t{};
    for (size_t i = 0; i <= kExpLutSize; ++i) {
      t[i] = std::exp(-static_cast<double>(i) * (kExpLutMax / static_cast<double>(kExpLutSize)));
    }
    return t;
  }();
  return lut;
}

inline double FastExpNeg(double u, const double* lut) {
  const double pos = u * kExpLutScale;
  const size_t idx = static_cast<size_t>(pos);
  const double frac = pos - static_cast<double>(idx);
  return lut[idx] + frac * (lut[idx + 1] - lut[idx]);
}

}  // namespace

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
    std::vector<double> times(n), yaws(n), rolls(n), log_fov(n);
    times[0] = camera.played[0].frame / rate;
    yaws[0] = camera.played[0].yaw;
    rolls[0] = camera.played[0].roll;
    log_fov[0] = std::log(std::max(1.0, static_cast<double>(camera.played[0].fov)));
    for (size_t i = 1; i < n; ++i) {
      times[i] = camera.played[i].frame / rate;
      yaws[i] = yaws[i - 1] + std::remainder(static_cast<double>(camera.played[i].yaw) - yaws[i - 1], kTurn);
      rolls[i] = rolls[i - 1] + std::remainder(static_cast<double>(camera.played[i].roll) - rolls[i - 1], kTurn);
      log_fov[i] = std::log(std::max(1.0, static_cast<double>(camera.played[i].fov)));
    }
    const PlayedView* const played = camera.played.data();
    const double* const exp_lut = ExpLut().data();
    const auto emit_sample = [&](size_t i, double wsum, double px, double py, double pz, double yw, double pt,
                                 double rl, double lf) {
      const double inv_w = 1.0 / wsum;
      FlyPose pose;
      pose.position[0] = static_cast<float>(px * inv_w);
      pose.position[1] = static_cast<float>(py * inv_w);
      pose.position[2] = static_cast<float>(pz * inv_w);
      pose.yaw = static_cast<float>(std::remainder(yw * inv_w, kTurn));
      pose.pitch = static_cast<float>(pt * inv_w);
      pose.roll = static_cast<float>(std::remainder(rl * inv_w, kTurn));
      const float fov = static_cast<float>(std::exp(lf * inv_w));
      path.Set(static_cast<float>(times[i]), pose, fov, leaves(i));
    };

    // Process each non-cut segment independently. Uniform-rate segments use an exact precomputed symmetric
    // Gaussian weight table (folding pairs i-k and i+k); non-uniform segments use the precomputed exp(-u)
    // LUT and early exit when dt^2 / (2*sigma^2) exceeds the cutoff.
    size_t seg_start = 0;
    while (seg_start < n) {
      size_t seg_end = seg_start + 1;
      while (seg_end < n && !cuts[seg_end]) ++seg_end;
      const size_t seg_len = seg_end - seg_start;

      bool uniform = seg_len >= 3;
      const double dt_step = uniform ? (times[seg_start + 1] - times[seg_start]) : 0.0;
      if (uniform && dt_step > 1e-6) {
        const double tol = 1e-5 * dt_step;
        for (size_t k = seg_start + 2; k < seg_end; ++k) {
          if (std::fabs((times[k] - times[k - 1]) - dt_step) > tol) {
            uniform = false;
            break;
          }
        }
      } else {
        uniform = false;
      }

      if (uniform) {
        const size_t half = std::min(seg_len - 1, static_cast<size_t>(std::floor(radius / dt_step + 1e-9)));
        std::vector<double> weights(half + 1);
        weights[0] = 1.0;
        for (size_t k = 1; k <= half; ++k) {
          const double dt = static_cast<double>(k) * dt_step;
          weights[k] = std::exp(-dt * dt * inv2s2);
        }
        for (size_t i = seg_start; i < seg_end; ++i) {
          const size_t left = std::min(half, i - seg_start);
          const size_t right = std::min(half, seg_end - 1 - i);
          const size_t sym = std::min(left, right);
          double wsum = 1.0;
          double px = played[i].position[0];
          double py = played[i].position[1];
          double pz = played[i].position[2];
          double yw = yaws[i];
          double pt = played[i].pitch;
          double rl = rolls[i];
          double lf = log_fov[i];
          for (size_t k = 1; k <= sym; ++k) {
            const double w = weights[k];
            const size_t a = i - k;
            const size_t b = i + k;
            wsum += 2.0 * w;
            px += w * (static_cast<double>(played[a].position[0]) + played[b].position[0]);
            py += w * (static_cast<double>(played[a].position[1]) + played[b].position[1]);
            pz += w * (static_cast<double>(played[a].position[2]) + played[b].position[2]);
            yw += w * (yaws[a] + yaws[b]);
            pt += w * (static_cast<double>(played[a].pitch) + played[b].pitch);
            rl += w * (rolls[a] + rolls[b]);
            lf += w * (log_fov[a] + log_fov[b]);
          }
          for (size_t k = sym + 1; k <= left; ++k) {
            const double w = weights[k];
            const size_t a = i - k;
            wsum += w;
            px += w * played[a].position[0];
            py += w * played[a].position[1];
            pz += w * played[a].position[2];
            yw += w * yaws[a];
            pt += w * played[a].pitch;
            rl += w * rolls[a];
            lf += w * log_fov[a];
          }
          for (size_t k = sym + 1; k <= right; ++k) {
            const double w = weights[k];
            const size_t b = i + k;
            wsum += w;
            px += w * played[b].position[0];
            py += w * played[b].position[1];
            pz += w * played[b].position[2];
            yw += w * yaws[b];
            pt += w * played[b].pitch;
            rl += w * rolls[b];
            lf += w * log_fov[b];
          }
          emit_sample(i, wsum, px, py, pz, yw, pt, rl, lf);
        }
      } else {
        size_t lo = seg_start, hi = seg_start;
        for (size_t i = seg_start; i < seg_end; ++i) {
          const double ti = times[i];
          while (lo < i && ti - times[lo] > radius) ++lo;
          if (hi < i) hi = i;
          while (hi + 1 < seg_end && times[hi + 1] - ti <= radius) ++hi;
          double wsum = 1.0;
          double px = played[i].position[0];
          double py = played[i].position[1];
          double pz = played[i].position[2];
          double yw = yaws[i];
          double pt = played[i].pitch;
          double rl = rolls[i];
          double lf = log_fov[i];
          for (size_t j = i; j-- > lo;) {
            const double dt = times[j] - ti;
            const double u = dt * dt * inv2s2;
            if (u >= kExpLutMax) break;
            const double w = FastExpNeg(u, exp_lut);
            wsum += w;
            px += w * played[j].position[0];
            py += w * played[j].position[1];
            pz += w * played[j].position[2];
            yw += w * yaws[j];
            pt += w * played[j].pitch;
            rl += w * rolls[j];
            lf += w * log_fov[j];
          }
          for (size_t j = i + 1; j <= hi; ++j) {
            const double dt = times[j] - ti;
            const double u = dt * dt * inv2s2;
            if (u >= kExpLutMax) break;
            const double w = FastExpNeg(u, exp_lut);
            wsum += w;
            px += w * played[j].position[0];
            py += w * played[j].position[1];
            pz += w * played[j].position[2];
            yw += w * yaws[j];
            pt += w * played[j].pitch;
            rl += w * rolls[j];
            lf += w * log_fov[j];
          }
          emit_sample(i, wsum, px, py, pz, yw, pt, rl, lf);
        }
      }
      seg_start = seg_end;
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
