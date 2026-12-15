#include "core/night.h"

#include <algorithm>

namespace gta6d {

LightWrites NightComes(Night* night, float shift_now) {
  if (!night->on) night->shift_before = shift_now;
  night->on = true;
  LightWrites writes;
  writes.sun = false;
  writes.shift = std::max(kLeastShift, night->shift_before + kNightShift);
  return writes;
}

LightWrites DayComes(Night* night, float shift_now) {
  LightWrites writes;
  writes.sun = true;
  writes.shift = night->on ? night->shift_before : shift_now;
  *night = Night{};
  return writes;
}

bool IsNight(bool sun_on, const Night& night) { return night.on && !sun_on; }

}  // namespace gta6d
