#pragma once

// How fast a recorded helicopter's rotors turned, along its drive: 0 standing to 1 full speed. A run at one speed is two
// keys, its first and its last.

#include <cmath>
#include <vector>

namespace gta6d {

struct RotorKey {
  float time = 0;   // seconds on the drive's own clock (a track's: the scene's)
  float speed = 0;
};
inline constexpr float kRotorSame = 0.01f;

inline void AddRotorKey(std::vector<RotorKey>* keys, float time, float speed) {
  if (!(speed >= 0 && speed <= 1) || !(time >= 0) || (!keys->empty() && time <= keys->back().time)) return;
  const size_t n = keys->size();
  if (n >= 2 && (*keys)[n - 1].speed == (*keys)[n - 2].speed && std::fabs(speed - keys->back().speed) < kRotorSame) {
    keys->back().time = time;
    return;
  }
  // The first after one like it goes on at the very same speed, so that the next can be told to belong to the run.
  if (n >= 1 && std::fabs(speed - keys->back().speed) < kRotorSame) speed = keys->back().speed;
  keys->push_back({time, speed});
}

// -1 before the first key, after the last and without any.
inline float RotorAt(const std::vector<RotorKey>& keys, float time) {
  if (keys.empty() || time < keys.front().time || time > keys.back().time) return -1.0f;
  for (size_t i = 1; i < keys.size(); ++i) {
    if (time > keys[i].time) continue;
    const float span = keys[i].time - keys[i - 1].time;
    return span > 0 ? keys[i - 1].speed + (keys[i].speed - keys[i - 1].speed) * (time - keys[i - 1].time) / span : keys[i].speed;
  }
  return keys.back().speed;
}

}  // namespace gta6d
