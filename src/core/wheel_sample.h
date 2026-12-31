#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
namespace gta6d {
// The wheels a sample holds; a vehicle with fewer (a motorcycle) has none for the rest, one with more is not sampled.
inline constexpr int kSampledWheels = 4;
inline constexpr bool WheelsFit(int count) { return count >= 1 && count <= kSampledWheels; }
struct WheelSample {
  float time = 0;
  float omega[kSampledWheels] = {};
  bool valid = false;
};
// How the driven wheels turn on the spot under a car that burns its tires, over what the road turns them. A car that is put where the
// film has it rolls every wheel by the way it goes, which in a burnout is next to none: its wheels stood still in their own smoke.
class WheelSlip {
 public:
  static constexpr float kBurns = 42.0f;   // rad/s: a rim as the eye has it in one, about 50 km/h of tread
  static constexpr float kComes = 160.0f, kGoes = 120.0f;   // ... and how much of that in a second
  static constexpr double kJumped = 0.25;  // seconds of film in one step: the playhead was put elsewhere
  void Step(bool burns, double seconds) {
    const float wanted = burns ? kBurns : 0.0f;
    if (seconds < 0 || seconds > kJumped) {
      rate_ = wanted;
      return;
    }
    const float dt = static_cast<float>(seconds), was = rate_;
    rate_ = burns ? std::min(wanted, rate_ + kComes * dt) : std::max(wanted, rate_ - kGoes * dt);
    turned_ = std::remainder(turned_ + (was + rate_) * 0.5f * dt, 6.28318531f);
  }
  float rate() const { return rate_; }       // rad/s, forward
  float turned() const { return turned_; }   // since it began: it stays when that is over, or the wheel would jump back

 private:
  float rate_ = 0, turned_ = 0;
};
// Whether wheel `i` of `count`, which go from the front to the rear, is one of those: the rear half.
inline constexpr bool SlipsInABurnout(int i, int count) { return i >= count / 2; }

inline WheelSample WheelAt(const std::vector<WheelSample>& keys, float time) {
  auto b = std::lower_bound(keys.begin(), keys.end(), time, [](const WheelSample& w, float t){ return w.time < t; });
  if (b != keys.end() && b->time == time) return *b;
  if (b == keys.begin() || b == keys.end()) return {};
  auto a = b - 1;
  const float span = b->time - a->time;
  if (!(span > 0 && span < .2f)) return {};
  WheelSample w = *a;
  w.time = time;
  for (int i=0; i<kSampledWheels; ++i) w.omega[i] += (b->omega[i]-a->omega[i]) * ((time-a->time)/span);
  return w;
}
}
