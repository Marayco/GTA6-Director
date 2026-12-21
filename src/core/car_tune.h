#pragma once

#include <algorithm>

namespace gta6d {

struct CarTune {
  int grip = 100;
  int flames = 0;  // off, shift, backfire
  int size = 100;
  int interval = 320;
  int colour = 0;  // stock, amber, blue, violet, green

  int smoke_boost = 0;  // Extra world particles during playback. Zero leaves the game's smoke alone.

  static constexpr int kMaxSmokeTail = 120;
  int smoke_tail = 25;  // tenths of a second, in film time
  int smoke_light = 0;  // local illumination, 0 for natural light

  float SmokeTail(double age) const {
    const double life = std::clamp(smoke_tail, 0, kMaxSmokeTail) * .1;
    if (!(age >= 0 && age < life)) return 0;
    const float t = static_cast<float>(age / life);
    return 1.f - t*t*(3.f - 2.f*t);
  }

  float SmokeStrength(bool burnout, float lateral_speed) const {
    const float slip = burnout ? 1.f : std::clamp((lateral_speed - 2.f) / 4.f, 0.f, 1.f);
    return std::clamp(smoke_boost, 0, 100) * .01f * slip;
  }

  // This build has no tire coefficient setter. Change wheel loading
  // using a bounded local vertical impulse, only while grounded.
  float LoadImpulse(float speed, float seconds) const {
    const float ramp = std::clamp(speed / 14.f, 0.f, 1.f);
    return (100 - std::clamp(grip, 45, 150)) * .0981f * ramp * ramp * std::clamp(seconds, 0.f, .08f);
  }
};

}  // namespace gta6d
