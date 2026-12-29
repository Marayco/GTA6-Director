#include "core/view_cuts.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {

float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

constexpr float kLeastStep = 1.0f;       // metres
constexpr double kLeastSpeed = 30.0;     // metres a second, over what follows
constexpr double kTimesFaster = 4.0;     // than before and after

// A cut need not go far: from one side of somebody to the other the camera moves half a metre and turns by 90 degrees or more.
// Counted in 119 recorded views: 52 such steps, all but a few from rest to rest. The lens alone is no sign of one: a jolt
// throws it open by a sixth in one step, with 4 degrees of turn, and lets it fall back within half a second, and aiming takes
// as much in a long tick. The one cut there that only the lens tells turned by 9.
constexpr double kLeastTurn = 0.1745329;   // radians, 10 degrees
constexpr double kSlowTurn = 0.2094395;    // a second, 12 degrees: how fast a camera at rest is taken to turn
constexpr double kLeastZoom = 0.1133287;   // of the lens's logarithm, 12 percent
constexpr double kSlowZoom = 0.08;         // a second
constexpr double kTurnWithZoom = 0.1047198;   // radians, 6 degrees
constexpr double kTimesTheFaster = 6.0;    // than the faster of the two steps beside it: the first or last of a fast turn is no cut

// The angle between where two views look: their headings may be counted a turn apart, and mean little for one that looks down.
double Turned(const PlayedView& a, const PlayedView& b) {
  const double up = a.pitch, up_after = b.pitch, across = std::cos(static_cast<double>(a.yaw) - b.yaw);
  return std::acos(std::clamp(std::sin(up) * std::sin(up_after) + std::cos(up) * std::cos(up_after) * across, -1.0, 1.0));
}
double Zoomed(const PlayedView& a, const PlayedView& b) {
  return std::fabs(std::log(std::max(1.0, static_cast<double>(b.fov)) / std::max(1.0, static_cast<double>(a.fov))));
}

}  // namespace

std::vector<bool> CutsInto(const std::vector<PlayedView>& played, double rate) {
  std::vector<bool> cuts(played.size(), false);
  const auto passed = [&](size_t i) { return std::max(1e-4, (played[i].frame - played[i - 1].frame) / rate); };
  const auto speed = [&](size_t i) {   // to the moment `i`
    if (i == 0 || i >= played.size()) return 0.0;
    return static_cast<double>(Apart(played[i].position, played[i - 1].position)) / passed(i);
  };
  const auto leaps = [&](size_t i, double (*off)(const PlayedView&, const PlayedView&), double least, double slow) {
    const auto rate_to = [&](size_t k) { return k == 0 || k >= played.size() ? 0.0 : off(played[k - 1], played[k]) / passed(k); };
    return off(played[i - 1], played[i]) > least && rate_to(i) > kTimesTheFaster * std::max({slow, rate_to(i - 1), rate_to(i + 1)});
  };
  for (size_t i = 1; i < played.size(); ++i) {
    cuts[i] = leaps(i, Turned, kLeastTurn, kSlowTurn) ||
              (Turned(played[i - 1], played[i]) > kTurnWithZoom && leaps(i, Zoomed, kLeastZoom, kSlowZoom));
    if (Apart(played[i].position, played[i - 1].position) < kLeastStep) continue;
    // Beside another cut it is the other side that says how fast it moves.
    const double before = i > 1 ? speed(i - 1) : speed(i + 1), after = i + 1 < played.size() ? speed(i + 1) : before;
    cuts[i] = cuts[i] || speed(i) > kLeastSpeed + kTimesFaster * std::min(before, after);
  }
  return cuts;
}

bool NextFarCut(const CameraPath& path, float from, float until, float apart, float place[3], float* at) {
  const std::vector<PathKey>& keys = path.keys();
  auto key = std::upper_bound(keys.begin(), keys.end(), from, [](float time, const PathKey& one) { return time < one.time; });
  if (key == keys.begin() && key != keys.end()) ++key;
  for (; key != keys.end() && key->time <= until; ++key) {
    const PathKey& before = *(key - 1);
    if (before.ease != KeyEase::Hold || Apart(before.pose.position, key->pose.position) < apart) continue;
    for (int i = 0; i < 3; ++i) place[i] = key->pose.position[i];
    *at = key->time;
    return true;
  }
  return false;
}

bool CutsTo(const CameraPath& path, double shown, double now, bool ran) {
  if (shown < 0 || !ran) return true;
  float place[3] = {}, at = 0;
  return NextFarCut(path, static_cast<float>(shown), static_cast<float>(now), 0.0f, place, &at);
}

}  // namespace gta6d
