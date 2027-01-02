#include "core/recorded_wind.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gta6d {
namespace {

bool Finite3(const float v[3]) {
  return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

bool Finite4(const float v[4]) {
  return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]) && std::isfinite(v[3]);
}

bool ValidWind(const WindNow& w) {
  return w.valid && std::isfinite(w.time) && std::isfinite(w.speed) && std::isfinite(w.strength) &&
         Finite3(w.base_dir) && Finite3(w.base_vel) && Finite3(w.gust_vel) && Finite3(w.smooth_vel) &&
         Finite3(w.field_pos) && Finite4(w.gust_wave);
}

float Dist3(const float a[3], const float b[3]) {
  const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}

float Lerp(float a, float b, float t) { return a + (b - a) * t; }

WindNow FromKey(const WindKey& k) {
  WindNow w;
  w.valid = true;
  w.time = k.time;
  w.speed = k.speed;
  w.strength = k.strength;
  for (int i = 0; i < 3; ++i) {
    w.base_dir[i] = k.base_dir[i];
    w.base_vel[i] = k.base_vel[i];
    w.gust_vel[i] = k.gust_vel[i];
    w.smooth_vel[i] = k.smooth_vel[i];
    w.field_pos[i] = k.field_pos[i];
  }
  for (int i = 0; i < 4; ++i) w.gust_wave[i] = k.gust_wave[i];
  return w;
}

WindNow InterpWind(const WindKey& a, const WindKey& b, float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  WindNow out;
  out.valid = true;
  out.time = Lerp(a.time, b.time, t);
  out.speed = Lerp(a.speed, b.speed, t);
  out.strength = Lerp(a.strength, b.strength, t);
  // Normalize interpolated base_dir so direction stays unit length even during wind shifts.
  float dx = Lerp(a.base_dir[0], b.base_dir[0], t);
  float dy = Lerp(a.base_dir[1], b.base_dir[1], t);
  float dz = Lerp(a.base_dir[2], b.base_dir[2], t);
  const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
  if (len > 1e-5f) {
    out.base_dir[0] = dx / len;
    out.base_dir[1] = dy / len;
    out.base_dir[2] = dz / len;
  } else {
    for (int i = 0; i < 3; ++i) out.base_dir[i] = a.base_dir[i];
  }
  for (int i = 0; i < 3; ++i) {
    out.base_vel[i] = Lerp(a.base_vel[i], b.base_vel[i], t);
    out.gust_vel[i] = Lerp(a.gust_vel[i], b.gust_vel[i], t);
    out.smooth_vel[i] = Lerp(a.smooth_vel[i], b.smooth_vel[i], t);
    out.field_pos[i] = WrapLerp(a.field_pos[i], b.field_pos[i], t, kWindFieldWrap);
  }
  for (int i = 0; i < 4; ++i) out.gust_wave[i] = Lerp(a.gust_wave[i], b.gust_wave[i], t);
  return out;
}

bool MeaningfulChange(const WindNow& a, const WindNow& b) {
  if (std::fabs(a.speed - b.speed) >= 0.08f) return true;
  if (std::fabs(a.strength - b.strength) >= 0.02f) return true;
  if (Dist3(a.base_dir, b.base_dir) >= 0.015f) return true;
  if (Dist3(a.gust_vel, b.gust_vel) >= 0.12f) return true;
  if (Dist3(a.smooth_vel, b.smooth_vel) >= 0.12f) return true;
  if (std::fabs(a.gust_wave[3] - b.gust_wave[3]) >= 0.08f) return true;
  return false;
}

}  // namespace

float WrapLerp(float a, float b, float t, float period) {
  if (!(period > 0.0f) || !std::isfinite(a) || !std::isfinite(b)) return Lerp(a, b, t);
  float diff = std::fmod(b - a, period);
  if (diff > period * 0.5f) diff -= period;
  if (diff < -period * 0.5f) diff += period;
  float v = a + diff * t;
  // Keep in same signed range as phWind's fmodf(..., 12600.0f) (-period..period).
  if (v >= period) v = std::fmod(v, period);
  else if (v <= -period) v = std::fmod(v, period);
  return v;
}

void WindLog::Look(double seconds, const WindNow& now) {
  if (!ValidWind(now)) return;
  if (has_last_ && !(seconds > last_.seconds)) return;
  const WindSample sample{seconds, now};
  if (samples_.empty()) {
    samples_.push_back(sample);
  } else if (samples_.size() < kMost) {
    const double dt = seconds - samples_.back().seconds;
    if (dt >= kMaxInterval || (dt >= kMinInterval && MeaningfulChange(samples_.back().wind, now))) {
      samples_.push_back(sample);
    }
  }
  last_ = sample;
  has_last_ = true;
}

void WindLog::PruneBefore(double cutoff_s) {
  if (samples_.size() <= 1) return;
  size_t keep_from = 0;
  for (size_t i = 0; i + 1 < samples_.size(); ++i) {
    if (samples_[i + 1].seconds <= cutoff_s) keep_from = i + 1;
    else break;
  }
  if (keep_from > 0) samples_.erase(samples_.begin(), samples_.begin() + static_cast<std::ptrdiff_t>(keep_from));
}

RecordedWind WindLog::Kept() const {
  RecordedWind out;
  out.samples = samples_;
  if (has_last_ && (out.samples.empty() || last_.seconds > out.samples.back().seconds + 1e-4)) {
    out.samples.push_back(last_);
  }
  return out;
}

void StartLater(RecordedWind* wind, double seconds) {
  if (!wind || wind->samples.empty()) return;
  // Keep the latest sample <= seconds as the baseline at t = 0, plus all subsequent samples shifted.
  size_t first_after = 0;
  while (first_after < wind->samples.size() && wind->samples[first_after].seconds < seconds) ++first_after;
  std::vector<WindSample> out;
  if (first_after > 0) {
    WindSample base = wind->samples[first_after - 1];
    if (first_after < wind->samples.size()) {
      const WindSample& next = wind->samples[first_after];
      const double span = next.seconds - base.seconds;
      if (span > 1e-6) {
        WindKey ka, kb;
        ka.time = base.wind.time;
        ka.speed = base.wind.speed;
        ka.strength = base.wind.strength;
        kb.time = next.wind.time;
        kb.speed = next.wind.speed;
        kb.strength = next.wind.strength;
        for (int i = 0; i < 3; ++i) {
          ka.base_dir[i] = base.wind.base_dir[i];
          ka.base_vel[i] = base.wind.base_vel[i];
          ka.gust_vel[i] = base.wind.gust_vel[i];
          ka.smooth_vel[i] = base.wind.smooth_vel[i];
          ka.field_pos[i] = base.wind.field_pos[i];
          kb.base_dir[i] = next.wind.base_dir[i];
          kb.base_vel[i] = next.wind.base_vel[i];
          kb.gust_vel[i] = next.wind.gust_vel[i];
          kb.smooth_vel[i] = next.wind.smooth_vel[i];
          kb.field_pos[i] = next.wind.field_pos[i];
        }
        for (int i = 0; i < 4; ++i) {
          ka.gust_wave[i] = base.wind.gust_wave[i];
          kb.gust_wave[i] = next.wind.gust_wave[i];
        }
        base.wind = InterpWind(ka, kb, static_cast<float>((seconds - base.seconds) / span));
      }
    }
    base.seconds = 0.0;
    out.push_back(base);
  }
  for (size_t i = first_after; i < wind->samples.size(); ++i) {
    WindSample s = wind->samples[i];
    s.seconds = std::max(0.0, s.seconds - seconds);
    if (!out.empty() && s.seconds <= out.back().seconds + 1e-6) out.back() = s;
    else out.push_back(s);
  }
  wind->samples = std::move(out);
}

WorldWind WindOfTake(const RecordedWind& wind, int fps, int by) {
  WorldWind out;
  out.by = by;
  const int safe_fps = std::max(1, fps);
  out.keys.reserve(wind.samples.size());
  for (const WindSample& s : wind.samples) {
    if (!ValidWind(s.wind)) continue;
    const int frame = std::max(0, static_cast<int>(std::lround(s.seconds * safe_fps)));
    WindKey k;
    k.frame = frame;
    k.time = s.wind.time;
    k.speed = s.wind.speed;
    k.strength = s.wind.strength;
    for (int i = 0; i < 3; ++i) {
      k.base_dir[i] = s.wind.base_dir[i];
      k.base_vel[i] = s.wind.base_vel[i];
      k.gust_vel[i] = s.wind.gust_vel[i];
      k.smooth_vel[i] = s.wind.smooth_vel[i];
      k.field_pos[i] = s.wind.field_pos[i];
    }
    for (int i = 0; i < 4; ++i) k.gust_wave[i] = s.wind.gust_wave[i];
    if (!out.keys.empty() && k.frame <= out.keys.back().frame) out.keys.back() = k;
    else out.keys.push_back(k);
  }
  return out;
}

int WindBy(const Shot& shot, const WorldWind& wind) {
  if (wind.by <= 0) return 0;
  for (const Item& one : shot.items) {
    if (one.id == wind.by && one.kind == ItemKind::Actor) return wind.by;
  }
  return 0;
}

bool HasWind(const Shot& shot, const WorldWind& wind) {
  return !wind.keys.empty() && (!wind.take || WindBy(shot, wind) != 0);
}

bool WindsMeet(const WorldWind& a, const WorldWind& b) {
  if (a.keys.empty() || b.keys.empty()) return false;
  return a.keys.front().frame <= b.keys.back().frame && b.keys.front().frame <= a.keys.back().frame;
}

WindNow WindAt(const Shot& shot, double frame) {
  const WorldWind* picked = nullptr;
  const WorldWind* before = nullptr;
  const WorldWind* after = nullptr;
  for (const WorldWind& w : shot.winds) {
    if (!HasWind(shot, w)) continue;
    const int first = w.keys.front().frame;
    const int last = w.keys.back().frame;
    if (frame >= first && frame <= last) {
      if (!picked || first < picked->keys.front().frame) picked = &w;
    } else if (frame > last) {
      if (!before || last >= before->keys.back().frame) before = &w;
    } else {
      if (!after || first < after->keys.front().frame) after = &w;
    }
  }
  const WorldWind* use = picked ? picked : (before ? before : after);
  if (!use || use->keys.empty()) return {};
  const auto& keys = use->keys;
  if (frame <= keys.front().frame || keys.size() == 1) return FromKey(keys.front());
  if (frame >= keys.back().frame) return FromKey(keys.back());
  const auto it = std::upper_bound(keys.begin(), keys.end(), frame,
                                   [](double f, const WindKey& k) { return f < static_cast<double>(k.frame); });
  const WindKey& a = *(it - 1);
  const WindKey& b = *it;
  const double span = static_cast<double>(b.frame - a.frame);
  const float t = span > 1e-6 ? static_cast<float>((frame - a.frame) / span) : 0.0f;
  return InterpWind(a, b, t);
}

void TrimWinds(Shot* shot, int first, int end) {
  if (!shot || shot->winds.empty()) return;
  for (WorldWind& w : shot->winds) {
    if (w.keys.empty()) continue;
    std::vector<WindKey> next;
    // Sample exact interpolated state at `first` if keys straddle it.
    if (w.keys.front().frame < first && w.keys.back().frame > first) {
      Shot tmp;
      tmp.winds.push_back(w);
      tmp.winds.back().take = false;
      const WindNow at = WindAt(tmp, static_cast<double>(first));
      if (at.valid) {
        WindKey k;
        k.frame = 0;
        k.time = at.time;
        k.speed = at.speed;
        k.strength = at.strength;
        for (int i = 0; i < 3; ++i) {
          k.base_dir[i] = at.base_dir[i];
          k.base_vel[i] = at.base_vel[i];
          k.gust_vel[i] = at.gust_vel[i];
          k.smooth_vel[i] = at.smooth_vel[i];
          k.field_pos[i] = at.field_pos[i];
        }
        for (int i = 0; i < 4; ++i) k.gust_wave[i] = at.gust_wave[i];
        next.push_back(k);
      }
    }
    for (WindKey k : w.keys) {
      if (k.frame < first || k.frame >= end) continue;
      k.frame -= first;
      if (!next.empty() && k.frame <= next.back().frame) next.back() = k;
      else next.push_back(k);
    }
    w.keys = std::move(next);
  }
  shot->winds.erase(std::remove_if(shot->winds.begin(), shot->winds.end(),
                                   [](const WorldWind& w) { return w.keys.empty(); }),
                    shot->winds.end());
}

std::string WindText(const WindNow& w) {
  if (!w.valid) return "none";
  char buf[192];
  std::snprintf(buf, sizeof(buf),
                "speed=%.2f m/s str=%.2f dir=(%.2f,%.2f) gust=(%.2f,%.2f,%.2f) field=(%.1f,%.1f,%.1f) t=%.1f",
                w.speed, w.strength, w.base_dir[0], w.base_dir[1], w.gust_vel[0], w.gust_vel[1], w.gust_vel[2],
                w.field_pos[0], w.field_pos[1], w.field_pos[2], w.time);
  return buf;
}

}  // namespace gta6d
