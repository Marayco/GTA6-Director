#pragma once
#include <algorithm>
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
