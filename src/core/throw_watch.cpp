#include "core/throw_watch.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gta6d {
namespace {

constexpr size_t kMostFlightKeys = 240;
constexpr float kPi = 3.14159265358979323846f;

float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

float WrapRad(float d) {
  while (d > kPi) d -= 2.0f * kPi;
  while (d < -kPi) d += 2.0f * kPi;
  return d;
}

float TurnApart(const float a[3], const float b[3]) {
  return std::max({std::fabs(WrapRad(a[0] - b[0])), std::fabs(WrapRad(a[1] - b[1])), std::fabs(WrapRad(a[2] - b[2]))});
}

}  // namespace

bool FlightAt(const Landed& landed, float after, float at[3], float turn[3]) {
  const auto& keys = landed.flight;
  if (keys.empty()) return false;
  const float end = landed.after > 0.0f ? landed.after : keys.back().after;
  if (after < keys.front().after || after >= end) return false;
  if (keys.size() == 1 || after <= keys.front().after) {
    std::memcpy(at, keys.front().at, sizeof(float) * 3);
    std::memcpy(turn, keys.front().turn, sizeof(float) * 3);
    return true;
  }
  if (after >= keys.back().after) {
    std::memcpy(at, keys.back().at, sizeof(float) * 3);
    std::memcpy(turn, keys.back().turn, sizeof(float) * 3);
    return true;
  }
  const auto hi = std::lower_bound(keys.begin(), keys.end(), after, [](const FlightKey& k, float t) { return k.after < t; });
  if (hi == keys.begin()) {
    std::memcpy(at, hi->at, sizeof(float) * 3);
    std::memcpy(turn, hi->turn, sizeof(float) * 3);
    return true;
  }
  if (hi == keys.end()) {
    std::memcpy(at, keys.back().at, sizeof(float) * 3);
    std::memcpy(turn, keys.back().turn, sizeof(float) * 3);
    return true;
  }
  const FlightKey& a = *(hi - 1);
  const FlightKey& b = *hi;
  const float span = b.after - a.after;
  const float u = span > 1e-6f ? std::clamp((after - a.after) / span, 0.0f, 1.0f) : 0.0f;
  for (int i = 0; i < 3; ++i) {
    at[i] = a.at[i] + (b.at[i] - a.at[i]) * u;
    turn[i] = a.turn[i] + WrapRad(b.turn[i] - a.turn[i]) * u;
  }
  return true;
}

void ThrowWatch::GoesOff(const Blast& blast) {
  over_ = true;
  std::memcpy(landed_.at, blast.at, sizeof landed_.at);
  landed_.after = static_cast<float>(std::max(0.01, blast.seconds - thrown_));
  landed_.blast = blast.kind;
  if (!landed_.flight.empty() && landed_.flight.size() < kMostFlightKeys && landed_.after > landed_.flight.back().after + 0.005f) {
    FlightKey end;
    end.after = landed_.after;
    std::memcpy(end.at, last_, sizeof end.at);
    std::memcpy(end.turn, last_turn_, sizeof end.turn);
    landed_.flight.push_back(end);
  }
}

void ThrowWatch::Look(double seconds, const float* at, const Blast* blast, const float* turn) {
  if (over_) return;
  if (blast) {
    seen_ = true;
    GoesOff(*blast);
    return;
  }
  if (at) {
    lies_ = seen_ && Apart(at, last_) < kLiesStill;
    std::memcpy(last_, at, sizeof last_);
    if (turn) std::memcpy(last_turn_, turn, sizeof last_turn_);
    const float dt = static_cast<float>(std::max(0.0, seconds - thrown_));
    if (landed_.flight.empty() ||
        (landed_.flight.size() < kMostFlightKeys &&
         (Apart(at, landed_.flight.back().at) >= 0.02f || TurnApart(last_turn_, landed_.flight.back().turn) >= 0.05f ||
          dt - landed_.flight.back().after >= 0.25f))) {
      FlightKey key;
      key.after = dt;
      std::memcpy(key.at, at, sizeof key.at);
      std::memcpy(key.turn, last_turn_, sizeof key.turn);
      landed_.flight.push_back(key);
    }
    seen_ = true;
    gone_at_ = -1;
    if (seconds - thrown_ > kThrowFollowed) over_ = true;
    return;
  }
  if (!seen_) {
    over_ = seconds - thrown_ > kThrowComesWithin;
    return;
  }
  if (gone_at_ < 0) gone_at_ = seconds;
  if (seconds - gone_at_ <= kBlastWithin || seconds - thrown_ <= kFuseBurns) return;
  Blast unseen;
  unseen.seconds = gone_at_;
  std::memcpy(unseen.at, last_, sizeof last_);
  GoesOff(unseen);
}

}  // namespace gta6d
