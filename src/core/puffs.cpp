#include "core/puffs.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {
constexpr double kMuzzleSmokes = 0.45, kTrailHangs = 0.55, kDustRises = 0.9;   // seconds
}  // namespace

void RoundPuffs(const Landed& way, int key, double seconds, std::vector<Puff>* out) {
  if (way.flight.size() < 2 || seconds < 0) return;
  const FlightKey& first = way.flight.front();
  const float air = way.flight.back().after;
  if (seconds < kMuzzleSmokes) {
    Puff& muzzle = out->emplace_back();
    muzzle.key = key;
    std::copy_n(first.at, 3, muzzle.at);
    // A little before the hand, where the barrel ends.
    const FlightKey& next = way.flight[1];
    const float along[3] = {next.at[0] - first.at[0], next.at[1] - first.at[1], next.at[2] - first.at[2]};
    const float step = std::sqrt(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]);
    const float off = 0.45f + 0.8f * static_cast<float>(seconds);
    for (int k = 0; k < 3 && step > 0.001f; ++k) muzzle.at[k] += along[k] / step * off;
    muzzle.scale = 0.42f;
  }
  // The trail: each stands where the round has been, from when it was there.
  for (int i = 1; i < kRoundPuffs; ++i) {
    const float then = air * static_cast<float>(i) / kRoundPuffs;
    const double age = seconds - then;
    if (age < 0 || age > kTrailHangs) continue;
    Puff one;
    float turn[3];
    if (!FlightAt(way, then, one.at, turn)) continue;
    one.key = key + i;
    one.at[1] += 0.25f * static_cast<float>(age);
    one.scale = 0.30f;
    out->push_back(one);
  }
}

void FrontDust(const Front& front, int key, double seconds, std::vector<Puff>* out) {
  if (seconds < 0 || seconds > kDustRises) return;
  const float hit = std::max(0.01f, std::hypot(front.push[0], front.push[2])), t = static_cast<float>(seconds);
  const float gone = std::min(hit, 9.0f) * 0.35f * (1 - std::exp(-3.0f * t));
  for (int i = 0; i < kFrontPuffs; ++i) {
    const float place = 2.0f * static_cast<float>(i) / (kFrontPuffs - 1) - 1;
    Puff& one = out->emplace_back();
    one.key = key + i;
    const float ahead = gone * (1 - 0.4f * std::fabs(place)) + 0.2f;
    one.at[0] = front.middle[0] + front.along[0] * place * front.half * (1 + 0.3f * t) + front.push[0] / hit * ahead;
    one.at[1] = front.middle[1] + (i % 3 == 0 ? 0.15f : i % 3 == 1 ? 1.3f : 2.5f) + 0.3f * t;
    one.at[2] = front.middle[2] + front.along[1] * place * front.half * (1 + 0.3f * t) + front.push[2] / hit * ahead;
    one.scale = i % 3 == 0 ? 1.3f : 0.9f;
  }
}

}  // namespace gta6d
