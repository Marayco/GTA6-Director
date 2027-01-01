#pragma once

// Actual world wind & moving gust-field state recorded from rage::phWind (direction, speed,
// strength, base/gust/smoothed air velocities, wrapped 3D moving gust-field position, gust wave
// envelope, and wind phase clock). Stored against the recording timeline and smoothly interpolated
// during playback, scrubbing, slow motion, pause/freeze, and video export. Pure core logic.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/film.h"

namespace gta6d {

// rage::phWind wraps m_airFieldPos modulo 12600.0f on each axis (game+0x061806C0 in 1.0.2.1).
inline constexpr float kWindFieldWrap = 12600.0f;

struct WindNow {
  bool valid = false;
  float time = 0.0f;                // phWind +0x008 (drives shader/cloth/foliage wind phase)
  float speed = 0.0f;               // phWind +0x0B0 (base speed, m/s)
  float strength = 0.0f;            // phWind +0x0A0 (normalized global strength)
  float base_dir[3] = {0, 0, 0};    // phWind +0x080 (unit horizontal wind direction)
  float base_vel[3] = {0, 0, 0};    // phWind +0x170 (global base air velocity)
  float gust_vel[3] = {0, 0, 0};    // phWind +0x180 (instantaneous gust velocity)
  float smooth_vel[3] = {0, 0, 0};  // phWind +0x190 (smoothed effective air velocity)
  float field_pos[3] = {0, 0, 0};   // phWind +0x1A0 (3D moving gust-field position, mod 12600)
  float gust_wave[4] = {0, 0, 0, 0};  // phWind +0x1F0 (gust timer, strength, phase, envelope)
};

struct WindSample {
  double seconds = 0.0;
  WindNow wind;
};

struct RecordedWind {
  std::vector<WindSample> samples;
  bool empty() const { return samples.empty(); }
};

// Delta-thinned timeline recorder for live phWind state (~10 Hz or on notable gust changes).
class WindLog {
 public:
  static constexpr double kMinInterval = 0.1;  // ~10 Hz max sample rate
  static constexpr double kMaxInterval = 0.5;  // force periodic keyframe for smooth gust phase
  static constexpr size_t kMost = 36000;

  void Look(double seconds, const WindNow& now);
  void PruneBefore(double cutoff_s);
  RecordedWind Kept() const;
  bool seen() const { return !samples_.empty(); }
  size_t count() const { return samples_.size(); }
  const WindNow& last() const { return last_.wind; }
  void Clear() { *this = WindLog{}; }

 private:
  std::vector<WindSample> samples_;
  WindSample last_{};
  bool has_last_ = false;
};

// Rebases recorded wind timestamps so they start at `seconds`.
void StartLater(RecordedWind* wind, double seconds);

// Converts recorded wind samples to frame-indexed WorldWind keys (frame 0 = recording start).
WorldWind WindOfTake(const RecordedWind& wind, int fps, int by);

int WindBy(const Shot& shot, const WorldWind& wind);
bool HasWind(const Shot& shot, const WorldWind& wind);
bool WindsMeet(const WorldWind& a, const WorldWind& b);

// Smoothly interpolates recorded wind & moving gust-field state at `frame` (fractional frames
// supported for slow motion, scrubbing, and multi-sample motion-blur export).
WindNow WindAt(const Shot& shot, double frame);

// Trims WorldWind tracks to [first, end) and shifts frames so `first` becomes 0.
void TrimWinds(Shot* shot, int first, int end);

// Shortest-path modular interpolation across a periodic boundary `period` (e.g. 12600.0f).
float WrapLerp(float a, float b, float t, float period);

// Compact human-readable diagnostic summary of a WindNow sample.
std::string WindText(const WindNow& wind);

}  // namespace gta6d
