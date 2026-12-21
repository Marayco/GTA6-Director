#pragma once

#include <cmath>

namespace gta6d {

// Only the badge moves. Its number always comes from the displayed lens.
struct PhoneZoomUi {
  struct Motion { float x = 0, velocity = 0; };
  Motion current, previous;
  double last = -1, interval = 0;
  bool exporting = false;

  float Update(float zoom, double time, bool render) {
    const int tenths = static_cast<int>(std::round(zoom * 10));
    const float target = tenths < 10 ? 0.f : tenths < 20 ? 1.f : tenths < 30 ? 2.f : 3.f;
    if (last < 0 || time < last || time - last > 0.4 || exporting != render) {
      previous = current = {target, 0};
      interval = 0;
    } else if (time > last) {
      previous = current;
      interval = time - last;
    }
    last = time;
    exporting = render;
    // Exact critically damped step. Repeated presents for one export frame
    // recompute from the same starting point as its camera settles.
    if (interval == 0) return (current = {target, 0}).x;
    constexpr float rate = 31.f;
    const float dt = static_cast<float>(interval);
    const float decay = std::exp(-rate * dt);
    const float offset = previous.x - target;
    const float slope = previous.velocity + rate * offset;
    current.x = target + (offset + dt * slope) * decay;
    current.velocity = (previous.velocity - rate * dt * slope) * decay;
    return current.x;
  }
};

}  // namespace gta6d
