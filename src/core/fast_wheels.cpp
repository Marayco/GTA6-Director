#include "core/fast_wheels.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {

constexpr double kDegrees = 57.29577951308232;

double TravelAt(const DriveTrack& track, double frame) {
  const double last = static_cast<double>(track.travel.size()) - 1;
  const double at = std::clamp(frame, 0.0, last);
  const size_t k = static_cast<size_t>(at);
  if (k + 1 >= track.travel.size()) return track.travel.back();
  return track.travel[k] + (static_cast<double>(track.travel[k + 1]) - track.travel[k]) * (at - static_cast<double>(k));
}

bool Seen(const DriveTrack& track, const WheelPicture& picture) {
  if (track.poses.empty()) return false;
  const size_t k = static_cast<size_t>(std::clamp(picture.frame, 0.0, static_cast<double>(track.poses.size() - 1)));
  double far2 = 0, ahead = 0, to[3] = {};
  for (int i = 0; i < 3; ++i) {
    to[i] = static_cast<double>(track.poses[k].position[i]) - picture.eye[i];
    far2 += to[i] * to[i];
    ahead += to[i] * picture.looks[i];
  }
  // From in it, on it, or right before or behind it none of its own wheels is seen turning: a scene in a bus took four times as long.
  constexpr double kBeside = 1.4, kAlong = 7.0, kOver = 4.0;   // metres from its middle
  const double s = std::sin(track.poses[k].heading), c = std::cos(track.poses[k].heading);
  if (std::fabs(to[0] * c - to[2] * s) < kBeside && std::fabs(to[0] * s + to[2] * c) < kAlong && std::fabs(to[1]) < kOver) return false;
  // Wholly behind the lens.
  if ((picture.looks[0] != 0 || picture.looks[1] != 0 || picture.looks[2] != 0) && ahead < -kAlong) return false;
  const double half = std::tan(std::clamp(static_cast<double>(picture.fov), 2.0, 150.0) / 2 / kDegrees);
  const double reach = kWheelsSeen * std::tan(25.0 / kDegrees) / half;
  return far2 <= reach * reach;
}

}  // namespace

double SlipAt(const DriveTrack& track, double frame) {
  const double rate = std::max(1, track.fps);
  double metres = 0;
  if (track.wheels.empty()) {
    for (size_t k = 0; k < track.burnout_frames.size() && track.burnout_frames[k] < frame; k += 2) {
      const double until = k + 1 < track.burnout_frames.size() ? std::min(frame, track.burnout_frames[k + 1]) : frame;
      metres += std::max(0.0, until - track.burnout_frames[k]) / rate * WheelSlip::kBurns * kWheelRadius;
    }
    return metres;
  }
  if (track.travel.empty()) return 0;
  const auto most = [](const WheelSample& is) {
    float omega = 0;
    for (const float one : is.omega) omega = std::max(omega, std::fabs(one));
    return static_cast<double>(omega) * kWheelRadius;
  };
  for (size_t k = 1; k < track.wheels.size() && track.wheels[k - 1].time * rate < frame; ++k) {
    const WheelSample &a = track.wheels[k - 1], &b = track.wheels[k];
    const double seconds = std::min<double>(b.time, frame / rate) - a.time;
    if (!a.valid || !b.valid || !(seconds > 0) || b.time - a.time > 0.2f) continue;
    const double road = std::fabs(TravelAt(track, (a.time + seconds) * rate) - TravelAt(track, a.time * rate));
    metres += std::max(0.0, (most(a) + most(b)) / 2 * seconds - road);
  }
  return metres;
}

float WheelTurn(const DriveTrack& track, double from, double to) {
  if (track.travel.size() < 2 || !(to > from)) return 0;
  const double metres = std::fabs(TravelAt(track, to) - TravelAt(track, from));
  const double slips = SlipAt(track, to) - SlipAt(track, from);
  const double seconds = (to - from) / std::max(1, track.fps);
  if (!std::isfinite(metres) || metres > kWheelsFastest * seconds) return 0;
  return static_cast<float>((metres + slips) / kWheelRadius * kDegrees);
}

std::vector<char> OpenForWheels(const std::vector<WheelPicture>& pictures, const std::vector<WheelsOf>& vehicles) {
  std::vector<char> open(pictures.size(), 0);
  for (size_t begins = 0; begins < pictures.size();) {
    size_t ends = begins + 1;
    while (ends < pictures.size() && !pictures[ends].cuts) ++ends;
    bool fast = false;
    for (size_t i = begins; i < ends && !fast; ++i) {
      for (const WheelsOf& one : vehicles) {
        if (!one.track || one.track->FliesAt(pictures[i].frame)) continue;
        if (WheelTurn(*one.track, pictures[i].frame, pictures[i].next) <= kWheelTurnSeen) continue;
        if ((one.away && IsAway(*one.away, pictures[i].frame)) || !Seen(*one.track, pictures[i])) continue;
        fast = true;
        break;
      }
    }
    if (fast) std::fill(open.begin() + static_cast<std::ptrdiff_t>(begins), open.begin() + static_cast<std::ptrdiff_t>(ends), char{1});
    begins = ends;
  }
  return open;
}

}  // namespace gta6d
