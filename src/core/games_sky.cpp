#include "core/games_sky.h"

namespace gta6d {

float HourBefore::Step(bool by_film, float own, float asked, float clock) {
  const float had = comes_ >= 0 ? comes_ : clock;
  comes_ = -1;
  if (by_film) {
    if (plain_ >= 0 && !(persons_ && own < 0 && games_ >= 0)) return -1;
    persons_ = own >= 0;   // keys over an hour of the person's own: that one goes on after them
    if (!persons_ && games_ < 0) games_ = had;
    plain_ = persons_ ? had : games_;
    return -1;
  }
  if (plain_ >= 0) {
    if (asked < 0) asked = own >= 0 ? own : plain_;
    if (own < 0 && !persons_) games_ = -1;   // the game has it back
    plain_ = -1;
  } else if (asked >= 0 && own >= 0 && games_ < 0) {
    games_ = had;
  }
  return asked;
}

float HourBefore::Off() {
  const float back = plain_;
  *this = HourBefore();
  return back;
}

void WeatherBefore::Take(const SkyNow& sky, uint32_t next, uint32_t kept) {
  if (known()) return;
  sky_ = sky;
  next_ = next;
  kept_ = kept;
}

SkyNow WeatherBefore::Back(uint32_t kept_now) const {
  SkyNow back = sky_;
  if (kept_now != 0) {
    back.from = back.to = kept_now;
    back.blend = 0;
  }
  return back;
}

}  // namespace gta6d
