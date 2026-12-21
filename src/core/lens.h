#pragma once

// The lens of the game's camera, in the Look page's terms.
//
// GTA VI's depth of field is a lens's: an aperture as an f-number and a focus distance in metres
// (measured in build 1.0.2.1). The film keeps a blur amount from 0 to 2 instead
// (core/look_track.h), the same number in every game the director runs in, so a film's keys mean a
// soft or a sharp picture and not one game's unit.

#include <algorithm>
#include <cmath>

namespace gta6d {

// An aperture so small that nothing is blurred at any focus distance: depth of field "off" for a
// camera that has had a lens (the game keeps the lens once a camera was given one).
inline constexpr float kSharpFNumber = 1000.0f;
// Below about f/1 the game's blur grows no further (f/0.5 and f/1 measured alike).
inline constexpr float kWidestFNumber = 0.7f;
// The blur amount that is f/1.4.
inline constexpr float kBlurOfFNumber = 1.4f;

// The f-number of a blur amount: 1 is f/1.4, 0.5 is f/2.8 (the Look page's own), 0.1 is f/14, and
// 0 is no blur at all. The blur circle of a lens goes with 1/N, so the amount is in proportion to
// what is seen.
inline float FNumberOfBlur(float blur) {
  if (!(blur > 0.02f)) return kSharpFNumber;
  return std::max(kWidestFNumber, kBlurOfFNumber / blur);
}

// A critically damped pull in optical power. At the chosen duration a step is 95% settled.
// Repeated script ticks on one film sample must not speed up a pull or creep during a pause.
struct FocusPull {
  double time = -1, power = 0, velocity = 0;
  float Sample(double seconds, float metres, float duration) {
    if (seconds < time || seconds - time > 0.5) power = velocity = 0;
    const double dt = seconds - time;
    time = seconds;
    if (!(metres >= 0.1f && metres <= 500.0f)) {
      velocity = 0;
    } else if (!power || !(duration > 0)) {
      power = 1.0 / metres;
      velocity = 0;
    } else if (dt > 0) {
      const double omega = 4.744 / duration;
      const double target = 1.0 / metres;
      const double difference = power - target;
      const double rate = velocity + omega * difference;
      const double decay = std::exp(-omega * dt);
      power = target + (difference + rate * dt) * decay;
      velocity = (velocity - rate * omega * dt) * decay;
    }
    return power > 0 ? static_cast<float>(1.0 / power) : 0.0f;
  }
};

}  // namespace gta6d
