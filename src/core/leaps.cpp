#include "core/leaps.h"

#include <algorithm>
#include <cmath>

namespace gta6d {

std::vector<size_t> LeapsOf(const std::vector<WayPoint>& way, double gap) {
  std::vector<size_t> out;
  // How far it is to a point from the one before it, metres; below 0 when there is no step between them.
  const auto step = [&](size_t i) {
    const WayPoint& a = way[i - 1];
    const WayPoint& b = way[i];
    if (!a.placed || !b.placed || !(b.seconds > a.seconds) || b.seconds - a.seconds > gap) return -1.0;
    double far_off = 0;
    for (int k = 0; k < 3; ++k) far_off += (static_cast<double>(b.place[k]) - a.place[k]) * (static_cast<double>(b.place[k]) - a.place[k]);
    return std::sqrt(far_off);
  };
  const auto speed = [&](size_t i) {
    const double far_off = step(i);
    return far_off < 0 ? -1.0 : far_off / (way[i].seconds - way[i - 1].seconds);
  };
  for (size_t i = 1; i < way.size(); ++i) {
    if (!(step(i) > kLeapAtLeast)) continue;
    const double fast = speed(i);
    if (!(fast > kLeapFasterThan)) continue;
    double beside = -1;
    for (size_t j = i - 1; j > 0 && way[i - 1].seconds - way[j].seconds < kLeapBeside; --j) {
      const double other = speed(j);
      if (other < 0) break;
      beside = std::max(beside, other);
    }
    for (size_t j = i + 1; j < way.size() && way[j - 1].seconds - way[i].seconds < kLeapBeside; ++j) {
      const double other = speed(j);
      if (other < 0) break;
      beside = std::max(beside, other);
    }
    if (beside < 0 ? fast > kLeapAloneOver : fast >= kLeapTimes * beside) out.push_back(i);
  }
  return out;
}

}  // namespace gta6d
