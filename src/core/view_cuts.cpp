#include "core/view_cuts.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {

float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

constexpr float kLeastStep = 1.0f;       // metres
constexpr double kLeastSpeed = 30.0;     // metres a second, over what follows
constexpr double kTimesFaster = 4.0;     // than before and after

}  // namespace

std::vector<bool> CutsInto(const std::vector<PlayedView>& played, double rate) {
  std::vector<bool> cuts(played.size(), false);
  const auto speed = [&](size_t i) {   // to the moment `i`
    if (i == 0 || i >= played.size()) return 0.0;
    const double passed = std::max(1e-4, (played[i].frame - played[i - 1].frame) / rate);
    return static_cast<double>(Apart(played[i].position, played[i - 1].position)) / passed;
  };
  for (size_t i = 1; i < played.size(); ++i) {
    if (Apart(played[i].position, played[i - 1].position) < kLeastStep) continue;
    // Beside another cut it is the other side that says how fast it moves.
    const double before = i > 1 ? speed(i - 1) : speed(i + 1), after = i + 1 < played.size() ? speed(i + 1) : before;
    cuts[i] = speed(i) > kLeastSpeed + kTimesFaster * std::min(before, after);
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
