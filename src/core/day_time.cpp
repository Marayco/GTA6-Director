#include "core/day_time.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gta6d {
namespace {

constexpr double kDay = 24.0;
constexpr double kSameHour = 0.001;   // hours: less is what counting past midnight rounds away, not a day

}  // namespace

float ClockHour(double hour) {
  if (!std::isfinite(hour)) return 0.0f;
  double clock = std::fmod(hour, kDay);
  if (clock < 0) clock += kDay;
  const float out = static_cast<float>(clock);
  return out >= 24.0f ? 0.0f : out;   // a hair under midnight rounds up to it
}

std::string HourText(double hour) {
  const int minutes = static_cast<int>(std::lround(ClockHour(hour) * 60.0f)) % (24 * 60);
  char text[16];
  std::snprintf(text, sizeof(text), "%02d:%02d", minutes / 60, minutes % 60);
  return text;
}

int ClockSecond(double hour) {
  if (!std::isfinite(hour)) return 0;
  constexpr int kSeconds = 24 * 3600;
  const int second = static_cast<int>(std::lround(std::fmod(hour, kDay) * 3600.0)) % kSeconds;
  return second < 0 ? second + kSeconds : second;
}

float HoursApart(float a, float b) {
  const float apart = std::fabs(ClockHour(a) - ClockHour(b));
  return std::min(apart, 24.0f - apart);
}

float HourBackForAPass(float began, float now, bool clock_runs) {
  constexpr float kAsGoodAsTheSame = 10.0f / 3600.0f;   // ten of the clock's seconds
  return clock_runs && began >= 0 && HoursApart(began, now) > kAsGoodAsTheSame ? began : -1.0f;
}

std::vector<LookKey> HoursUnwound(const std::vector<LookKey>& keys) {
  std::vector<LookKey> out = keys;
  for (size_t i = 1; i < out.size(); ++i) {
    const double before = out[i - 1].value;
    double value = out[i].value;
    if (value < before) value = std::max(before, value + kDay * std::ceil((before - value - kSameHour) / kDay));
    out[i].value = static_cast<float>(value);
  }
  return out;
}

void WindHours(std::vector<LookKey>* keys) {
  double before = 0;   // the key's own hour, counted on
  for (size_t i = 0; i < keys->size(); ++i) {
    LookKey& key = (*keys)[i];
    const double value = key.value;
    const float clock = ClockHour(value);
    key.value = clock == 0.0f && i > 0 && value > before ? 24.0f : clock;
    before = value;
  }
}

bool SampleHour(const std::vector<LookKey>& keys, double frame, float* hour) {
  float value = 0;
  if (!hour || !SampleLookCurve(HoursUnwound(keys), frame, &value)) return false;
  *hour = ClockHour(value);
  return true;
}

bool InsertHourKey(std::vector<LookKey>* keys, int frame) {
  if (!keys) return false;
  std::vector<LookKey> hours = HoursUnwound(*keys);
  if (!InsertLookKey(&hours, frame)) return false;
  WindHours(&hours);
  *keys = std::move(hours);
  return true;
}

}  // namespace gta6d
