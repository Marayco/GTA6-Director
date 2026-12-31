#include "core/thing_ways.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <utility>

namespace gta6d {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kThinPosMetres = 0.01;   // 1 cm
constexpr double kThinAngleDeg = 2.0;     // 2 deg
constexpr int kMaxDoublings = 24;

void NormalizeQuat(float q[4]) {
  const double norm = std::sqrt(static_cast<double>(q[0]) * q[0] + static_cast<double>(q[1]) * q[1] +
                                static_cast<double>(q[2]) * q[2] + static_cast<double>(q[3]) * q[3]);
  if (!(norm > 1e-6)) {
    q[0] = 0.0f;
    q[1] = 0.0f;
    q[2] = 0.0f;
    q[3] = 1.0f;
    return;
  }
  const double inv = 1.0 / norm;
  for (int i = 0; i < 4; ++i) q[i] = static_cast<float>(q[i] * inv);
}

void SlerpQuat(const float a_in[4], const float b_in[4], double share, float out[4]) {
  float a[4] = {a_in[0], a_in[1], a_in[2], a_in[3]};
  float b[4] = {b_in[0], b_in[1], b_in[2], b_in[3]};
  NormalizeQuat(a);
  NormalizeQuat(b);
  double dot = static_cast<double>(a[0]) * b[0] + static_cast<double>(a[1]) * b[1] +
               static_cast<double>(a[2]) * b[2] + static_cast<double>(a[3]) * b[3];
  if (dot < 0.0) {
    dot = -dot;
    for (int i = 0; i < 4; ++i) b[i] = -b[i];
  }
  dot = std::clamp(dot, 0.0, 1.0);
  double wa = 1.0 - share;
  double wb = share;
  if (dot < 0.9995) {
    const double theta = std::acos(dot);
    const double sin_theta = std::sin(theta);
    if (sin_theta > 1e-6) {
      wa = std::sin((1.0 - share) * theta) / sin_theta;
      wb = std::sin(share * theta) / sin_theta;
    }
  }
  for (int i = 0; i < 4; ++i) out[i] = static_cast<float>(wa * a[i] + wb * b[i]);
  NormalizeQuat(out);
}

double PosDist(const float a[3], const float b[3]) {
  const double dx = static_cast<double>(a[0]) - b[0];
  const double dy = static_cast<double>(a[1]) - b[1];
  const double dz = static_cast<double>(a[2]) - b[2];
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}

double QuatAngleDeg(const float a_in[4], const float b_in[4]) {
  float a[4] = {a_in[0], a_in[1], a_in[2], a_in[3]};
  float b[4] = {b_in[0], b_in[1], b_in[2], b_in[3]};
  NormalizeQuat(a);
  NormalizeQuat(b);
  const double dot = std::clamp(
      std::fabs(static_cast<double>(a[0]) * b[0] + static_cast<double>(a[1]) * b[1] +
                static_cast<double>(a[2]) * b[2] + static_cast<double>(a[3]) * b[3]),
      0.0, 1.0);
  return 2.0 * std::acos(dot) * (180.0 / kPi);
}

void CopyPose(const ThingWayKey& key, float out_at[3], float out_turn[4]) {
  if (out_at) {
    for (int i = 0; i < 3; ++i) out_at[i] = key.at[i];
  }
  if (out_turn) {
    for (int i = 0; i < 4; ++i) out_turn[i] = key.turn[i];
    NormalizeQuat(out_turn);
  }
}

void ThinSegment(const std::vector<ThingWayKey>& raw, size_t first, size_t last, double pos_tol, double ang_tol,
                 std::vector<uint8_t>* keep) {
  if (last <= first + 1) return;
  const ThingWayKey& a = raw[first];
  const ThingWayKey& b = raw[last];
  const double span = static_cast<double>(b.t) - static_cast<double>(a.t);
  size_t worst_idx = first;
  double worst_ratio = 0.0;
  for (size_t i = first + 1; i < last; ++i) {
    const double share = span > 1e-9 ? std::clamp((static_cast<double>(raw[i].t) - static_cast<double>(a.t)) / span, 0.0, 1.0) : 0.0;
    float interp_at[3];
    for (int k = 0; k < 3; ++k) {
      interp_at[k] = static_cast<float>(a.at[k] + (static_cast<double>(b.at[k]) - a.at[k]) * share);
    }
    float interp_turn[4];
    SlerpQuat(a.turn, b.turn, share, interp_turn);
    const double pos_ratio = PosDist(raw[i].at, interp_at) / pos_tol;
    const double ang_ratio = QuatAngleDeg(raw[i].turn, interp_turn) / ang_tol;
    const double ratio = std::max(pos_ratio, ang_ratio);
    if (ratio > worst_ratio) {
      worst_ratio = ratio;
      worst_idx = i;
    }
  }
  if (worst_ratio > 1.0 && worst_idx > first && worst_idx < last) {
    (*keep)[worst_idx] = 1;
    ThinSegment(raw, first, worst_idx, pos_tol, ang_tol, keep);
    ThinSegment(raw, worst_idx, last, pos_tol, ang_tol, keep);
  }
}

std::vector<ThingWayKey> ThinPass(const std::vector<ThingWayKey>& raw, double pos_tol, double ang_tol) {
  const size_t n = raw.size();
  std::vector<uint8_t> keep(n, 0);
  keep[0] = 1;
  keep[n - 1] = 1;

  size_t run_start = 0;
  while (run_start < n) {
    size_t run_end = run_start;
    while (run_end + 1 < n && raw[run_end + 1].shown == raw[run_start].shown) ++run_end;
    keep[run_start] = 1;
    if (raw[run_start].shown) {
      keep[run_end] = 1;
      ThinSegment(raw, run_start, run_end, pos_tol, ang_tol, &keep);
      // If a non-terminal visible run ends with a key identical within tolerance to the previous kept visible key,
      // drop that redundant end key because ThingWayAt holds the preceding visible pose until the hidden key.
      if (run_end > run_start && run_end + 1 < n) {
        size_t prev_kept = run_end - 1;
        while (prev_kept > run_start && !keep[prev_kept]) --prev_kept;
        if (keep[prev_kept] && PosDist(raw[prev_kept].at, raw[run_end].at) <= pos_tol &&
            QuatAngleDeg(raw[prev_kept].turn, raw[run_end].turn) <= ang_tol) {
          keep[run_end] = 0;
        }
      }
    }
    run_start = run_end + 1;
  }

  std::vector<ThingWayKey> out;
  out.reserve(n);
  for (size_t i = 0; i < n; ++i) {
    if (keep[i]) out.push_back(raw[i]);
  }
  return out;
}

bool HasAnyShown(const std::vector<ThingWayKey>& keys) {
  return std::any_of(keys.begin(), keys.end(), [](const ThingWayKey& key) { return key.shown; });
}

void StandbyPosition(const ThingWay& way, double local_t, float out_at[3]) {
  if (local_t <= static_cast<double>(way.keys.front().t)) {
    for (int i = 0; i < 3; ++i) out_at[i] = way.keys.front().at[i];
    return;
  }
  if (local_t >= static_cast<double>(way.keys.back().t)) {
    for (int i = 0; i < 3; ++i) out_at[i] = way.keys.back().at[i];
    return;
  }
  const auto after = std::upper_bound(
      way.keys.begin(), way.keys.end(), local_t,
      [](double time, const ThingWayKey& key) { return time < static_cast<double>(key.t); });
  // Inside a visibility gap: prefer the upcoming visible key where the prop will reappear.
  for (auto it = after; it != way.keys.end(); ++it) {
    if (it->shown) {
      for (int i = 0; i < 3; ++i) out_at[i] = it->at[i];
      return;
    }
  }
  const ThingWayKey& fallback = after == way.keys.begin() ? way.keys.front() : *(after - 1);
  for (int i = 0; i < 3; ++i) out_at[i] = fallback.at[i];
}

}  // namespace

std::vector<ThingWayKey> ThinThingWay(const std::vector<ThingWayKey>& raw) {
  if (raw.size() <= 2) return raw;
  double pos_tol = kThinPosMetres;
  double ang_tol = kThinAngleDeg;
  std::vector<ThingWayKey> out = ThinPass(raw, pos_tol, ang_tol);
  for (int iter = 0; iter < kMaxDoublings && out.size() > kThingWayMaxKeys; ++iter) {
    pos_tol *= 2.0;
    ang_tol *= 2.0;
    out = ThinPass(raw, pos_tol, ang_tol);
  }
  if (out.size() > kThingWayMaxKeys) {
    // Pathological input with > 300 visibility flips: uniformly decimate while keeping first and last keys.
    std::vector<ThingWayKey> capped;
    capped.reserve(kThingWayMaxKeys);
    const size_t last = out.size() - 1;
    for (size_t i = 0; i < kThingWayMaxKeys; ++i) {
      const size_t idx = (i * last) / (kThingWayMaxKeys - 1);
      capped.push_back(out[idx]);
    }
    return capped;
  }
  return out;
}

namespace {

// A step in which the game put a thing elsewhere: short, too far for its time by what it did before and after, and more than a
// hand moves it. Such a step was drawn as a glide over three to seven frames, while the picture had cut already.
constexpr double kLeapMostSeconds = 0.15;
constexpr double kLeapLeast = 0.05;            // metres
constexpr double kLeapLeastTurn = 10.0;        // degrees
constexpr double kLeapTimesFaster = 4.0;       // than the steps beside it, or than these:
constexpr double kLeapSlow = 0.25;             // metres a second
constexpr double kLeapSlowTurn = 30.0;         // degrees a second

double Apart(const float a[3], const float b[3]) { return std::hypot(static_cast<double>(b[0]) - a[0], static_cast<double>(b[1]) - a[1], static_cast<double>(b[2]) - a[2]); }

bool LeapsTo(const std::vector<ThingWayKey>& keys, size_t to) {
  const double dt = static_cast<double>(keys[to].t) - keys[to - 1].t;
  if (!(dt > 1e-6) || dt > kLeapMostSeconds) return false;
  const auto step = [&](size_t i, double* moves, double* turns) {
    if (i == 0 || i >= keys.size() || !keys[i].shown || !keys[i - 1].shown) return;
    const double over = std::max(1e-3, static_cast<double>(keys[i].t) - keys[i - 1].t);
    *moves = std::max(*moves, Apart(keys[i - 1].at, keys[i].at) / over);
    *turns = std::max(*turns, QuatAngleDeg(keys[i - 1].turn, keys[i].turn) / over);
  };
  double moves = kLeapSlow, turns = kLeapSlowTurn;
  step(to - 1, &moves, &turns);
  step(to + 1, &moves, &turns);
  const double far = Apart(keys[to - 1].at, keys[to].at), turned = QuatAngleDeg(keys[to - 1].turn, keys[to].turn);
  return (far > kLeapLeast && far / dt > kLeapTimesFaster * moves) || (turned > kLeapLeastTurn && turned / dt > kLeapTimesFaster * turns);
}

}  // namespace

bool ThingWayAt(const ThingWay& way, int fps, double moment, float out_at[3], float out_turn[4]) {
  if (way.keys.empty() || !std::isfinite(moment)) return false;
  const double rate = static_cast<double>(std::max(1, fps));
  const double t = (moment - static_cast<double>(way.frame)) / rate;
  const double first_t = static_cast<double>(way.keys.front().t);
  const double last_t = static_cast<double>(way.keys.back().t);
  if (!std::isfinite(first_t) || !std::isfinite(last_t) || t < first_t) return false;
  if (t > last_t) {
    if (!way.stays || !way.keys.back().shown) return false;
    CopyPose(way.keys.back(), out_at, out_turn);
    return true;
  }

  const auto after = std::upper_bound(
      way.keys.begin(), way.keys.end(), t,
      [](double time, const ThingWayKey& key) { return time < static_cast<double>(key.t); });
  if (after == way.keys.begin()) return false;
  const ThingWayKey& a = *(after - 1);
  if (!a.shown) return false;
  if (after == way.keys.end() || !after->shown || LeapsTo(way.keys, static_cast<size_t>(after - way.keys.begin()))) {
    CopyPose(a, out_at, out_turn);
    return true;
  }

  const ThingWayKey& b = *after;
  const double span = static_cast<double>(b.t) - static_cast<double>(a.t);
  const double share = span > 1e-9 ? std::clamp((t - static_cast<double>(a.t)) / span, 0.0, 1.0) : 0.0;
  if (out_at) {
    for (int i = 0; i < 3; ++i) {
      out_at[i] = static_cast<float>(a.at[i] + (static_cast<double>(b.at[i]) - a.at[i]) * share);
    }
  }
  if (out_turn) SlerpQuat(a.turn, b.turn, share, out_turn);
  return true;
}

std::vector<size_t> ThingWaysToKeep(const std::vector<ThingWayWeight>& ways, size_t most) {
  std::vector<size_t> order(ways.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = i;
  if (order.size() <= most) return order;
  std::vector<size_t> blown;
  for (const size_t i : order) {
    if (ways[i].moved && ways[i].blast <= kThingWayBlastReaches) blown.push_back(i);
  }
  std::stable_sort(blown.begin(), blown.end(), [&](size_t a, size_t b) { return ways[a].blast < ways[b].blast; });
  std::vector<bool> first(ways.size(), false);
  for (size_t k = 0; k < std::min(blown.size(), kThingWaysBlown); ++k) first[blown[k]] = true;
  for (size_t i = 0; i < ways.size(); ++i) first[i] = first[i] || ways[i].cab;
  const auto far = [&](size_t i) { return ways[i].nearest - (ways[i].moved ? kThingWayMovedCounts : 0.0f); };
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
    if (ways[a].cab != ways[b].cab) return ways[a].cab;
    if (first[a] != first[b]) return static_cast<bool>(first[a]);
    return far(a) < far(b);
  });
  order.resize(most);
  std::sort(order.begin(), order.end());
  return order;
}

double ThingWaySeconds(const ThingWay& way, int fps, double moment) {
  if (way.keys.empty() || !std::isfinite(moment)) return 0;
  const double seconds = (moment - static_cast<double>(way.frame)) / static_cast<double>(std::max(1, fps));
  const double first = way.keys.front().t, last = way.keys.back().t;
  return std::max(first, std::min(last, seconds));
}

std::vector<size_t> ThingWaysWanted(const std::vector<ThingWay>& ways, int fps, double moment, const float camera[3],
                                    size_t max_active) {
  std::vector<size_t> out;
  if (ways.empty() || max_active == 0 || !std::isfinite(moment)) return out;

  struct Pick {
    size_t index = 0;
    bool visible_now = false;
    double dist = 0.0;
  };
  std::vector<Pick> picks;
  picks.reserve(ways.size());

  const double rate = static_cast<double>(std::max(1, fps));
  for (size_t i = 0; i < ways.size(); ++i) {
    const ThingWay& way = ways[i];
    if (way.keys.empty() || !HasAnyShown(way.keys)) continue;
    const double local_t = (moment - static_cast<double>(way.frame)) / rate;
    const double first_t = static_cast<double>(way.keys.front().t);
    const double last_t = static_cast<double>(way.keys.back().t);
    const bool stays_visible = way.stays && way.keys.back().shown;
    if (local_t < first_t - kThingWaysLeadSeconds) continue;
    if (!stays_visible && local_t > last_t + kThingWaysTrailSeconds) continue;

    float pos[3] = {};
    const bool visible_now = ThingWayAt(way, fps, moment, pos, nullptr);
    if (!visible_now) StandbyPosition(way, local_t, pos);

    const double dist = camera ? PosDist(pos, camera) : 0.0;
    if (!(dist <= static_cast<double>(kThingWaysMaxDistance))) continue;
    picks.push_back({i, visible_now, dist});
  }

  std::sort(picks.begin(), picks.end(), [](const Pick& a, const Pick& b) {
    if (a.visible_now != b.visible_now) return a.visible_now && !b.visible_now;
    if (a.dist != b.dist) return a.dist < b.dist;
    return a.index < b.index;
  });

  const size_t keep = std::min(picks.size(), max_active);
  out.reserve(keep);
  for (size_t i = 0; i < keep; ++i) out.push_back(picks[i].index);
  return out;
}

void ThingWaysLeft::Add(uint32_t number, uint64_t model, ThingWayLeft why, float away) {
  if (left_.size() >= kMost && left_.count(number) == 0) return;
  One& one = left_.try_emplace(number, One{number, model, why, away}).first->second;
  one.away = std::min(one.away, away);
}

std::string ThingWaysLeft::Text() const {
  if (left_.empty()) return {};
  constexpr const char* kWhy[] = {"of the map", "with a map number", "no mission's", "a weapon", "fastened", "without a model"};
  static_assert(std::size(kWhy) == static_cast<size_t>(ThingWayLeft::kCount));
  std::string text;
  for (size_t why = 0; why < std::size(kWhy); ++why) {
    std::vector<const One*> those;
    for (const auto& [number, one] : left_) {
      if (static_cast<size_t>(one.why) == why) those.push_back(&one);
    }
    if (those.empty()) continue;
    std::sort(those.begin(), those.end(), [](const One* a, const One* b) { return a->away != b->away ? a->away < b->away : a->number < b->number; });
    text += (text.empty() ? "" : ", ") + std::to_string(those.size()) + " " + kWhy[why];
    constexpr size_t kNamed = 3;   // of each kind, the nearest
    for (size_t i = 0; i < std::min(those.size(), kNamed); ++i) {
      char named[48];
      std::snprintf(named, sizeof named, "%s0x%016llX", i == 0 ? " (" : " ", static_cast<unsigned long long>(those[i]->model));
      text += named;
    }
    text += ")";
  }
  return text;
}

void ShiftThingWays(std::vector<ThingWay>* ways, int delta_frames) {
  if (!ways || delta_frames == 0) return;
  for (ThingWay& way : *ways) way.frame += delta_frames;
}

void TrimThingWays(std::vector<ThingWay>* ways, int first, int end, int fps) {
  if (!ways) return;
  if (end <= first) {
    ways->clear();
    return;
  }
  const double rate = static_cast<double>(std::max(1, fps));
  std::vector<ThingWay> kept;
  kept.reserve(ways->size());
  for (ThingWay& way : *ways) {
    if (way.keys.empty()) continue;
    const double start_frame = static_cast<double>(way.frame) + static_cast<double>(way.keys.front().t) * rate;
    const double stop_frame = static_cast<double>(way.frame) + static_cast<double>(way.keys.back().t) * rate;
    const bool stays_visible = way.stays && way.keys.back().shown;
    if (start_frame >= static_cast<double>(end)) continue;
    if (!stays_visible && stop_frame < static_cast<double>(first)) continue;
    way.frame -= first;
    kept.push_back(std::move(way));
  }
  *ways = std::move(kept);
}

size_t ThingWaysBytes(const std::vector<ThingWay>& ways) {
  size_t bytes = ways.size() * sizeof(ThingWay);
  for (const ThingWay& way : ways) bytes += way.keys.size() * sizeof(ThingWayKey);
  return bytes;
}

}  // namespace gta6d
