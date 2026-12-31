#include "core/puffs.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {
constexpr double kMuzzleSmokes = 0.42, kTrailHangs = 0.48, kDustEmits = 0.85;   // seconds
}  // namespace

void RoundPuffs(const Landed& way, int key, double seconds, std::vector<Puff>* out) {
  if (way.flight.size() < 2 || seconds < 0) return;
  const FlightKey& first = way.flight.front();
  const float air = way.flight.back().after;
  if (seconds < kMuzzleSmokes) {
    Puff& muzzle = out->emplace_back();
    muzzle.key = key;
    muzzle.kind = PuffKind::MuzzleSmoke;
    std::copy_n(first.at, 3, muzzle.at);
    // Just beyond the hand, where the launcher's barrel opens.
    const FlightKey& next = way.flight[1];
    const float along[3] = {next.at[0] - first.at[0], next.at[1] - first.at[1], next.at[2] - first.at[2]};
    const float step = std::sqrt(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]);
    const float off = 0.55f + 0.75f * static_cast<float>(seconds);
    for (int k = 0; k < 3 && step > 0.001f; ++k) muzzle.at[k] += along[k] / step * off;
    muzzle.scale = 0.75f;
  }
  // Live grenade-launcher trail riding on the canister itself while it is in the air.
  if (seconds <= air) {
    Puff live;
    float turn[3];
    if (FlightAt(way, static_cast<float>(seconds), live.at, turn)) {
      live.key = key + 1;
      live.kind = PuffKind::RoundTrail;
      live.scale = 1.8f;
      out->push_back(live);
    }
  }
  // Lingering smoke wisps dropped along the arc behind the round.
  constexpr int kTrailWisps = 6;
  for (int i = 0; i < kTrailWisps; ++i) {
    const float then = air * (0.08f + 0.76f * static_cast<float>(i) / static_cast<float>(kTrailWisps - 1));
    const double age = seconds - then;
    if (age < 0 || age > kTrailHangs) continue;
    Puff one;
    float turn[3];
    if (!FlightAt(way, then, one.at, turn)) continue;
    one.key = key + 2 + i;
    one.kind = PuffKind::MuzzleSmoke;
    one.at[1] += 0.25f * static_cast<float>(age);
    one.scale = 0.42f;
    out->push_back(one);
  }
}

void FrontDust(const Front& front, int key, double seconds, std::vector<Puff>* out) {
  if (seconds < 0 || seconds > kDustEmits) return;
  const float hit = std::max(0.01f, std::hypot(front.push[0], front.push[2])), t = static_cast<float>(seconds);
  const float gone = std::min(hit, 12.0f) * 0.28f * (1.0f - std::exp(-3.5f * t));
  constexpr int kClouds = kFrontPuffs;
  for (int i = 0; i < kClouds; ++i) {
    const float place = 2.0f * static_cast<float>(i) / static_cast<float>(kClouds - 1) - 1.0f;
    Puff& one = out->emplace_back();
    one.key = key + i;
    one.kind = PuffKind::Dust;
    const float ahead = 0.9f + gone * (1.0f - 0.35f * std::fabs(place));
    one.at[0] = front.middle[0] + front.along[0] * place * front.half * (1.0f + 0.2f * t) + front.push[0] / hit * ahead;
    one.at[1] = front.middle[1] + ((i % 2 == 0) ? 1.0f : 2.5f) + 0.35f * t;
    one.at[2] = front.middle[2] + front.along[1] * place * front.half * (1.0f + 0.2f * t) + front.push[2] / hit * ahead;
    one.scale = (i % 2 == 0) ? 2.3f : 1.9f;
  }
}

}  // namespace gta6d
