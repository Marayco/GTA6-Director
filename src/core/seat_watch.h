#pragma once

// Whether somebody the game has in a vehicle is off its seat, on the way out: the game counts them as in it until the whole
// move out is over, and they stand beside the vehicle by then. What they do from the moment they leave the seat on is done
// on foot (core/played_people.h OutAtTheSeat).

#include <array>
#include <cmath>

namespace gta6d {

// A place in a vehicle's own axes (across, along, up; metres): `vehicle` its origin in the film's axes, `turn` its nose up,
// its lean and its heading (radians).
inline std::array<float, 3> WithinVehicle(const float vehicle[3], const float turn[3], const float place[3]) {
  // As the game turns a vehicle: by its lean about the way it points, then by its pitch, then by its heading.
  const float x = place[0] - vehicle[0], y = vehicle[2] - place[2], z = place[1] - vehicle[1];
  const float ch = std::cos(turn[2]), sh = std::sin(turn[2]), cp = std::cos(turn[0]), sp = std::sin(turn[0]), cr = std::cos(turn[1]), sr = std::sin(turn[1]);
  const float across = x * ch + y * sh, level = y * ch - x * sh;
  const float along = level * cp + z * sp, over = z * cp - level * sp;
  return {across * cr - over * sr, along, across * sr + over * cr};
}

inline constexpr float kOffTheSeat = 0.15f;       // metres from where they sat
inline constexpr float kTurnedOffTheSeat = 0.26f; // radians, 15 degrees
// They sit where they have been for so long, seconds: at first, and once they were elsewhere before. The last step of a move
// out, with a hand on the door, is shorter than the second.
inline constexpr double kSitsAfter = 0.3;
inline constexpr double kSitsAgainAfter = 3.0;

class SeatWatch {
 public:
  // With each tick somebody is in the vehicle, `seat` the one the game has them on (-1: none), `at` where they are in its axes
  // and `heading` the way they face there. True when they are off the seat.
  bool Off(double seconds, int seat, const std::array<float, 3>& at, float heading) {
    if (seat < 0) {
      waits_ = false;
      return true;
    }
    if (seconds - last_ > kSitsAfter) waits_ = false;   // out of the vehicle since
    last_ = seconds;
    if (seat != seat_) {
      seat_ = seat;
      sat_ = waits_ = false;
    }
    const Place now{at, heading};
    if (sat_ && Near(now, sits_)) {
      waits_ = false;
      return false;
    }
    if (!waits_ || !Near(now, stays_)) {
      waits_ = true;
      stays_ = now;
      since_ = seconds;
    }
    if (seconds - since_ < (sat_ ? kSitsAgainAfter : kSitsAfter)) return sat_;
    sat_ = true;
    waits_ = false;
    sits_ = now;
    return false;
  }

 private:
  struct Place {
    std::array<float, 3> at{};
    float heading = 0;
  };
  static bool Near(const Place& a, const Place& b) {
    return std::hypot(a.at[0] - b.at[0], a.at[1] - b.at[1], a.at[2] - b.at[2]) <= kOffTheSeat &&
           std::fabs(std::remainder(a.heading - b.heading, 6.2831853f)) <= kTurnedOffTheSeat;
  }
  int seat_ = -1;
  bool sat_ = false, waits_ = false;   // `sits_` is known; they are elsewhere, since `since_` at `stays_`
  Place sits_, stays_;
  double since_ = 0, last_ = 0;
};

}  // namespace gta6d
