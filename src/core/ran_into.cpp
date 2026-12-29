#include "core/ran_into.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {

constexpr double kSpeedOver = 0.05;   // seconds before and after: a tick alone says little
constexpr double kNotSeen = 0.75;     // a gap as long as one that ends a track (core/recorded_scene.h kOtherMostGap)

// Where it was at that second; false when it was not seen around then.
bool PlaceThen(const std::vector<BodySample>& way, double seconds, float out[2]) {
  const auto after = std::lower_bound(way.begin(), way.end(), seconds, [](const BodySample& one, double at) { return one.seconds < at; });
  if (after == way.end() || (after == way.begin() && after->seconds > seconds)) return false;
  if (after == way.begin()) {
    out[0] = after->place[0];
    out[1] = after->place[2];
    return true;
  }
  const BodySample& a = *(after - 1);
  const double gap = after->seconds - a.seconds;
  if (gap > kNotSeen) return false;
  const float share = static_cast<float>(gap > 0 ? (seconds - a.seconds) / gap : 1.0);
  out[0] = a.place[0] + (after->place[0] - a.place[0]) * share;
  out[1] = a.place[2] + (after->place[2] - a.place[2]) * share;
  return true;
}

}  // namespace

float SpeedThen(const std::vector<BodySample>& way, double seconds) {
  if (way.size() < 2) return -1;
  // At its ends over what there is of it.
  const double from = std::max(way.front().seconds, seconds - kSpeedOver), until = std::min(way.back().seconds, seconds + kSpeedOver);
  float a[2], b[2];
  if (until - from < kSpeedOver * 0.5 || !PlaceThen(way, from, a) || !PlaceThen(way, until, b)) return -1;
  return std::hypot(b[0] - a[0], b[1] - a[1]) / static_cast<float>(until - from);
}

std::vector<Knock> KnocksOf(const std::vector<BodySample>& way) {
  std::vector<Knock> knocks;
  double next = -1e9;   // a long drive has a sample for each picture
  for (const BodySample& sample : way) {
    if (sample.seconds < next) continue;
    next = sample.seconds + kSpeedOver;
    const double until = sample.seconds + kKnockTakes;
    const float was = SpeedThen(way, sample.seconds), is = SpeedThen(way, until);
    if (was < 0 || is < 0 || !(std::fabs(is - was) > kKnocked)) continue;
    if (!knocks.empty() && sample.seconds <= knocks.back().until) knocks.back().until = until;
    else knocks.push_back({sample.seconds, until});
  }
  return knocks;
}

double HitAt(const std::vector<BodySample>& way, const std::vector<Knock>& knocks, const std::vector<BodySample>& other, float reach) {
  for (const Knock& knock : knocks) {
    auto at = std::lower_bound(other.begin(), other.end(), knock.from, [](const BodySample& one, double seconds) { return one.seconds < seconds; });
    for (; at != other.end() && at->seconds <= knock.until; ++at) {
      float mine[2];
      if (!PlaceThen(way, at->seconds, mine) || std::hypot(at->place[0] - mine[0], at->place[2] - mine[1]) > reach) continue;
      float least = 1e9f, most = -1;
      for (const double then : {at->seconds - kShovedWithin / 2, at->seconds, at->seconds + kShovedWithin / 2}) {
        const float speed = SpeedThen(other, then);
        if (speed < 0) continue;
        least = std::min(least, speed);
        most = std::max(most, speed);
      }
      if (most - least > kShoved) return at->seconds;
    }
  }
  return -1;
}

void KnockWatch::Add(double seconds, const float place[3]) {
  if (!way_.empty() && !(seconds > way_.back().seconds)) return;
  BodySample now;
  now.seconds = seconds;
  now.place = {place[0], place[1], place[2]};
  way_.push_back(now);
  constexpr double kKept = kKnockTakes + 4 * kSpeedOver;
  while (seconds - way_.front().seconds > kKept) way_.erase(way_.begin());
  const float was = SpeedThen(way_, seconds - kKnockTakes), is = SpeedThen(way_, seconds);
  if (was >= 0 && is >= 0 && std::fabs(is - was) > kKnocked) knocked_ = seconds;
}

}  // namespace gta6d
