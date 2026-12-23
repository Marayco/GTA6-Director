#include "core/performance_ways.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace gta6d {
namespace {

constexpr float kDegreesPerRadian = 57.2957795f;

WaySpot Between(const WaySpot& a, const WaySpot& b, float phase) {
  const float length = b.phase - a.phase;
  const float t = length > 0 ? std::clamp((phase - a.phase) / length, 0.0f, 1.0f) : 1.0f;
  WaySpot spot;
  spot.phase = phase;
  spot.across = a.across + (b.across - a.across) * t;
  spot.along = a.along + (b.along - a.along) * t;
  spot.turned = a.turned + (b.turned - a.turned) * t;
  spot.up = a.up + (b.up - a.up) * t;
  return spot;
}

// How far two spots are apart, 1 being as far as is let through.
float Apart(const WaySpot& a, const WaySpot& b, float metres, float radians) {
  return std::max({std::hypot(a.across - b.across, a.along - b.along) / metres, std::fabs(a.up - b.up) / metres,
                   std::fabs(a.turned - b.turned) / radians});
}

void Thin(const PerformanceWay& way, size_t from, size_t to, float metres, float radians, std::vector<bool>* keep) {
  float most = 1.0f;
  size_t at = from;
  for (size_t i = from + 1; i < to; ++i) {
    const float apart = Apart(way[i], Between(way[from], way[to], way[i].phase), metres, radians);
    if (apart > most) {
      most = apart;
      at = i;
    }
  }
  if (at == from) return;
  (*keep)[at] = true;
  Thin(way, from, at, metres, radians, keep);
  Thin(way, at, to, metres, radians, keep);
}

}  // namespace

WaySpot SpotAt(const PerformanceWay& way, double phase) {
  WaySpot spot;
  spot.phase = static_cast<float>(std::clamp(phase, 0.0, 1.0));
  if (way.empty()) return spot;
  size_t next = 0;
  while (next < way.size() && way[next].phase < spot.phase) ++next;
  if (next == way.size()) {
    const float at = spot.phase;
    spot = way.back();
    spot.phase = at;
    return spot;
  }
  return Between(next > 0 ? way[next - 1] : WaySpot{}, way[next], spot.phase);
}

WaySpot Then(const WaySpot& first, const WaySpot& by) {
  const float c = std::cos(first.turned), s = std::sin(first.turned);
  WaySpot spot;
  spot.phase = by.phase;
  spot.across = first.across + by.across * c - by.along * s;
  spot.along = first.along + by.across * s + by.along * c;
  spot.turned = first.turned + by.turned;
  spot.up = first.up + by.up;
  return spot;
}

WaySpot Back(const WaySpot& spot) {
  WaySpot turn;
  turn.turned = -spot.turned;
  WaySpot off;
  off.across = -spot.across;
  off.along = -spot.along;
  WaySpot back = Then(turn, off);
  back.turned = -spot.turned;
  back.up = -spot.up;
  return back;
}

WaySpot RoundOf(const PerformanceWay& way) { return Then(SpotAt(way, 1.0), Back(SpotAt(way, 0.0))); }

WaySpot GoneBy(const PerformanceWay& way, double into) {
  if (way.empty()) return WaySpot{};
  into = std::max(0.0, into);
  const double times = into <= 1.0 ? 0.0 : std::floor(into);
  const WaySpot round = RoundOf(way);
  WaySpot gone;
  for (int i = 0; i < static_cast<int>(std::min(times, 1000.0)); ++i) gone = Then(gone, round);
  return Then(gone, SpotAt(way, into - times));
}

PerformanceWay ThinnedWay(const PerformanceWay& way, float metres, float radians) {
  if (way.size() < 2) return {};
  const WaySpot start{};
  if (std::none_of(way.begin(), way.end(), [&](const WaySpot& spot) { return Apart(spot, start, metres, radians) > 1.0f; })) return {};
  std::vector<bool> keep(way.size(), false);
  keep.front() = keep.back() = true;
  Thin(way, 0, way.size() - 1, metres, radians, &keep);
  PerformanceWay thinned;
  for (size_t i = 0; i < way.size(); ++i) {
    if (keep[i]) thinned.push_back(way[i]);
  }
  return thinned;
}

std::string FormatWay(const PerformanceWay& way) {
  std::string text;
  for (const WaySpot& spot : way) {
    if (spot.phase <= 0 && std::lround(spot.across * 1000.0f) == 0 && std::lround(spot.along * 1000.0f) == 0 &&
        std::lround(spot.turned * kDegreesPerRadian * 10.0f) == 0 && std::lround(spot.up * 1000.0f) == 0) {
      continue;
    }
    char one[96];
    std::snprintf(one, sizeof(one), "%s%ld:%ld,%ld,%ld", text.empty() ? "" : ";", std::lround(spot.phase * 1000.0f),
                  std::lround(spot.across * 1000.0f), std::lround(spot.along * 1000.0f),
                  std::lround(spot.turned * kDegreesPerRadian * 10.0f));
    text += one;
    if (const long up = std::lround(spot.up * 1000.0f)) text += "," + std::to_string(up);
  }
  return text;
}

bool ParseWay(std::string_view text, PerformanceWay* way) {
  way->clear();
  way->push_back(WaySpot{});
  while (!text.empty()) {
    const size_t end = std::min(text.find(';'), text.size());
    const std::string one(text.substr(0, end));
    text.remove_prefix(std::min(end + 1, text.size()));
    long n[5] = {};
    const char* at = one.c_str();
    for (int i = 0, last = 3; i <= last; ++i) {
      char* rest = nullptr;
      n[i] = std::strtol(at, &rest, 10);
      if (i == 3 && rest != at && *rest == ',') last = 4;
      if (rest == at || *rest != (i == 0 ? ':' : i < last ? ',' : '\0')) {
        way->clear();
        return false;
      }
      at = rest + 1;
    }
    WaySpot spot;
    spot.phase = static_cast<float>(n[0]) / 1000.0f;
    spot.across = static_cast<float>(n[1]) / 1000.0f;
    spot.along = static_cast<float>(n[2]) / 1000.0f;
    spot.turned = static_cast<float>(n[3]) / 10.0f / kDegreesPerRadian;
    spot.up = static_cast<float>(n[4]) / 1000.0f;
    if (way->size() == 1 && n[0] == 0 && way->front().across == 0 && way->front().along == 0) {
      way->front() = spot;   // a clip that does not begin at its own origin
      continue;
    }
    if (spot.phase <= way->back().phase || spot.phase > 1.0f) {
      way->clear();
      return false;
    }
    way->push_back(spot);
  }
  if (way->size() > 1) return true;
  way->clear();
  return false;
}

void CarryBy(const WaySpot& spot, float place[3], float* heading) {
  const float c = std::cos(*heading), s = std::sin(*heading);
  // Heading 0 looks along -z, and turning to the left makes it more.
  place[0] += spot.across * c - spot.along * s;
  place[2] -= spot.across * s + spot.along * c;
  *heading += spot.turned;
}

void PerformanceWays::Parse(std::string_view text) {
  while (!text.empty()) {
    const size_t end = std::min(text.find('\n'), text.size());
    std::string_view line = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.empty() || line.front() == '#') continue;
    const size_t second = line.rfind('|');
    if (second == std::string_view::npos) continue;
    PerformanceWay way;
    if (line.find('|') < second && ParseWay(line.substr(second + 1), &way)) ways_[std::string(line.substr(0, second))] = std::move(way);
  }
}

const PerformanceWay& PerformanceWays::Of(const std::string& dict, const std::string& clip) const {
  static const PerformanceWay kNowhere;
  const auto found = ways_.find(dict + "|" + clip);
  return found == ways_.end() ? kNowhere : found->second;
}

}  // namespace gta6d
