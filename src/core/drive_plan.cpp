#include "core/drive_plan.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <numeric>
#include <utility>

#include "core/away.h"
#include "core/cast.h"
#include "core/performance.h"
#include "core/performance_carry.h"
#include "core/transform_track.h"
#include "core/walk_plan.h"
#include "core/whole_turn.h"

namespace gta6d {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegree = kPi / 180.0;
constexpr double kGravity = 9.81;
// Points closer than this are one place (as core/walk_plan.cpp has it).
constexpr double kSamePlace = 1e-4;
// A flight's floor rises no more steeply than this (tan of kMostAirPitch): it climbs before a cliff.
constexpr double kAirClimb = 1.0;
// The least stretch over which the turn of a flight's way is read for its bank (metres either side). At
// speed the stretch is what it covers in kEaseSeconds, so that a corner rounded into straight pieces
// (core/walk_plan RoundedPath) reads as the one even turn it stands for and not as a kink at each joint.
constexpr double kTurnReach = 0.5;
// A flight's bank and lean are eased over this many seconds either side of a moment, so that it rolls
// into a turn before it comes to it rather than at once.
constexpr double kEaseSeconds = 0.5;
constexpr float kNoFloor = -std::numeric_limits<float>::infinity();

double Wrapped(double a) { return std::remainder(a, 2 * kPi); }

double Ground(const WalkPoint& a, const WalkPoint& b) {
  return std::hypot(static_cast<double>(b[0]) - a[0], static_cast<double>(b[2]) - a[2]);
}
double Spatial(const WalkPoint& a, const WalkPoint& b) {
  const double dx = static_cast<double>(b[0]) - a[0], dy = static_cast<double>(b[1]) - a[1],
               dz = static_cast<double>(b[2]) - a[2];
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}
// The heading of a vehicle going from a to b along the ground (forward is (-sin h, 0, -cos h)).
double HeadingAlong(const WalkPoint& a, const WalkPoint& b) {
  return std::atan2(-(static_cast<double>(b[0]) - a[0]), -(static_cast<double>(b[2]) - a[2]));
}

DriveTiming Row(VehicleMover mover, float cruise, float slowest, float fastest, float accel, float decel, bool rolling,
                double bank_degrees, double lean_degrees, bool climbs) {
  DriveTiming timing;
  timing.mover = mover;
  timing.cruise = cruise;
  timing.slowest = slowest;
  timing.fastest = fastest;
  timing.accel = accel;
  timing.decel = decel;
  timing.rolling = rolling;
  timing.bank_cap = static_cast<float>(bank_degrees * kDegree);
  timing.cruise_lean = static_cast<float>(lean_degrees * kDegree);
  timing.climbs = climbs;
  return timing;
}

bool IsTakeDrive(const Drive& drive) { return drive.take.size() >= 2; }

// Whether a first drive from `mark` sets off in the air (DriveTiming::starts_aloft).
bool SetsOffAloft(const DriveTiming& timing, const Drive& drive, const WalkPoint& mark) {
  return timing.starts_aloft && drive.rolling_start && !IsTakeDrive(drive) && !drive.points.empty() &&
         drive.points.front()[1] > mark[1];
}

bool FliesDirect(const DriveTiming& timing) { return timing.mover == VehicleMover::Air && !timing.climbs; }

// --- the run ---

// A run's phases: it gathers speed for `up_t` seconds over `up_d` metres (none when it starts at speed),
// holds `peak` for `cruise_t`, and loses it over `down_t` and `down_d` (none when it ends at speed).
struct Phases {
  double metres = 0;
  double peak = 0;
  double up_t = 0;
  double up_d = 0;
  double cruise_t = 0;
  double down_t = 0;
  double down_d = 0;
  double start_v = 0;
};
Phases PhasesOf(double metres, const DriveRun& run) {
  Phases p;
  if (!(metres > 0) || !std::isfinite(metres)) return p;
  p.metres = metres;
  const double v = std::isfinite(run.speed) ? std::max(0.01, run.speed) : 0.01;
  const double a = std::isfinite(run.accel) ? std::max(0.01, run.accel) : 0.01;
  const double d = std::isfinite(run.decel) ? std::max(0.01, run.decel) : 0.01;
  const bool rs = run.rolling_start, re = run.rolling_end;
  double peak = v;
  const double need = (rs ? 0.0 : v * v / (2 * a)) + (re ? 0.0 : v * v / (2 * d));
  if (need > metres) {
    if (!rs && !re) {
      peak = std::sqrt(metres / (1.0 / (2 * a) + 1.0 / (2 * d)));
    } else if (rs && !re) {
      peak = std::sqrt(2 * d * metres);   // at the speed it can stop from in the stretch it has
    } else if (!rs && re) {
      peak = std::sqrt(2 * a * metres);
    }
  }
  p.peak = peak;
  p.up_t = rs ? 0.0 : peak / a;
  p.up_d = rs ? 0.0 : peak * peak / (2 * a);
  p.down_t = re ? 0.0 : peak / d;
  p.down_d = re ? 0.0 : peak * peak / (2 * d);
  p.cruise_t = std::max(0.0, metres - p.up_d - p.down_d) / peak;
  p.start_v = rs ? peak : 0.0;
  return p;
}

// Its gathering or losing of speed (m/s each second): the S's, 1.5 times the even rate at its steepest.
double AccelAt(double t, const Phases& p) {
  if (!(p.metres > 0) || !(t >= 0)) return 0;
  if (t < p.up_t) {
    const double x = t / p.up_t;
    return 6.0 * p.peak / p.up_t * (x - x * x);
  }
  t -= p.up_t;
  if (t < p.cruise_t) return 0;
  t -= p.cruise_t;
  if (t < p.down_t) {
    const double y = 1.0 - t / p.down_t;
    return -6.0 * p.peak / p.down_t * (y - y * y);
  }
  return 0;
}

// --- the way ---

// The path a drive takes, ready to be read at any distance along it: `from`, then its points, each with
// how far along it lies (along the ground; in the air through the air, so that a helicopter rising
// straight up goes somewhere). Behind its start it goes on back the way it faced, past its end on the way
// it ended: the chord a heading is read over reaches there.
struct Way {
  std::vector<WalkPoint> at;
  std::vector<double> along;
  std::vector<double> heading;   // the way along the ground into each point (from the last leg that went somewhere)
  double total = 0;
  double from_heading = 0;
  double end_heading = 0;
  double chord = kCornerTurn;
  double start_turn = 0;   // what the chord turns where it sets off (HeadingOn)
};
WalkPoint Ahead(const WalkPoint& p, double heading, double metres) {
  return {static_cast<float>(p[0] - std::sin(heading) * metres), p[1], static_cast<float>(p[2] - std::cos(heading) * metres)};
}

// Where the way is `s` metres along it.
WalkPoint PointAt(const Way& way, double s) {
  if (s < 0) return Ahead(way.at.front(), way.from_heading, s);
  if (s >= way.total) return s > way.total ? Ahead(way.at.back(), way.end_heading, s - way.total) : way.at.back();
  const size_t i = static_cast<size_t>(std::upper_bound(way.along.begin(), way.along.end(), s) - way.along.begin()) - 1;
  const double f = (s - way.along[i]) / (way.along[i + 1] - way.along[i]);
  WalkPoint out{};
  for (int k = 0; k < 3; ++k) {
    out[k] = static_cast<float>(way.at[i][k] + (static_cast<double>(way.at[i + 1][k]) - way.at[i][k]) * f);
  }
  return out;
}

// The way of the leg `s` is on (or the last before it that went anywhere along the ground).
double LegHeading(const Way& way, double s) {
  if (way.at.size() < 2 || s <= 0) return way.from_heading;
  if (s >= way.total) return way.end_heading;
  const size_t i = static_cast<size_t>(std::upper_bound(way.along.begin(), way.along.end(), s) - way.along.begin());
  return way.heading[std::min(i, way.heading.size() - 1)];
}

// The way its nose points along the ground `s` metres along: from its back wheels to its front ones (the
// chord, kDriveWheelbase of its length, centred on it), so that it turns into a corner as a car does.
double ChordHeading(const Way& way, double s) {
  const WalkPoint back = PointAt(way, s - way.chord / 2), front = PointAt(way, s + way.chord / 2);
  if (Ground(back, front) > 1e-3 * way.chord) return HeadingAlong(back, front);
  return LegHeading(way, s);   // straight up or down: the way it went last
}

// The heading `s` metres along: the chord's, with what the chord turns at the start (a first point less
// than its wheelbase away) eased out over half the chord, so that it sets off exactly as it stood.
double HeadingOn(const Way& way, double s) {
  if (!(s > 0)) return way.from_heading;
  const double ease = std::max(0.0, 1.0 - s / (way.chord / 2));
  return Wrapped(ChordHeading(way, s) - way.start_turn * ease);
}

Way WayOf(const WalkPoint& from, float from_heading, const std::vector<WalkPoint>& path, bool through_air, float length) {
  Way way;
  way.from_heading = from_heading;
  way.end_heading = from_heading;
  way.chord = std::max(kCornerTurn, kDriveWheelbase * std::max(0.0f, length));
  way.at.push_back(from);
  way.along.push_back(0);
  way.heading.push_back(from_heading);
  for (const WalkPoint& p : path) {
    const double ground = Ground(way.at.back(), p);
    const double step = through_air ? Spatial(way.at.back(), p) : ground;
    if (step > kSamePlace) {
      if (ground > kSamePlace) way.end_heading = HeadingAlong(way.at.back(), p);
      way.total += step;
      way.at.push_back(p);
      way.along.push_back(way.total);
      way.heading.push_back(way.end_heading);
    } else if (way.at.size() > 1) {
      way.at.back()[1] = p[1];   // the same place, a new height: the leg before ends at it
    }
  }
  way.start_turn = Wrapped(ChordHeading(way, 0) - way.from_heading);
  return way;
}

Way WayForDrive(const WalkPoint& from, float facing, const Drive& drive, const DriveTiming& timing, float length) {
  const std::vector<WalkPoint> path = DrivePath(from, facing, drive, length, timing);
  if (FliesDirect(timing)) {
    const auto first = std::find_if(path.begin(), path.end(), [&](const WalkPoint& point) { return Ground(from, point) > kSamePlace; });
    if (first != path.end()) facing = static_cast<float>(HeadingAlong(from, *first));
  }
  return WayOf(from, facing, path, timing.mover == VehicleMover::Air, length);
}

// --- the ground ---

// A flight's floor along its way, on its profile's grid: kAirClearance over the ground read, reached no
// more steeply than kAirClimb, and taken over the probe either side (the ground between two probes is no
// higher than the higher of them). kNoFloor where nothing was found near.
std::vector<float> FloorOf(const GroundProfile& profile) {
  const size_t n = profile.heights.size();
  std::vector<float> floor(n, kNoFloor);
  for (size_t i = 0; i < n; ++i) {
    if (std::isfinite(profile.heights[i])) floor[i] = profile.heights[i] + kAirClearance;
  }
  const float fall = static_cast<float>(kAirClimb * profile.step);
  for (size_t i = 1; i < n; ++i) floor[i] = std::max(floor[i], floor[i - 1] - fall);
  for (size_t i = n; i-- > 1;) floor[i - 1] = std::max(floor[i - 1], floor[i] - fall);
  std::vector<float> wide(floor);
  for (size_t i = 0; i < n; ++i) {
    if (i > 0) wide[i] = std::max(wide[i], floor[i - 1]);
    if (i + 1 < n) wide[i] = std::max(wide[i], floor[i + 1]);
  }
  return wide;
}
float FloorAt(const GroundProfile& profile, const std::vector<float>& floor, double s) {
  if (floor.empty() || !(profile.step > 0)) return kNoFloor;
  const double x = (s - profile.begins) / profile.step;
  if (!(x >= -1e-6) || x > static_cast<double>(floor.size() - 1) + 1e-6) return kNoFloor;
  const size_t i = std::min(static_cast<size_t>(std::max(0.0, std::floor(x))), floor.size() - 1);
  const double f = std::clamp(x - static_cast<double>(i), 0.0, 1.0);
  const float a = floor[i], b = floor[std::min(i + 1, floor.size() - 1)];
  if (std::isfinite(a) && std::isfinite(b)) return static_cast<float>(a + (b - a) * f);
  return std::max(a, b);
}

uint64_t Mix(uint64_t hash, const void* data, size_t size) {
  const unsigned char* bytes = static_cast<const unsigned char*>(data);
  for (size_t i = 0; i < size; ++i) {
    hash ^= bytes[i];
    hash *= 1099511628211ull;
  }
  return hash;
}
uint64_t MixFloat(uint64_t hash, float value) { return Mix(hash, &value, sizeof(value)); }
uint64_t MixInt(uint64_t hash, int64_t value) { return Mix(hash, &value, sizeof(value)); }
uint64_t MixText(uint64_t hash, const std::string& text) {
  hash = MixInt(hash, static_cast<int64_t>(text.size()));
  return Mix(hash, text.data(), text.size());
}
// The same for much at once, eight bytes a step. The upper half is folded back in after each: a change in the topmost bit
// alone would stay there, and a second one take it back.
uint64_t MixWords(uint64_t hash, const void* data, size_t size) {
  const unsigned char* bytes = static_cast<const unsigned char*>(data);
  const auto mix = [&hash](uint64_t word) {
    hash = (hash ^ word) * 1099511628211ull;
    hash ^= hash >> 32;
  };
  for (; size >= sizeof(uint64_t); size -= sizeof(uint64_t), bytes += sizeof(uint64_t)) {
    uint64_t word;
    std::memcpy(&word, bytes, sizeof(word));
    mix(word);
  }
  if (size > 0) {
    uint64_t word = 0;
    std::memcpy(&word, bytes, size);
    mix(word);
  }
  return hash;
}
uint64_t MixTake(uint64_t hash, const std::vector<BodyKey>& take) {
  static_assert(sizeof(BodyKey) == 7 * sizeof(float));   // nothing between its numbers
  hash = MixInt(hash, static_cast<int64_t>(take.size()));
  return take.empty() ? hash : MixWords(hash, take.data(), take.size() * sizeof(BodyKey));
}
constexpr uint64_t kHashStart = 1469598103934665603ull;

// What a drive's ground depends on: the vehicle, the drive, and its way.
uint64_t PathHash(const DriveTiming& timing, const WalkPoint& from, float from_heading, const Drive& drive, float length) {
  uint64_t h = MixInt(kHashStart, static_cast<int64_t>(timing.mover));
  h = MixInt(h, FliesDirect(timing));
  h = MixInt(h, timing.on_water);
  for (const float v : from) h = MixFloat(h, v);
  h = MixFloat(h, from_heading);
  h = MixFloat(h, length);
  h = MixFloat(h, drive.curve);
  for (const WalkPoint& point : drive.points) {
    for (const float v : point) h = MixFloat(h, v);
  }
  return h;
}

// --- recorded vehicle takes ---

constexpr double kPutThere = 240.0;        // m/s: nothing in the game goes so fast (as core/walk_plan.cpp has it)
constexpr double kStallSamePlace = 0.005;  // metres: duplicate position read before the physics tick stepped
constexpr double kStallMaxDt = 0.15;       // seconds: max span of a moving duplicate-position stall
constexpr double kStallMoveAfter = 0.02;   // metres: minimum move after the stagnant duplicate
constexpr double kMoveMinSpeed = 0.5;      // m/s: actively moving threshold
constexpr double kStopSamePlace = 0.02;    // metres: staying within this for > kStopMinSeconds is a real stop
constexpr double kStopMinSeconds = 0.2;    // seconds: real stop duration
constexpr double kSparseMinDt = 0.025;     // seconds: multi-frame vehicle interval threshold (thinned / <40 Hz takes)
constexpr double kSparseMaxDt = 0.75;      // seconds: upper bound for sparse spline smoothing (below 1.0 s)

bool IsTeleportKey(const BodyKey& a, const BodyKey& b) {
  const double dt = static_cast<double>(b.seconds) - a.seconds;
  return dt > 0.0 && Spatial(a.place, b.place) > kPutThere * dt;
}

// The rows of a cleaned take that it cuts to: where a scene of the game goes to its next shot, a vehicle is elsewhere in the
// next row. Few such steps are as fast as kPutThere (1.9 m of a truck in 27 ms are 70 m/s), so it counts how much faster the
// step is than those beside it, as for the camera (core/view_cuts.cpp CutsInto). Rows far apart say nothing of that.
constexpr double kCutLeast = 1.0;           // metres
constexpr double kCutLeastSpeed = 25.0;     // m/s, over what follows
constexpr double kCutTimesFaster = 4.0;     // than before and after, by the slower of them
constexpr double kCutTimesTheFaster = 2.0;  // and by the faster: who drives into a wall at 45 m/s, or is thrown off by a hit, goes no
                                            // faster in that step than on the side of it where they go
constexpr double kSameRow = 1e-4;           // seconds: a row's time is a float, and a frame's is not
constexpr double kCutMostSeconds = 0.15;    // between its two rows
constexpr size_t kCutGlides = 6;            // rows after a cut in which the game may still bring it there: a bus came the last 30 m in four
constexpr double kGlideTimesFaster = 2.0;   // ... each so much faster, and kCutLeastSpeed, than it drives on then
}  // namespace

std::vector<size_t> TakeCuts(const std::vector<BodyKey>& take) {
  std::vector<size_t> cuts;
  const size_t n = take.size();
  const auto speed = [&](size_t i) {   // of the step to row `i`
    const double dt = static_cast<double>(take[i].seconds) - take[i - 1].seconds;
    return dt > 0 ? Spatial(take[i - 1].place, take[i].place) / dt : 0.0;
  };
  // How fast it goes beside a step: a row that was read before the game had moved it says that it stands, the next one not.
  const auto beside = [&](size_t near_row, size_t far_row, bool has_near, bool has_far, double* out) {
    if (!has_near) return false;
    *out = speed(near_row);
    if (has_far && Spatial(take[near_row - 1].place, take[near_row].place) < kStallSamePlace) *out = std::max(*out, speed(far_row));
    return true;
  };
  for (size_t i = 1; i < n; ++i) {
    if (IsTeleportKey(take[i - 1], take[i])) {
      cuts.push_back(i);
      continue;
    }
    const double dt = static_cast<double>(take[i].seconds) - take[i - 1].seconds;
    if (!(dt > 0) || dt > kCutMostSeconds || Spatial(take[i - 1].place, take[i].place) < kCutLeast) continue;
    double before = 0, after = 0;
    const bool has_before = beside(i - 1, i - 2, i >= 2, i >= 3, &before);
    const bool has_after = beside(i + 1, i + 2, i + 1 < n, i + 2 < n, &after);
    if (!has_before && !has_after) continue;
    if (!has_before) before = after;
    if (!has_after) after = before;
    if (speed(i) <= kCutLeastSpeed + kCutTimesFaster * std::min(before, after)) continue;
    const double faster = std::max(before > kPutThere ? 0.0 : before, after > kPutThere ? 0.0 : after);   // another cut beside it
    if (speed(i) > kCutTimesTheFaster * faster) cuts.push_back(i);
  }
  // Where a scene ends the game may put a vehicle where play goes on in several steps.
  for (size_t c = 0; c < cuts.size(); ++c) {
    const size_t at = cuts[c];
    if ((c + 1 < cuts.size() && cuts[c + 1] == at + 1) || at + 1 + kCutGlides >= n) continue;
    std::vector<double> later;
    for (size_t i = at + 1 + kCutGlides; i < n && later.size() < 5; ++i) later.push_back(speed(i));
    std::nth_element(later.begin(), later.begin() + static_cast<ptrdiff_t>(later.size() / 2), later.end());
    const double drives = later[later.size() / 2];
    size_t until = at;
    while (until < at + kCutGlides && take[until + 1].seconds - take[until].seconds <= kCutMostSeconds &&
           speed(until + 1) > kCutLeastSpeed + kGlideTimesFaster * drives) {
      ++until;
    }
    std::vector<size_t> glide;
    for (size_t i = at + 1; i <= until; ++i) glide.push_back(i);
    cuts.insert(cuts.begin() + static_cast<ptrdiff_t>(c) + 1, glide.begin(), glide.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
    c += glide.size();
  }
  return cuts;
}

namespace {

// Collapses script-tick read-before-physics-step duplicate-position stalls on moving vehicles while keeping
// genuine stops (> 0.2 s), endpoints, and teleports (> kPutThere * dt) untouched.
std::vector<BodyKey> CleanVehicleTake(const std::vector<BodyKey>& raw) {
  const size_t n = raw.size();
  if (n < 3) return raw;
  std::vector<uint8_t> real_stop(n, 0);
  size_t run = 0;
  while (run < n) {
    size_t end = run;
    while (end + 1 < n && Spatial(raw[end].place, raw[end + 1].place) < kStopSamePlace &&
           Spatial(raw[run].place, raw[end + 1].place) < kStopSamePlace) {
      ++end;
    }
    if (end > run && static_cast<double>(raw[end].seconds) - raw[run].seconds > kStopMinSeconds) {
      for (size_t j = run; j <= end; ++j) real_stop[j] = 1;
    }
    run = end + 1;
  }

  std::vector<BodyKey> out;
  out.reserve(n);
  out.push_back(raw.front());
  for (size_t i = 1; i + 1 < n; ++i) {
    const BodyKey& prev = out.back();
    const BodyKey& cur = raw[i];
    const double dt_prev = static_cast<double>(cur.seconds) - prev.seconds;
    const double d_prev = Spatial(prev.place, cur.place);
    bool stall = false;
    const bool after_teleport = out.size() >= 2 && IsTeleportKey(out[out.size() - 2], prev);
    if (!after_teleport && !real_stop[i] && dt_prev > 0.0 && dt_prev <= kStallMaxDt && d_prev < kStallSamePlace &&
        !IsTeleportKey(prev, cur)) {
      size_t next_i = i + 1;
      while (next_i + 1 < n && Spatial(prev.place, raw[next_i].place) < kStallSamePlace &&
             static_cast<double>(raw[next_i].seconds) - prev.seconds <= kStallMaxDt) {
        ++next_i;
      }
      const BodyKey& next = raw[next_i];
      const double stall_span = static_cast<double>(raw[next_i - 1].seconds) - prev.seconds;
      const double dt_next = static_cast<double>(next.seconds) - cur.seconds;
      const double dt_span = static_cast<double>(next.seconds) - prev.seconds;
      const double d_next = Spatial(cur.place, next.place);
      const double d_span = Spatial(prev.place, next.place);
      const bool teleport = IsTeleportKey(raw[next_i - 1], next) || IsTeleportKey(cur, next) || IsTeleportKey(prev, next);
      if (!teleport && stall_span <= kStallMaxDt && dt_next > 0.0 && dt_next <= kStallMaxDt && dt_span > 0.0 &&
          d_next > kStallMoveAfter && d_span > kMoveMinSpeed * dt_span) {
        stall = true;
      }
    }
    if (!stall) out.push_back(cur);
  }
  out.push_back(raw.back());
  return out;
}

// Smooths high-frequency longitudinal (along-chord) speed sawtooth on dense moving vehicle takes
// caused by variable-dt script-tick vs physics-step aliasing (e.g. alternating 13.6 / 9.6 m/s on a
// steady 11.6 m/s bus), interpolates isolated 1-tick dropped samples during motion, and suppresses
// short post-stop rewind/rebound glitches. Only chord-smooths dense (~25-60 Hz) intervals so
// thinned cornering arcs, vertical heights, genuine stops, cuts, and teleports remain intact.
void SmoothDenseTake(std::vector<BodyKey>* take, const std::vector<size_t>& cuts) {
  const size_t n = take->size();
  if (n < 5) return;
  std::vector<uint8_t> is_cut(n, 0);
  for (const size_t c : cuts) {
    if (c < n) is_cut[c] = 1;
    if (c > 0 && c - 1 < n) is_cut[c - 1] = 1;
  }
  // 1. Interpolate isolated 1-tick dropped simulation samples during active motion
  //    (exact duplicate pose for 1 tick followed by a ~2x catch-up step on the next tick).
  for (size_t i = 1; i + 1 < n; ++i) {
    if (is_cut[i] || is_cut[i - 1] || is_cut[i + 1]) continue;
    const BodyKey &a = (*take)[i - 1], &b = (*take)[i], &c = (*take)[i + 1];
    const double dt1 = static_cast<double>(b.seconds) - a.seconds;
    const double dt2 = static_cast<double>(c.seconds) - b.seconds;
    if (!(dt1 > 0.0 && dt1 <= 0.06 && dt2 > 0.0 && dt2 <= 0.06) || IsTeleportKey(a, b) || IsTeleportKey(b, c)) continue;
    const double d1 = Spatial(a.place, b.place);
    const double d2 = Spatial(b.place, c.place);
    const double span = dt1 + dt2;
    const double d_ac = Spatial(a.place, c.place);
    if (d1 <= 0.005 && d2 > kMoveMinSpeed * span && d_ac > 0.10) {
      // Confirm neighboring motion before `a` or after `c` so genuine launch-from-rest stays exact.
      const bool moved_before = i >= 2 && !is_cut[i - 2] &&
                                (static_cast<double>(a.seconds) - (*take)[i - 2].seconds) > 0.0 &&
                                Spatial((*take)[i - 2].place, a.place) > kMoveMinSpeed * (static_cast<double>(a.seconds) - (*take)[i - 2].seconds);
      if (moved_before) {
        const double u = dt1 / span;
        for (int k = 0; k < 3; ++k) {
          (*take)[i].place[k] = static_cast<float>(a.place[k] + (static_cast<double>(c.place[k]) - a.place[k]) * u);
        }
        (*take)[i].heading = static_cast<float>(Wrapped(a.heading + Wrapped(static_cast<double>(c.heading) - a.heading) * u));
      }
    }
  }
  // 2. Suppress short post-stop rewind/rebound glitches (< 1.0 m backward jump that returns
  //    within 0.05 m of the same rest pose inside <= 0.85 s, e.g. impact replay hiccup).
  for (size_t i = 2; i + 2 < n; ++i) {
    if (is_cut[i]) continue;
    const BodyKey &prev = (*take)[i - 1], &rest = (*take)[i];
    const double dt_rest = static_cast<double>(rest.seconds) - prev.seconds;
    if (!(dt_rest > 0.0 && dt_rest <= 0.15)) continue;
    if (Spatial(prev.place, rest.place) > 0.025) continue;  // not at rest yet
    const double jump = Spatial(rest.place, (*take)[i + 1].place);
    if (jump <= 0.02 || jump >= 1.0) continue;
    for (size_t j = i + 2; j < n && static_cast<double>((*take)[j].seconds) - rest.seconds <= 0.85; ++j) {
      if (is_cut[j]) break;
      if (Spatial(rest.place, (*take)[j].place) <= 0.05) {
        bool stays = (j + 1 >= n) || Spatial(rest.place, (*take)[j + 1].place) <= 0.06;
        if (stays) {
          for (size_t k = i + 1; k <= j; ++k) {
            (*take)[k].place = rest.place;
            (*take)[k].heading = rest.heading;
            (*take)[k].pitch = rest.pitch;
            (*take)[k].roll = rest.roll;
          }
          i = j;
          break;
        }
      }
    }
  }
  std::vector<uint8_t> pinned(n, 0);
  pinned[0] = pinned[n - 1] = 1;
  for (size_t i = 0; i < n; ++i) {
    if (is_cut[i]) pinned[i] = 1;
  }
  for (size_t i = 1; i + 1 < n; ++i) {
    const BodyKey &a = (*take)[i - 1], &b = (*take)[i], &c = (*take)[i + 1];
    const double dt1 = static_cast<double>(b.seconds) - a.seconds;
    const double dt2 = static_cast<double>(c.seconds) - b.seconds;
    if (!(dt1 > 0.0 && dt1 <= 0.045 && dt2 > 0.0 && dt2 <= 0.045) || IsTeleportKey(a, b) || IsTeleportKey(b, c)) {
      pinned[i] = 1;
      continue;
    }
    const double d1 = Spatial(a.place, b.place), d2 = Spatial(b.place, c.place);
    if (d1 < kMoveMinSpeed * dt1 || d2 < kMoveMinSpeed * dt2) {
      pinned[i] = 1;
    }
  }
  std::vector<WalkPoint> orig(n);
  for (size_t i = 0; i < n; ++i) orig[i] = (*take)[i].place;
  constexpr double kMaxShift = 0.08;   // metres: never drifts from recorded path
  for (int pass = 0; pass < 2; ++pass) {
    std::vector<WalkPoint> next(n);
    for (size_t i = 0; i < n; ++i) next[i] = (*take)[i].place;
    for (size_t i = 1; i + 1 < n; ++i) {
      if (pinned[i]) continue;
      const BodyKey &a = (*take)[i - 1], &b = (*take)[i], &c = (*take)[i + 1];
      const double span = static_cast<double>(c.seconds) - a.seconds;
      if (!(span > 1e-6)) continue;
      const double u = (static_cast<double>(b.seconds) - a.seconds) / span;
      const double cx = static_cast<double>(c.place[0]) - a.place[0];
      const double cz = static_cast<double>(c.place[2]) - a.place[2];
      const double chord = std::hypot(cx, cz);
      if (!(chord > 0.05)) continue;
      const double tx = cx / chord, tz = cz / chord;
      const double px = a.place[0] + cx * u, pz = a.place[2] + cz * u;
      const double along = (px - b.place[0]) * tx + (pz - b.place[2]) * tz;
      const double step = 0.5 * along;
      double nx = b.place[0] + tx * step;
      double nz = b.place[2] + tz * step;
      const double dx = nx - orig[i][0], dz = nz - orig[i][2];
      const double total = std::hypot(dx, dz);
      if (total > kMaxShift) {
        const double scale = kMaxShift / total;
        nx = orig[i][0] + dx * scale;
        nz = orig[i][2] + dz * scale;
      }
      next[i][0] = static_cast<float>(nx);
      next[i][2] = static_cast<float>(nz);
    }
    for (size_t i = 1; i + 1 < n; ++i) (*take)[i].place = next[i];
  }
}

WalkPoint TakePlaceLocal(const std::vector<BodyKey>& take, const WalkPoint& from, float facing, const WalkPoint& place) {
  const double d = static_cast<double>(facing) - take.front().heading;
  const double cos_d = std::cos(d), sin_d = std::sin(d);
  const double x = static_cast<double>(place[0]) - take.front().place[0];
  const double z = static_cast<double>(place[2]) - take.front().place[2];
  return {static_cast<float>(from[0] + x * cos_d + z * sin_d),
          static_cast<float>(from[1] + (static_cast<double>(place[1]) - take.front().place[1])),
          static_cast<float>(from[2] - x * sin_d + z * cos_d)};
}

size_t TakeKeyBefore(const std::vector<BodyKey>& take, double seconds, double* f) {
  size_t k = 0;
  if (take.size() > 2) {
    const auto after = std::partition_point(take.begin() + 1, take.end() - 1,
                                            [&](const BodyKey& key) { return key.seconds <= seconds; });
    k = static_cast<size_t>(after - take.begin()) - 1;
  }
  *f = 0.0;
  if (k + 1 < take.size()) {
    const double span = static_cast<double>(take[k + 1].seconds) - take[k].seconds;
    *f = span > 0.0 ? std::clamp((seconds - take[k].seconds) / span, 0.0, 1.0) : 1.0;
  }
  return k;
}

// Samples a cleaned vehicle take using Fritsch-Carlson monotone cubic Hermite across sparse moving
// intervals (0.08 < dt <= 0.75 s) so cars glide smoothly around corners without overshooting stops
// or altering teleport steps. Dense intervals and endpoints stay exact.
WalkPoint SmoothTakePosition(const std::vector<BodyKey>& take, const WalkPoint& from, float facing, double seconds) {
  if (take.empty()) return from;
  double f = 0.0;
  const size_t k = TakeKeyBefore(take, seconds, &f);
  const BodyKey& a = take[k];
  const BodyKey& b = k + 1 < take.size() ? take[k + 1] : take[k];
  const double dt = static_cast<double>(b.seconds) - a.seconds;
  if (IsTeleportKey(a, b)) {
    f = f < 1.0 ? 0.0 : 1.0;   // with its new row, as the camera (core/view_cuts.h)
    WalkPoint place{};
    for (int c = 0; c < 3; ++c) {
      place[c] = static_cast<float>(a.place[c] + (static_cast<double>(b.place[c]) - a.place[c]) * f);
    }
    return TakePlaceLocal(take, from, facing, place);
  }
  const double dist = Spatial(a.place, b.place);
  const bool smooth = take.size() >= 3 && k + 1 < take.size() &&
                      dt > kSparseMinDt && dt <= kSparseMaxDt &&
                      dist > kMoveMinSpeed * dt &&
                      f > 0.0 && f < 1.0;
  if (!smooth) {
    WalkPoint place{};
    for (int c = 0; c < 3; ++c) {
      place[c] = static_cast<float>(a.place[c] + (static_cast<double>(b.place[c]) - a.place[c]) * f);
    }
    return TakePlaceLocal(take, from, facing, place);
  }

  const auto valid_neighbor = [&](size_t left, size_t right, double* out_dt, bool* out_stopped) -> bool {
    const BodyKey& p = take[left];
    const BodyKey& q = take[right];
    const double ndt = static_cast<double>(q.seconds) - p.seconds;
    if (!(ndt > 0.0) || ndt > kSparseMaxDt || IsTeleportKey(p, q)) return false;
    *out_dt = ndt;
    *out_stopped = Spatial(p.place, q.place) <= kMoveMinSpeed * ndt;
    return true;
  };

  double dt_prev = 0.0, dt_next = 0.0;
  bool prev_stopped = false, next_stopped = false;
  const bool has_prev = k > 0 && valid_neighbor(k - 1, k, &dt_prev, &prev_stopped);
  const bool has_next = k + 2 < take.size() && valid_neighbor(k + 1, k + 2, &dt_next, &next_stopped);

  const double f2 = f * f;
  const double f3 = f2 * f;
  const double h00 = 2.0 * f3 - 3.0 * f2 + 1.0;
  const double h10 = f3 - 2.0 * f2 + f;
  const double h01 = -2.0 * f3 + 3.0 * f2;
  const double h11 = f3 - f2;

  WalkPoint place{};
  for (int c = 0; c < 3; ++c) {
    const double p0 = a.place[c];
    const double p1 = b.place[c];
    const double s_cur = (p1 - p0) / dt;
    if (c == 1 || std::fabs(s_cur) <= 1e-9) {
      place[c] = static_cast<float>(p0 + (p1 - p0) * f);
      continue;
    }

    double m0 = s_cur;
    if (has_prev && !prev_stopped) {
      const double s_prev = (p0 - static_cast<double>(take[k - 1].place[c])) / dt_prev;
      if (s_prev * s_cur <= 0.0) {
        m0 = 0.0;
      } else {
        const double w1 = 2.0 * dt + dt_prev;
        const double w2 = dt + 2.0 * dt_prev;
        m0 = (w1 + w2) / (w1 / s_prev + w2 / s_cur);
      }
    }

    double m1 = s_cur;
    if (has_next && !next_stopped) {
      const double s_next = (static_cast<double>(take[k + 2].place[c]) - p1) / dt_next;
      if (s_cur * s_next <= 0.0) {
        m1 = 0.0;
      } else {
        const double w1 = 2.0 * dt_next + dt;
        const double w2 = dt_next + 2.0 * dt;
        m1 = (w1 + w2) / (w1 / s_cur + w2 / s_next);
      }
    }

    const double alpha = m0 / s_cur;
    const double beta = m1 / s_cur;
    const double r2 = alpha * alpha + beta * beta;
    if (r2 > 9.0) {
      const double tau = 3.0 / std::sqrt(r2);
      m0 *= tau;
      m1 *= tau;
    }

    place[c] = static_cast<float>(h00 * p0 + h10 * dt * m0 + h01 * p1 + h11 * dt * m1);
  }
  return TakePlaceLocal(take, from, facing, place);
}

// Smooth Fritsch-Carlson monotone cubic Hermite interpolation of unwrapped heading across
// multi-frame moving intervals (kSparseMinDt < dt <= kSparseMaxDt) so turning cars and
// roof/car-mounted cameras never experience yaw-rate kinks between thinned recording keys.
float SmoothTakeHeading(const std::vector<BodyKey>& take, double seconds, float linear_heading) {
  if (take.size() < 3) return linear_heading;
  double f = 0.0;
  const size_t k = TakeKeyBefore(take, seconds, &f);
  if (k + 1 >= take.size() || !(f > 0.0 && f < 1.0)) return linear_heading;
  const BodyKey& a = take[k];
  const BodyKey& b = take[k + 1];
  const double dt = static_cast<double>(b.seconds) - a.seconds;
  if (IsTeleportKey(a, b) || !(dt > kSparseMinDt && dt <= kSparseMaxDt)) return linear_heading;
  const double d_ab = Wrapped(static_cast<double>(b.heading) - a.heading);
  if (std::fabs(d_ab) <= 1e-6) return linear_heading;
  const double s_cur = d_ab / dt;

  double m0 = s_cur;
  if (k > 0) {
    const BodyKey& p = take[k - 1];
    const double dt_prev = static_cast<double>(a.seconds) - p.seconds;
    if (dt_prev > 0.0 && dt_prev <= kSparseMaxDt && !IsTeleportKey(p, a)) {
      const double s_prev = Wrapped(static_cast<double>(a.heading) - p.heading) / dt_prev;
      if (s_prev * s_cur <= 0.0) {
        m0 = 0.0;
      } else {
        const double w1 = 2.0 * dt + dt_prev;
        const double w2 = dt + 2.0 * dt_prev;
        m0 = (w1 + w2) / (w1 / s_prev + w2 / s_cur);
      }
    }
  }
  double m1 = s_cur;
  if (k + 2 < take.size()) {
    const BodyKey& q = take[k + 2];
    const double dt_next = static_cast<double>(q.seconds) - b.seconds;
    if (dt_next > 0.0 && dt_next <= kSparseMaxDt && !IsTeleportKey(b, q)) {
      const double s_next = Wrapped(static_cast<double>(q.heading) - b.heading) / dt_next;
      if (s_cur * s_next <= 0.0) {
        m1 = 0.0;
      } else {
        const double w1 = 2.0 * dt_next + dt;
        const double w2 = dt_next + 2.0 * dt;
        m1 = (w1 + w2) / (w1 / s_cur + w2 / s_next);
      }
    }
  }
  const double alpha = m0 / s_cur;
  const double beta = m1 / s_cur;
  const double r2 = alpha * alpha + beta * beta;
  if (r2 > 9.0) {
    const double tau = 3.0 / std::sqrt(r2);
    m0 *= tau;
    m1 *= tau;
  }
  const double f2 = f * f;
  const double f3 = f2 * f;
  const double h10 = f3 - 2.0 * f2 + f;
  const double h01 = -2.0 * f3 + 3.0 * f2;
  const double h11 = f3 - f2;
  return static_cast<float>(Wrapped(static_cast<double>(a.heading) + h10 * dt * m0 + h01 * d_ab + h11 * dt * m1));
}

// --- the bake ---

// A drive of a vehicle, ready to be read at any moment of it.
struct Plan {
  const Drive* drive = nullptr;
  DriveTiming timing;
  DriveBlock block;
  bool take = false;
  std::vector<BodyKey> clean_take;
  std::vector<size_t> cuts;   // the rows of the take it cuts to (TakeCuts)
  Way way;
  DriveRun run;
  Phases phases;
  const GroundProfile* profile = nullptr;
  std::vector<float> floor;
  bool buried_start = false;
};

// A vehicle of the film as the bake sees it.
struct Vehicle {
  const Item* item = nullptr;
  DriveTiming timing;
  VehicleSize size;
  VehiclePose mark;
  std::vector<Plan> plans;
  std::vector<Away> away;   // when it is out of the scene (core/away.h)
  int end = 0;
  int touchdown = -1;
  bool profiled = true;
  bool moves = false;
  std::vector<VehiclePose> wanted;   // its pose at each frame from 0 to `end`, before anything holds it
};

VehiclePose MarkPose(const Item& item) {
  VehiclePose pose;
  pose.position[0] = item.position[0];
  pose.position[1] = item.position[1] + kVehicleRest;
  pose.position[2] = item.position[2];
  pose.heading = MarkHeading(item);
  pose.pitch = static_cast<float>(item.tilt[0] * kDegree);
  pose.bank = static_cast<float>(item.tilt[1] * kDegree);
  VehicleAttitude(pose.heading, pose.pitch, pose.bank, pose.rotation);
  return pose;
}

bool SamePose(const VehiclePose& a, const VehiclePose& b) {
  for (int i = 0; i < 3; ++i) {
    if (a.position[i] != b.position[i]) return false;
  }
  for (int i = 0; i < 4; ++i) {
    if (a.rotation[i] != b.rotation[i]) return false;
  }
  return a.heading == b.heading && a.pitch == b.pitch && a.bank == b.bank;
}

bool SameTrack(const DriveTrack& a, const DriveTrack& b) {
  if (a.burnout_frames != b.burnout_frames || a.engine_off_frames != b.engine_off_frames ||
      a.siren_on_frames != b.siren_on_frames || a.radio_on_frames != b.radio_on_frames || a.horn_on_frames != b.horn_on_frames || !(a.doors == b.doors) ||
      a.grounded_frames != b.grounded_frames ||
      !(a.tyres == b.tyres) || !(a.windows == b.windows) || a.condition != b.condition || !(a.found == b.found) || a.blown != b.blown || a.blown_last != b.blown_last ||
      a.touchdown != b.touchdown || a.item != b.item || a.fps != b.fps || a.profiled != b.profiled || a.moves_from != b.moves_from ||
      a.keyed != b.keyed || a.clash.item != b.clash.item || a.clash.frame != b.clash.frame || a.clash.blocker != b.clash.blocker ||
      a.clash.still != b.clash.still || a.poses.size() != b.poses.size() || a.cuts.size() != b.cuts.size()) {
    return false;
  }
  for (size_t i = 0; i < a.cuts.size(); ++i) {
    if (a.cuts[i].since != b.cuts[i].since || a.cuts[i].frame != b.cuts[i].frame) return false;
  }
  for (size_t i = 0; i < a.poses.size(); ++i) {
    if (!SamePose(a.poses[i], b.poses[i])) return false;
  }
  return true;
}

// How far into its tilt and lift a vehicle is `s` metres along a drive of `total`: none where it sets off
// and where it stops (as it stands on its mark, or where the drive before left it), all of it a length of
// itself in.
double Ramp(double s, double total, float length) {
  const double reach = std::max(0.5, static_cast<double>(length));
  return std::clamp(std::min(s, total - s) / reach, 0.0, 1.0);
}

// The height of its way `s` metres along (on the ground the ground's, in the air never under its floor),
// before kVehicleRest.
double HeightAt(const Vehicle& v, const Plan& plan, double s) {
  const double clamped = std::clamp(s, 0.0, plan.way.total);
  const double own = PointAt(plan.way, clamped)[1];
  if (!plan.profile) return own;
  double lift = 0;
  if (plan.timing.mover == VehicleMover::Ground) {
    const float ride = RideHeight(*plan.profile, clamped, v.size.length);
    if (std::isfinite(ride)) lift = ride - own;
  } else if (plan.timing.mover == VehicleMover::Air) {
    const float floor = FloorAt(*plan.profile, plan.floor, clamped);
    if (std::isfinite(floor)) lift = std::max(0.0, floor - own);
  }
  // A rolling flight that would start underground needs clearance immediately.
  // Keep the normal ramp down to its destination, including on short paths.
  const double ramp = plan.buried_start
      ? std::clamp((plan.way.total - clamped) / std::max(0.5, static_cast<double>(v.size.length)), 0.0, 1.0)
      : Ramp(clamped, plan.way.total, v.size.length);
  return own + ramp * lift;
}

const std::vector<BodyKey>& TakeOf(const Plan& plan) { return plan.clean_take.empty() ? plan.drive->take : plan.clean_take; }

// Where a vehicle is `t` seconds into a drive, and how it leans there before easing (`pitch` and `bank`
// are what it would lean at that moment; the caller eases a flight's over time).
struct Moment {
  VehiclePose pose;
  double ramp = 0;   // Ramp: none at either end
};
Moment MomentOf(const Vehicle& v, const Plan& plan, double t, bool tilt) {
  Moment m;
  VehiclePose& pose = m.pose;
  if (plan.take) {
    const std::vector<BodyKey>& take = TakeOf(plan);
    double at = std::min(t, plan.block.seconds);
    // It stays in its last row before a cut until the first one after.
    const auto cut = std::partition_point(plan.cuts.begin(), plan.cuts.end(), [&](size_t row) { return take[row].seconds <= at; });
    if (cut != plan.cuts.end() && at > take[*cut].seconds - kSameRow) {
      at = take[*cut].seconds;
    } else if (cut != plan.cuts.end() && at > take[*cut - 1].seconds) {
      at = take[*cut - 1].seconds;
    }
    const WalkPoint pos = SmoothTakePosition(take, plan.block.from, plan.block.from_heading, at);
    pose.position[0] = pos[0];
    pose.position[1] = pos[1] + kVehicleRest;
    pose.position[2] = pos[2];
    // As the vehicle rose and leaned when it was recorded, tilt or not: it is what it did.
    float heading = take.empty() ? 0.0f : take.front().heading;
    const double turned = static_cast<double>(plan.block.from_heading) - heading;
    TakeTilt(take, at, &pose.pitch, &pose.bank, &heading);
    if (!take.empty()) heading = SmoothTakeHeading(take, at, heading);
    pose.heading = take.empty() ? plan.block.from_heading : static_cast<float>(Wrapped(heading + turned));
    VehicleAttitude(pose.heading, pose.pitch, pose.bank, pose.rotation);
    return m;
  }
  const double total = plan.way.total;
  const double s = t >= plan.block.seconds ? total : std::clamp(DriveDistanceAt(t, total, plan.run), 0.0, total);
  const WalkPoint at = PointAt(plan.way, s);
  pose.position[0] = at[0];
  pose.position[2] = at[2];
  pose.position[1] = static_cast<float>(HeightAt(v, plan, s) + kVehicleRest);
  const float course = static_cast<float>(HeadingOn(plan.way, s));
  pose.heading = s >= total && total > 0 ? plan.block.to_heading : course;
  if (FliesDirect(plan.timing)) {
    if (!plan.run.rolling_start && t < kEaseSeconds) {
      const double blend = std::clamp(t / kEaseSeconds, 0.0, 1.0);
      pose.heading = static_cast<float>(Wrapped(plan.block.from_heading +
          Wrapped(course - plan.block.from_heading) * blend * blend * (3.0 - 2.0 * blend)));
    }
  } else if (!(s > 0)) {
    pose.heading = plan.block.from_heading;
  }
  m.ramp = Ramp(s, total, v.size.length);
  if (FliesDirect(plan.timing) && plan.run.rolling_start && total > 0) {
    m.ramp = std::clamp((total - s) / std::max(0.5, static_cast<double>(v.size.length)), 0.0, 1.0);
  }
  if (tilt && m.ramp > 0) {
    if (plan.timing.mover == VehicleMover::Ground) {
      if (plan.profile) {
        pose.pitch = static_cast<float>(m.ramp * LandPitch(*plan.profile, s, v.size.length));
      }
      // Bikes lean mathematically into turns: tan(bank) = v^2 * curvature / g (right side down in a right turn).
      // Use a tight wheelbase-scaled curvature stencil so steady corners hit exact physical lean angles.
      if (plan.timing.bank_cap > 0) {
        const double speed = DriveSpeedAt(t, total, plan.run);
        const double reach = std::clamp(0.5 * plan.way.chord, 0.4, 2.0);
        const double ahead = std::min(total, s + reach), behind = std::max(0.0, s - reach);
        const double turning = -Wrapped(HeadingOn(plan.way, ahead) - HeadingOn(plan.way, behind)) / std::max(1e-6, ahead - behind);
        const double cap = plan.timing.bank_cap;
        pose.bank = static_cast<float>(std::clamp(std::atan(speed * speed * turning / kGravity), -cap, cap));
      } else if (v.item && v.item->vehicle_switches.drift) {
        // Drift mode on drawn paths: kick the rear end out proportionally to corner lateral acceleration,
        // with smooth entry/exit ramping and subtle outer-wheel body roll.
        const double speed = DriveSpeedAt(t, total, plan.run);
        const double reach = std::max(2.0, speed * 0.25);
        const double ahead = std::min(total, s + reach), behind = std::max(0.0, s - reach);
        const double turning = -Wrapped(HeadingOn(plan.way, ahead) - HeadingOn(plan.way, behind)) / std::max(1e-6, ahead - behind);
        const double lat_a = speed * speed * turning;
        if (speed > 3.0 && std::fabs(lat_a) > 1.5) {
          const double speed_blend = std::clamp((speed - 3.0) / 5.0, 0.0, 1.0);
          const double slip = std::clamp(-std::atan(lat_a / (kGravity * 0.52)) * 0.72, -0.58, 0.58) * m.ramp * speed_blend;
          pose.heading = static_cast<float>(Wrapped(pose.heading + slip));
          pose.bank = static_cast<float>(std::clamp(lat_a / kGravity * 0.04, -0.055, 0.055) * m.ramp * speed_blend);
        }
      }
    } else if (plan.timing.mover == VehicleMover::Air) {
      const double speed = DriveSpeedAt(t, total, plan.run);
      const double half = plan.way.chord / 2;
      const double rise = HeightAt(v, plan, s + half) - HeightAt(v, plan, s - half);
      const double run = Ground(PointAt(plan.way, s - half), PointAt(plan.way, s + half));
      if (plan.timing.climbs) {
        pose.pitch = static_cast<float>(std::atan2(rise, std::max(run, 1e-3)));
      } else {
        // Forward thrust must overcome drag as well as accelerate the aircraft. Use the horizontal
        // component of its route so a steep climb or descent does not pitch like level flight.
        const double horizontal = run / std::max(1e-3, std::hypot(run, rise));
        const double cruise_share = horizontal * speed / std::max(0.01, static_cast<double>(plan.timing.cruise));
        const double drag = kGravity * std::tan(plan.timing.cruise_lean) * cruise_share * cruise_share;
        const double thrust = drag + horizontal * AccelAt(t, plan.phases);
        const double forward = std::max(0.0, std::cos(Wrapped(pose.heading - course)));
        pose.pitch = static_cast<float>(-std::atan2(thrust * forward, kGravity));
      }
      pose.pitch = std::clamp(pose.pitch, -kMostAirPitch, kMostAirPitch);
      // Into a turn as a turn at that speed asks (tan bank = v^2 / (r g)), its right side down to the right.
      // Tighter curvature stencil (0.20s) preserves crisp peak banking before the C2 Hann easing pass.
      const double reach = std::max(kTurnReach, speed * 0.20);
      const double ahead = std::min(total, s + reach), behind = std::max(0.0, s - reach);
      const double turning = -Wrapped(HeadingOn(plan.way, ahead) - HeadingOn(plan.way, behind)) / std::max(1e-6, ahead - behind);
      const double cap = plan.timing.bank_cap;
      pose.bank = static_cast<float>(std::clamp(std::atan(speed * speed * turning / kGravity), -cap, cap));
    }
  }
  return m;
}

// Eases a drawn flight's pitch and bank (or a bike's corner bank) with a C2 raised-cosine (Hann) window
// over `seconds` either side of each frame, then applies each frame's endpoint ramp. Compared to a flat
// box-car average, Hann eliminates abrupt roll/pitch jerk while preserving exact steady-state bank angles.
void EaseAttitude(std::vector<VehiclePose>* poses, const std::vector<double>& ramps, const std::vector<bool>& recorded,
                  int fps, double cap, double seconds, bool ease_pitch) {
  const int n = static_cast<int>(poses->size());
  if (n <= 0) return;
  const int reach = std::max(1, static_cast<int>(std::lround(seconds * fps)));
  std::vector<double> kernel(static_cast<size_t>(2 * reach + 1), 0.0);
  double total_weight = 0.0;
  for (int d = -reach; d <= reach; ++d) {
    const double w = 0.5 + 0.5 * std::cos(kPi * static_cast<double>(d) / static_cast<double>(reach + 1));
    kernel[static_cast<size_t>(d + reach)] = w;
    total_weight += w;
  }
  std::vector<float> raw_pitch(static_cast<size_t>(n), 0.0f);
  std::vector<float> raw_bank(static_cast<size_t>(n), 0.0f);
  for (int i = 0; i < n; ++i) {
    if (!recorded[static_cast<size_t>(i)]) {
      raw_pitch[static_cast<size_t>(i)] = (*poses)[static_cast<size_t>(i)].pitch;
      raw_bank[static_cast<size_t>(i)] = (*poses)[static_cast<size_t>(i)].bank;
    }
  }
  std::vector<VehiclePose>& out = *poses;
  for (int i = 0; i < n; ++i) {
    if (recorded[static_cast<size_t>(i)]) continue;
    const int lo = std::max(0, i - reach);
    const int hi = std::min(n - 1, i + reach);
    double p_sum = 0.0, b_sum = 0.0;
    for (int j = lo; j <= hi; ++j) {
      const double w = kernel[static_cast<size_t>(j - i + reach)];
      if (ease_pitch) p_sum += w * raw_pitch[static_cast<size_t>(j)];
      b_sum += w * raw_bank[static_cast<size_t>(j)];
    }
    const double ramp = ramps[static_cast<size_t>(i)];
    VehiclePose& pose = out[static_cast<size_t>(i)];
    if (ease_pitch) {
      pose.pitch = static_cast<float>(std::clamp(ramp * (p_sum / total_weight),
                                                 -static_cast<double>(kMostAirPitch), static_cast<double>(kMostAirPitch)));
      if (!(ramp > 0)) pose.pitch = 0;
    }
    pose.bank = static_cast<float>(std::clamp(ramp * (b_sum / total_weight), -cap, cap));
    if (!(ramp > 0)) pose.bank = 0;
  }
}

// Where a drawn flight meets a recorded one it comes out of the recorded lean, or goes into it, over kEaseSeconds: in its own
// frames, half of them each for a short one between two recorded.
void MeetTheRecorded(std::vector<VehiclePose>* poses, const std::vector<bool>& recorded, int fps) {
  const size_t n = poses->size(), most = static_cast<size_t>(std::max(1L, std::lround(kEaseSeconds * fps)));
  for (size_t from = 0; from < n;) {
    size_t end = from;
    while (end < n && recorded[end] == recorded[from]) ++end;
    const bool after = from > 0, before = end < n;
    if (!recorded[from] && (after || before)) {
      const size_t reach = std::min(most, after && before ? (end - from) / 2 : end - from);
      const auto lean = [&](size_t frame, const VehiclePose& met, size_t away) {
        const double near_it = 1.0 - static_cast<double>(away) / static_cast<double>(reach + 1);
        const double share = near_it * near_it * (3.0 - 2.0 * near_it);
        VehiclePose& pose = (*poses)[frame];
        pose.pitch += static_cast<float>(share * (met.pitch - pose.pitch));
        pose.bank = static_cast<float>(Wrapped(pose.bank + share * Wrapped(met.bank - pose.bank)));
      };
      for (size_t k = 0; k < reach; ++k) {
        if (after) lean(from + k, (*poses)[from - 1], k + 1);
        if (before) lean(end - 1 - k, (*poses)[end], k + 1);
      }
    }
    from = end;
  }
}

// Bake the loss of control and the frame where the helicopter hits the ground.
void SpinOut(Vehicle* v, int fps) {
  const int start = v->item->spin_out;
  if (start < 0 || start >= v->end || v->plans.empty() || start < v->plans.front().block.start) return;
  VehicleKind kind;
  if (!ParseVehicleKind(v->item->kit, &kind) || GoesAs(kind) != VehicleGroup::Helicopters) return;
  const VehiclePose entry = v->wanted[start];
  const Plan* active = &v->plans.front();
  for (const Plan& plan : v->plans) if (plan.block.start <= start) active = &plan;
  float ground = v->mark.position[1];
  if (active->profile && !active->take) {
    const double t0 = static_cast<double>(start - active->block.start) / fps;
    const double s0 = DriveDistanceAt(t0, active->way.total, active->run);
    const float y0 = ProfileHeight(*active->profile, s0);
    // Also sample terrain slightly ahead along the coast direction so a spin-out gliding uphill
    // never clips beneath rising ground.
    const double coast_est = DriveSpeedAt(t0, active->way.total, active->run) / 1.35;
    const float y1 = ProfileHeight(*active->profile, std::min(active->way.total, s0 + coast_est));
    float surface = y0;
    if (std::isfinite(y1) && (!std::isfinite(surface) || y1 > surface)) surface = y1;
    if (std::isfinite(surface)) ground = surface + kVehicleRest;
  }
  ground += kSpinOutClearance;
  const double drop = entry.position[1] - ground;
  if (drop <= 0) return;
  const double duration = std::clamp(std::sqrt(2.0 * drop / kGravity), 1.0, 6.0);
  const int steps = std::max(1, static_cast<int>(std::ceil(duration * fps)));
  const int end = start + steps;
  const VehiclePose next = v->wanted[start + 1];
  v->touchdown = end;
  v->end = std::max(v->end, end);
  v->wanted.resize(static_cast<size_t>(v->end) + 1);
  for (int f = start + 1; f <= v->end; ++f) {
    const double p = std::min(1.0, static_cast<double>(f - start) / steps);
    const double t = p * duration;
    const double angle = 2 * kPi * duration * 0.78 * p * p * (2 - p);
    const double curl = 1.5 * p * p;
    VehiclePose& pose = v->wanted[f];
    pose = entry;
    const double coast = (1 - std::exp(-1.35 * t)) / 1.35;
    pose.position[0] += static_cast<float>((next.position[0] - entry.position[0]) * fps * coast + curl * std::sin(angle));
    pose.position[2] += static_cast<float>((next.position[2] - entry.position[2]) * fps * coast + curl * (std::cos(angle) - 1));
    pose.position[1] -= static_cast<float>(drop * p * p);
    pose.heading = static_cast<float>(Wrapped(entry.heading + angle));
    pose.pitch += static_cast<float>(p * (0.28 * std::sin(angle) - 0.24));
    // Bank into the spin without adding a full roll to an already banked approach.
    pose.bank = std::clamp(entry.bank + static_cast<float>(p * (0.95 + 0.32 * std::sin(angle * 0.5))),
                           -1.16f, 1.16f);
    pose.pitch = std::clamp(pose.pitch, -0.95f, 0.95f);
    // Carry the bank and angular momentum into contact. The native wreck
    // takes over here, including during a seek to a later frame.
    if (f >= end) pose.position[1] = ground;
  }
}

// The poses a vehicle wants at each frame of its track, nothing holding it.
void WantedPoses(Vehicle* v, int fps, bool tilt) {
  const int frames = v->end + 1;
  v->wanted.assign(static_cast<size_t>(frames), v->mark);
  std::vector<double> ramps(static_cast<size_t>(frames), 0.0);
  // Before its first drive it stands on its mark, which a recorded one has as it began.
  std::vector<bool> recorded(static_cast<size_t>(frames), !v->plans.empty() && v->plans.front().take);
  size_t next = 0;
  int current = -1;
  for (int f = 0; f < frames; ++f) {
    while (next < v->plans.size() && v->plans[next].block.start <= f) current = static_cast<int>(next++);
    if (current < 0) continue;
    const Plan& plan = v->plans[static_cast<size_t>(current)];
    const double t = std::min(plan.block.seconds, static_cast<double>(f - plan.block.start) / fps);
    const Moment m = MomentOf(*v, plan, t, tilt);
    v->wanted[static_cast<size_t>(f)] = m.pose;
    ramps[static_cast<size_t>(f)] = m.ramp;
    // One along the ground (Drive::as_a_car) lies as that has it, and is no flight to ease either.
    recorded[static_cast<size_t>(f)] = plan.take || plan.timing.mover != v->timing.mover;
  }
  if (v->timing.mover == VehicleMover::Air && tilt) {
    EaseAttitude(&v->wanted, ramps, recorded, fps, v->timing.bank_cap, kEaseSeconds, true);
  } else if (v->timing.mover == VehicleMover::Ground && v->timing.bank_cap > 0 && tilt) {
    EaseAttitude(&v->wanted, ramps, recorded, fps, v->timing.bank_cap, 0.25, false);
  }
  if (v->timing.mover == VehicleMover::Air) MeetTheRecorded(&v->wanted, recorded, fps);
  if (v->timing.mover == VehicleMover::Air) SpinOut(v, fps);
  for (VehiclePose& pose : v->wanted) VehicleAttitude(pose.heading, pose.pitch, pose.bank, pose.rotation);
}

bool OnOwnSoldier(const DriveWorld& world, const VehiclePose& pose, VehicleSize size) {
  if (!world.has_own) return false;
  if (std::fabs(pose.position[1] - kVehicleRest - world.own[1]) > kVehicleApartInHeight) return false;
  return OnVehicleFootprint(world.own, pose.position, pose.heading, size, kOwnSoldierRadius + kVehicleClearance);
}

}  // namespace

// --- timing ---

DriveTiming DriveTimingOf(const std::string& path) {
  VehicleKind kind;
  const bool known = ParseVehicleKind(path, &kind);
  const VehicleGroup goes_as = GoesAs(kind);
  if (known && goes_as == VehicleGroup::Tanks) return Row(VehicleMover::Ground, 8, 1, 19, 1.5f, 3, false, 0, 0, false);
  if (known && goes_as == VehicleGroup::Helicopters) return Row(VehicleMover::Air, 20, 0.5f, 80, 2.5f, 2.5f, false, 30, 14, false);
  if (known && goes_as == VehicleGroup::Jets) return Row(VehicleMover::Air, 120, 60, 300, 8, 8, true, 60, 0, true);
  // The city's planes fly like BF6 Director jets/planes: rolling flight, 60 deg sweeping banks,
  // smooth 3D climb/dive pitch, and high top speed; its drones (planes under 3 m) fly as drones.
  if (known && goes_as == VehicleGroup::Planes && !IsCityDrone(path)) {
    DriveTiming plane = Row(VehicleMover::Air, 60, 15, 220, 6, 6, true, 60, 0, true);
    plane.starts_aloft = true;
    return plane;
  }
  if (known && goes_as == VehicleGroup::Bikes && LeansToTurn(path)) {
    const bool bicycle = kind.model == "bmx" || kind.model == "cruiser" || kind.model == "scorcher" ||
                         kind.model == "tribike" || kind.model == "eboost";
    return Row(VehicleMover::Ground, bicycle ? 7.0f : 16.0f, 1.0f, bicycle ? 16.0f : 48.0f,
               bicycle ? 2.0f : 4.0f, bicycle ? 4.0f : 7.0f, false, bicycle ? 32.0 : 48.0, 0, false);
  }
  const DriveTiming car = Row(VehicleMover::Ground, 14, 1, 33, 3, 6, false, 0, 0, false);
  switch (MoverOf(path)) {
    case VehicleMover::Water: return Row(VehicleMover::Water, 10, 1, 20, 2, 3, false, 0, 0, false);
    case VehicleMover::Air: return Row(VehicleMover::Air, 8, 0.5f, 20, 4, 4, false, 20, 10, false);   // a drone
    case VehicleMover::Fixed: {
      DriveTiming fixed = car;
      fixed.mover = VehicleMover::Fixed;
      return fixed;
    }
    case VehicleMover::Ground: break;
  }
  return car;
}

DriveTiming DriveTimingOf(const std::string& path, const Drive& drive) {
  const DriveTiming own = DriveTimingOf(path);
  if (!drive.as_a_car || !ListedAmongCars(path)) return own;
  DriveTiming car = DriveTimingOf(std::string());
  car.on_water = own.mover == VehicleMover::Water;
  return car;
}

float DriveSpeed(const Drive& drive, const DriveTiming& timing) {
  if (!std::isfinite(drive.speed) || !(drive.speed > 0)) return timing.cruise;
  return std::clamp(drive.speed, timing.slowest, std::max(timing.slowest, timing.fastest));
}

Drive NewDrive(const DriveTiming& timing) {
  Drive drive;
  drive.curve = timing.mover == VehicleMover::Air ? kFlightCurve : kDriveCurve;
  drive.speed = 0;
  drive.rolling_start = drive.rolling_end = timing.rolling;
  return drive;
}

DriveRun RunOf(const Drive& drive, const DriveTiming& timing) {
  DriveRun run;
  run.speed = DriveSpeed(drive, timing);
  run.accel = timing.accel;
  run.decel = timing.decel;
  run.rolling_start = drive.rolling_start;
  run.rolling_end = drive.rolling_end;
  return run;
}

double DriveSeconds(double metres, const DriveRun& run) {
  const Phases p = PhasesOf(metres, run);
  return p.metres > 0 ? p.up_t + p.cruise_t + p.down_t : 0.0;
}

double DriveDistanceAt(double seconds, double metres, const DriveRun& run) {
  const Phases p = PhasesOf(metres, run);
  if (!(p.metres > 0) || !(seconds > 0)) return 0;
  double t = seconds;
  if (t < p.up_t) {
    const double x = t / p.up_t;
    return p.up_d * (2 * x * x * x - x * x * x * x);
  }
  t -= p.up_t;
  if (t < p.cruise_t) return std::min(metres, p.up_d + p.peak * t);
  t -= p.cruise_t;
  if (t < p.down_t) {
    const double y = 1.0 - t / p.down_t;
    return std::clamp(metres - p.down_d * (2 * y * y * y - y * y * y * y), 0.0, metres);
  }
  return metres;
}

double DriveSpeedAt(double seconds, double metres, const DriveRun& run) {
  const Phases p = PhasesOf(metres, run);
  if (!(p.metres > 0)) return 0;
  if (seconds < 0) return p.start_v;
  double t = seconds;
  if (t < p.up_t) {
    const double x = t / p.up_t;
    return p.peak * (3 * x * x - 2 * x * x * x);
  }
  t -= p.up_t;
  if (t < p.cruise_t) return p.peak;
  t -= p.cruise_t;
  if (t < p.down_t) {
    const double y = 1.0 - t / p.down_t;
    return p.peak * (3 * y * y - 2 * y * y * y);
  }
  return 0;
}

float SpeedForSeconds(double metres, double seconds, const Drive& drive, const DriveTiming& timing) {
  const double lo = std::max(0.01, static_cast<double>(timing.slowest));
  const double hi = std::max(lo, static_cast<double>(timing.fastest));
  if (!(metres > 0)) return DriveSpeed(drive, timing);
  DriveRun run = RunOf(drive, timing);
  const auto time_at = [&](double speed) {
    run.speed = speed;
    return DriveSeconds(metres, run);
  };
  // Its time only shortens as it goes faster, and stops shortening at the speed a short drive peaks at.
  double target = time_at(hi);
  if (seconds > target) target = seconds;
  if (time_at(lo) <= target) return static_cast<float>(lo);
  double slow = lo, fast = hi;   // time_at(slow) > target >= time_at(fast)
  for (int i = 0; i < 100; ++i) {
    const double middle = 0.5 * (slow + fast);
    if (time_at(middle) <= target) {
      fast = middle;
    } else {
      slow = middle;
    }
  }
  return static_cast<float>(fast);
}

// --- the path ---

std::vector<WalkPoint> DrivePath(const WalkPoint& from, float from_heading, const Drive& drive, float length,
                                const DriveTiming& timing) {
  if (drive.points.empty()) return {};
  if (FliesDirect(timing) || (timing.mover == VehicleMover::Air && timing.starts_aloft && drive.rolling_start)) {
    return RoundedFlightPath(from, drive.points, drive.curve);
  }
  std::vector<WalkPoint> points;
  points.reserve(drive.points.size() + 1);
  const double first = Ground(from, drive.points.front());
  const double lead = std::min(0.5 * static_cast<double>(length), 0.5 * first);
  if (std::isfinite(lead) && lead >= kDriveLeadIn) {
    WalkPoint in = Ahead(from, from_heading, lead);
    in[1] = static_cast<float>(from[1] + (static_cast<double>(drive.points.front()[1]) - from[1]) * lead / first);
    points.push_back(in);
  }
  points.insert(points.end(), drive.points.begin(), drive.points.end());
  return timing.mover == VehicleMover::Air ? RoundedFlightPath(from, points, drive.curve)
                                           : RoundedPath(from, points, drive.curve);
}

// --- blocks ---

std::vector<DriveBlock> DriveBlocks(const Item& item, int fps) {
  std::vector<DriveBlock> blocks;
  blocks.reserve(item.drives.size());
  const int rate = std::max(1, fps);
  const float length = VehicleSizeOf(item.kit).length;
  WalkPoint at = MarkOf(item);
  float facing = MarkHeading(item);
  for (const Drive& drive : item.drives) {
    const DriveTiming timing = DriveTimingOf(item.kit, drive);
    DriveBlock block;
    block.start = drive.start;
    if (&drive == &item.drives.front() && SetsOffAloft(timing, drive, at)) at[1] = drive.points.front()[1];
    block.from = at;
    block.from_heading = facing;
    if (IsTakeDrive(drive)) {
      block.seconds = TakeSeconds(drive.take);
      block.metres = TakeMetres(drive.take, block.seconds);
      const OnPath end = TakeAt(drive.take, at, facing, block.seconds);
      block.to = end.position;
      block.to_heading = end.heading;
    } else {
      const Way way = WayForDrive(at, facing, drive, timing, length);
      block.metres = way.total;
      block.seconds = DriveSeconds(block.metres, RunOf(drive, timing));
      block.to = drive.points.empty() ? at : drive.points.back();
      block.to_heading = block.metres > kSamePlace ? static_cast<float>(HeadingOn(way, way.total)) : facing;
    }
    block.frames = std::max(1, static_cast<int>(std::ceil(block.seconds * rate - 1e-9)));
    blocks.push_back(block);
    at = block.to;
    facing = block.to_heading;
  }
  return blocks;
}

std::vector<DriveBlock> DriveTimes(const Item& item, int fps) {
  if (!std::all_of(item.drives.begin(), item.drives.end(), IsTakeDrive)) return DriveBlocks(item, fps);
  // Only takes: each lasts as long as it was recorded, wherever it sets off.
  std::vector<DriveBlock> blocks;
  blocks.reserve(item.drives.size());
  const int rate = std::max(1, fps);
  for (const Drive& drive : item.drives) {
    DriveBlock block;
    block.start = drive.start;
    block.seconds = TakeSeconds(drive.take);
    block.frames = std::max(1, static_cast<int>(std::ceil(block.seconds * rate - 1e-9)));
    blocks.push_back(block);
  }
  return blocks;
}

namespace {

// What a vehicle's blocks are worked out from. Of a take: how long it is, where it lies in memory, and its ends (it is only
// ever replaced as a whole).
uint64_t BlocksMadeOf(const Item& item, int fps) {
  uint64_t h = MixText(MixInt(kHashStart, fps), item.kit);
  h = MixFloat(h, VehicleSizeOf(item.kit).length);     // the city's sizes are read while the game runs
  h = MixFloat(h, DriveTimingOf(item.kit).cruise);   // and with them what is a drone
  for (const float v : item.position) h = MixFloat(h, v);
  h = MixFloat(h, item.heading);
  for (const Drive& drive : item.drives) {
    h = MixInt(h, drive.start);
    h = MixFloat(h, drive.curve);
    h = MixFloat(h, drive.speed);
    h = MixInt(h, (drive.rolling_start ? 1 : 0) | (drive.rolling_end ? 2 : 0) | (drive.as_a_car ? 4 : 0));
    h = MixInt(h, static_cast<int64_t>(drive.points.size()));
    for (const WalkPoint& point : drive.points) {
      for (const float v : point) h = MixFloat(h, v);
    }
    h = MixInt(h, static_cast<int64_t>(drive.take.size()));
    if (drive.take.empty()) continue;
    h = MixInt(h, static_cast<int64_t>(reinterpret_cast<uintptr_t>(drive.take.data())));
    for (const BodyKey* key : {&drive.take.front(), &drive.take.back()}) {
      h = MixFloat(h, key->seconds);
      for (const float v : key->place) h = MixFloat(h, v);
      h = MixFloat(h, key->heading);
    }
  }
  return h;
}

}  // namespace

std::vector<DriveBlock> KeptDriveBlocks::Of(const Document& doc, const Item& item, int fps) {
  if (doc.serial() != serial_ || doc.revision() != revision_ || doc.shot_index() != shot_) {
    kept_.clear();
    serial_ = doc.serial();
    revision_ = doc.revision();
    shot_ = doc.shot_index();
  }
  const uint64_t made_of = BlocksMadeOf(item, fps);
  const auto [kept, fresh] = kept_.try_emplace(item.id);
  if (fresh || kept->second.made_of != made_of) {
    kept->second.blocks = DriveBlocks(item, fps);
    kept->second.made_of = made_of;
    ++made_;
  }
  return kept->second.blocks;
}

int DrivesEnd(const std::vector<DriveBlock>& blocks) {
  int end = 0;
  for (const DriveBlock& block : blocks) end = std::max(end, block.start + block.frames);
  return end;
}

int DriveAt(const std::vector<DriveBlock>& blocks, double time) {
  for (size_t i = 0; i < blocks.size(); ++i) {
    if (time >= blocks[i].start && time < static_cast<double>(blocks[i].start) + blocks[i].frames) return static_cast<int>(i);
  }
  return -1;
}

void SettleDrives(Item* item, int fps) {
  if (!item) return;
  std::stable_sort(item->drives.begin(), item->drives.end(), [](const Drive& a, const Drive& b) { return a.start < b.start; });
  const std::vector<DriveBlock> blocks = DriveBlocks(*item, fps);
  int free_from = 0;
  for (size_t i = 0; i < item->drives.size(); ++i) {
    Drive& drive = item->drives[i];
    drive.start = std::max(drive.start, free_from);
    free_from = drive.start + blocks[i].frames;
  }
}

int PlaceDrive(Item* item, Drive drive, int fps) {
  if (!item) return -1;
  SettleDrives(item, fps);
  const auto at = std::upper_bound(item->drives.begin(), item->drives.end(), drive.start,
                                   [](int start, const Drive& d) { return start < d.start; });
  const int index = static_cast<int>(at - item->drives.begin());
  item->drives.insert(at, std::move(drive));
  SettleDrives(item, fps);
  return index;
}

// --- the ground ---

bool ProfileKey::operator<(const ProfileKey& other) const {
  if (item != other.item) return item < other.item;
  if (drive != other.drive) return drive < other.drive;
  return path_hash < other.path_hash;
}

bool ProfileKey::operator==(const ProfileKey& other) const {
  return item == other.item && drive == other.drive && path_hash == other.path_hash;
}

void OwnSoldierSpot(const float raw[3], float out[3]) {
  for (int i = 0; i < 3; ++i) out[i] = std::isfinite(raw[i]) ? std::round(raw[i]) : 0.0f;
}

std::vector<ProfileWant> ProfilesWanted(const std::vector<Item>& items, int fps, const DriveWorld& world) {
  std::vector<ProfileWant> wanted;
  for (const Item& item : items) {
    if (item.kind != ItemKind::Vehicle || item.drives.empty()) continue;
    const float length = VehicleSizeOf(item.kit).length;
    const std::vector<DriveBlock> blocks = DriveBlocks(item, fps);
    for (size_t k = 0; k < item.drives.size(); ++k) {
      const Drive& drive = item.drives[k];
      const DriveBlock& block = blocks[k];
      const DriveTiming timing = DriveTimingOf(item.kit, drive);
      const bool air = timing.mover == VehicleMover::Air;
      if (!air && timing.mover != VehicleMover::Ground) continue;
      if (IsTakeDrive(drive) || !(block.metres > kSamePlace)) continue;
      ProfileWant want;
      want.key = ProfileKey{item.id, static_cast<int>(k), PathHash(timing, block.from, block.from_heading, drive, length)};
      if (world.profiles.count(want.key)) continue;
      const Way way = WayForDrive(block.from, block.from_heading, drive, timing, length);
      const double span = way.total + length;
      const int steps = std::max(1, static_cast<int>(std::ceil(span / kProfileStep - 1e-9)));
      want.begins = -0.5f * length;
      want.step = static_cast<float>(span / steps);
      want.over = air ? kAirLookOver : kProfileOver;
      want.retry = air ? 0.0f : kProfileRetry;
      want.water = timing.on_water;
      want.probes.reserve(static_cast<size_t>(steps) + 1);
      for (int i = 0; i <= steps; ++i) {
        const WalkPoint p = PointAt(way, want.begins + static_cast<double>(want.step) * i);
        want.probes.push_back({p[0], p[2], p[1]});
      }
      wanted.push_back(std::move(want));
    }
  }
  return wanted;
}

ProfileReader::ProfileReader(ProfileWant want) : want_(std::move(want)) {
  heights_.assign(want_.probes.size(), std::numeric_limits<float>::quiet_NaN());
  joined_.assign(want_.probes.size(), 0);
  look_.resize(want_.probes.size());
  std::iota(look_.begin(), look_.end(), size_t{0});
}

ProfileReader::ProfileReader(ProfileWant want, std::vector<float> heights, std::vector<size_t> look, std::vector<uint8_t> joined)
    : want_(std::move(want)), heights_(std::move(heights)), look_(std::move(look)), joined_(std::move(joined)) {
  heights_.resize(want_.probes.size(), std::numeric_limits<float>::quiet_NaN());
  joined_.resize(want_.probes.size(), 0);
  look_.erase(std::remove_if(look_.begin(), look_.end(), [&](size_t i) { return i >= heights_.size(); }), look_.end());
  Before();
}

void ProfileReader::Before() {
  for (; next_ < look_.size() && passed_ < look_[next_]; ++passed_) {
    if (std::isnan(heights_[passed_])) continue;
    found_any_ = true;
    last_ = passed_;
  }
}

bool ProfileReader::GoesOn() const { return found_any_ && joined_[last_] && look_[next_] - last_ <= kNextTo; }

float ProfileReader::Base() const {
  const size_t i = look_[next_];
  const float path = want_.probes[i][2];
  const bool again = !std::isnan(heights_[i]);
  if (attempt_ == 2) return std::max(path, heights_[i]);
  if (found_any_ && (!again || GoesOn())) return std::max(path, heights_[last_]);
  return again && joined_[i] ? std::max(path, heights_[i]) : path;
}

bool ProfileReader::NextCast(Cast* out) const {
  if (next_ >= look_.size() || !out) return false;
  const std::array<float, 3>& probe = want_.probes[look_[next_]];
  out->x = probe[0];
  out->z = probe[1];
  out->from_y = Base() + (attempt_ == 1 ? want_.retry : want_.over);
  // Down to the same depth under the path whichever height it looks from.
  out->depth = out->from_y - probe[2] + (kProfileDepth - want_.over);
  return true;
}

void ProfileReader::Took(bool hit, float y, float water) {
  if (next_ >= look_.size()) return;
  const size_t i = look_[next_];
  const bool again = !std::isnan(heights_[i]);
  // Water over where it looked from is over something it goes under.
  if (Cast cast; hit && want_.water && water > y && NextCast(&cast) && water <= cast.from_y) y = water;
  if (hit && std::isfinite(y)) {
    // No step up or down: from the ground next to it, or from the path's own height, or from what was joined here before.
    const float base = Base();
    const float from = GoesOn() ? heights_[last_] : base;
    const bool goes_on = GoesOn() || base == want_.probes[i][2] || (again && joined_[i]);
    joined_[i] = attempt_ == 0 && goes_on && std::fabs(y - from) <= want_.over;
    heights_[i] = y;
  } else if (attempt_ == 0 && want_.retry > 0) {
    attempt_ = 1;
    return;
  } else if (again && attempt_ < 2) {
    attempt_ = 2;
    return;
  }
  ++next_;
  attempt_ = 0;
  Before();
}

bool ProfileReader::Done() const { return next_ >= look_.size(); }

GroundProfile ProfileOf(const ProfileWant& want, const std::vector<float>& heights) {
  GroundProfile profile;
  profile.begins = want.begins;
  profile.step = want.step;
  profile.heights = heights;
  for (size_t i = 1; i + 1 < heights.size(); ++i) {
    if (std::isnan(heights[i]) && std::isfinite(heights[i - 1]) && std::isfinite(heights[i + 1])) {
      profile.heights[i] = 0.5f * (heights[i - 1] + heights[i + 1]);
    }
  }
  return profile;
}

float ProfileHeight(const GroundProfile& profile, double metres) {
  const float none = std::numeric_limits<float>::quiet_NaN();
  const size_t n = profile.heights.size();
  if (n == 0 || !(profile.step > 0) || !std::isfinite(metres)) return none;
  const double x = (metres - profile.begins) / profile.step;
  if (x < -1e-6 || x > static_cast<double>(n - 1) + 1e-6) return none;
  const size_t i = std::min(static_cast<size_t>(std::max(0.0, std::floor(x))), n - 1);
  const double f = std::clamp(x - static_cast<double>(i), 0.0, 1.0);
  if (f == 0.0 || i + 1 >= n) return profile.heights[i];
  return static_cast<float>(profile.heights[i] + (static_cast<double>(profile.heights[i + 1]) - profile.heights[i]) * f);
}

float RideHeight(const GroundProfile& profile, double metres, float length) {
  const float under = ProfileHeight(profile, metres);
  const float back = ProfileHeight(profile, metres - 0.5 * length);
  const float front = ProfileHeight(profile, metres + 0.5 * length);
  float ends = std::numeric_limits<float>::quiet_NaN();
  if (std::isfinite(back) && std::isfinite(front)) {
    ends = 0.5f * (back + front);
  } else if (std::isfinite(back)) {
    ends = back;
  } else if (std::isfinite(front)) {
    ends = front;
  }
  if (std::isfinite(under) && std::isfinite(ends)) return std::max(under, ends);
  return std::isfinite(under) ? under : ends;
}

float LandPitch(const GroundProfile& profile, double metres, float length) {
  const float back = ProfileHeight(profile, metres - 0.5 * length);
  const float front = ProfileHeight(profile, metres + 0.5 * length);
  if (!std::isfinite(back) || !std::isfinite(front) || !(length > 0)) return 0;
  const float pitch = static_cast<float>(std::atan2(static_cast<double>(front) - back, static_cast<double>(length)));
  return std::clamp(pitch, -kMostLandPitch, kMostLandPitch);
}

// --- the track ---

bool DriveTrack::FliesAt(double frame) const {
  return flies && (std::upper_bound(grounded_frames.begin(), grounded_frames.end(), frame) - grounded_frames.begin()) % 2 == 0;
}

bool DriveTrack::Burning(double frame) const {
  return (std::upper_bound(burnout_frames.begin(), burnout_frames.end(), frame) - burnout_frames.begin()) % 2 != 0;
}

bool DriveTrack::EngineOff(double frame) const {
  return (std::upper_bound(engine_off_frames.begin(), engine_off_frames.end(), frame) - engine_off_frames.begin()) % 2 != 0;
}

bool DriveTrack::SirenOn(double frame) const {
  return (std::upper_bound(siren_on_frames.begin(), siren_on_frames.end(), frame) - siren_on_frames.begin()) % 2 != 0;
}

bool DriveTrack::RadioOn(double frame) const {
  return (std::upper_bound(radio_on_frames.begin(), radio_on_frames.end(), frame) - radio_on_frames.begin()) % 2 != 0;
}

bool DriveTrack::HornOn(double frame) const {
  return (std::upper_bound(horn_on_frames.begin(), horn_on_frames.end(), frame) - horn_on_frames.begin()) % 2 != 0;
}

namespace {

// The first cut after `from` and up to `to`; none, null.
const DriveCut* CutIn(const DriveTrack& track, double from, double to) {
  const auto cut = std::partition_point(track.cuts.begin(), track.cuts.end(), [&](const DriveCut& one) { return one.frame <= from; });
  return cut != track.cuts.end() && cut->frame <= to ? &*cut : nullptr;
}

// `gone` frames of the `span` there are from one pose to the other; past them, the other.
VehiclePose Between(const VehiclePose& a, const VehiclePose& b, double gone, double span) {
  if (!(gone > 0)) return a;
  if (!(gone < span)) return b;
  const double f = gone / span;
  VehiclePose out;
  for (int k = 0; k < 3; ++k) out.position[k] = static_cast<float>(a.position[k] + (static_cast<double>(b.position[k]) - a.position[k]) * f);
  const float leans[3] = {a.pitch, a.bank, a.heading}, leans_next[3] = {b.pitch, b.bank, b.heading};
  float at[3];
  AttitudeBetween(leans, leans_next, f, at);
  out.pitch = at[0];
  out.bank = at[1];
  out.heading = at[2];
  double dot = 0;
  for (int k = 0; k < 4; ++k) dot += static_cast<double>(a.rotation[k]) * b.rotation[k];
  const double sign = dot < 0 ? -1.0 : 1.0;   // q and -q are one turn: the short way
  double q[4], length = 0;
  for (int k = 0; k < 4; ++k) {
    q[k] = a.rotation[k] + (sign * b.rotation[k] - a.rotation[k]) * f;
    length += q[k] * q[k];
  }
  length = std::sqrt(length);
  for (int k = 0; k < 4; ++k) out.rotation[k] = static_cast<float>(length > 1e-12 ? q[k] / length : a.rotation[k]);
  return out;
}

}  // namespace

VehiclePose TrackAt(const DriveTrack& track, double frame) {
  if (track.poses.empty()) return {};
  if (!(frame > 0)) return track.poses.front();
  const double last = static_cast<double>(track.poses.size() - 1);
  if (frame >= last) return track.poses.back();
  const size_t i = static_cast<size_t>(std::floor(frame));
  const double f = frame - static_cast<double>(i);
  if (f == 0.0) return track.poses[i];
  if (const DriveCut* cut = CutIn(track, static_cast<double>(i), static_cast<double>(i) + 1)) {
    if (frame < cut->frame) return Between(track.poses[i], cut->before, frame - i, std::max(0.0, cut->since - i));
    // Of two cuts in one frame, the last one it is past.
    while (cut + 1 < track.cuts.data() + track.cuts.size() && (cut + 1)->frame <= frame) ++cut;
    return Between(cut->after, track.poses[i + 1], frame - cut->frame, static_cast<double>(i) + 1 - cut->frame);
  }
  return Between(track.poses[i], track.poses[i + 1], f, 1.0);
}

float TrackTravelAt(const DriveTrack& track, double frame) {
  if (track.travel.empty()) return 0.0f;
  if (!(frame > 0.0)) return track.travel.front();
  const double last = static_cast<double>(track.travel.size() - 1);
  if (frame >= last) return track.travel.back();
  const size_t i = static_cast<size_t>(std::floor(frame));
  const double f = frame - static_cast<double>(i);
  return static_cast<float>(track.travel[i] + (static_cast<double>(track.travel[i + 1]) - track.travel[i]) * f);
}

namespace {

// Where the side of a cut that `frame` is on begins and ends: the row it cut to, and the last row before the next cut, in which
// it stands until then.
void SideOf(const DriveTrack& track, double frame, double* begins, double* ends) {
  const auto ahead = std::partition_point(track.cuts.begin(), track.cuts.end(), [&](const DriveCut& one) { return one.frame <= frame; });
  *begins = ahead == track.cuts.begin() ? 0.0 : (ahead - 1)->frame;
  *ends = ahead == track.cuts.end() ? static_cast<double>(track.poses.size() - 1) : std::max(*begins, ahead->since);
}

// The stretch a speed at `frame` is read from, half a frame either side of it, on its own side of a cut: what is on the other has
// nothing to do with it. No less than half a frame of it, where that side has as much.
void StretchAt(const DriveTrack& track, double frame, double* from, double* to) {
  double begins = 0, ends = 0;
  SideOf(track, frame, &begins, &ends);
  *from = std::max(begins, std::min(frame, ends) - 0.5);
  *to = std::min(ends, std::max(frame, begins) + 0.5);
}

}  // namespace

void TrackMotion(const DriveTrack& track, double frame, double rate, float velocity[3], float spin[3]) {
  for (int k = 0; k < 3; ++k) velocity[k] = spin[k] = 0;
  if (track.poses.size() < 2 || !std::isfinite(rate) || std::fabs(rate) <= 1e-9 || !(frame >= 0)) return;
  const double last = static_cast<double>(track.poses.size() - 1);
  if (frame >= last) return;
  double from = 0, to = 0;
  StretchAt(track, frame, &from, &to);
  const double span = to - from;
  if (!(span > 0)) return;
  // Signed `rate` (frames/sec): negative when scrubbing backwards so wheels roll in reverse.
  const double inv_seconds = rate / span;
  const VehiclePose a = TrackAt(track, from), b = TrackAt(track, to);
  for (int k = 0; k < 3; ++k) velocity[k] = static_cast<float>((static_cast<double>(b.position[k]) - a.position[k]) * inv_seconds);
  // The turn from a to b: b * conj(a), the short way round.
  const double ax = -a.rotation[0], ay = -a.rotation[1], az = -a.rotation[2], aw = a.rotation[3];
  const double bx = b.rotation[0], by = b.rotation[1], bz = b.rotation[2], bw = b.rotation[3];
  double d[4] = {bw * ax + bx * aw + by * az - bz * ay, bw * ay - bx * az + by * aw + bz * ax,
                 bw * az + bx * ay - by * ax + bz * aw, bw * aw - bx * ax - by * ay - bz * az};
  if (d[3] < 0) {
    for (double& q : d) q = -q;
  }
  const double sine = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
  if (sine < 1e-12) return;
  const double angle = 2.0 * std::atan2(sine, d[3]);
  for (int k = 0; k < 3; ++k) spin[k] = static_cast<float>(d[k] / sine * angle * inv_seconds);
}

DriveStep StepAlong(const DriveTrack& track, double frame, double film_frames, double world_seconds, int fps) {
  DriveStep step;
  step.to = TrackAt(track, frame);
  step.from = step.to;
  if (track.poses.empty()) return step;
  double begins = frame, ends = frame, seconds = world_seconds;
  // A step of the world far shorter than the film's (it hardly runs) has no speed that would make the film's way.
  if (film_frames > 1e-6 && world_seconds > 1e-5 && world_seconds > 0.02 * film_frames / std::max(1, fps)) {
    begins = std::max(0.0, frame - film_frames);
    step.from = TrackAt(track, begins);
    double way[3];
    for (int k = 0; k < 3; ++k) way[k] = static_cast<double>(step.to.position[k]) - step.from.position[k];
    double side_begins = 0, side_ends = 0;
    SideOf(track, frame, &side_begins, &side_ends);
    if (side_begins > begins) {
      // It cut to where it is within this step: it goes as fast as it does from there on, and came from as far behind.
      begins = side_begins;
      ends = std::min(side_ends, std::max(frame, begins + film_frames));
      const double part = ends > begins ? film_frames / (ends - begins) : 0.0;
      const VehiclePose a = TrackAt(track, begins), b = TrackAt(track, ends);
      step.from = step.to;
      for (int k = 0; k < 3; ++k) {
        way[k] = (static_cast<double>(b.position[k]) - a.position[k]) * part;
        step.from.position[k] = static_cast<float>(step.to.position[k] - way[k]);
      }
      seconds = part > 0 ? world_seconds / part : 0.0;
    }
    for (int k = 0; k < 3; ++k) step.velocity[k] = static_cast<float>(way[k] / world_seconds);
  } else {
    float turning[3] = {};
    TrackMotion(track, frame, fps, step.velocity, turning);
    StretchAt(track, frame, &begins, &ends);
    seconds = (ends - begins) / std::max(1, fps);
  }
  if (seconds > 0) {
    const VehiclePose a = TrackAt(track, begins), b = TrackAt(track, ends);
    const float from[3] = {a.pitch, a.bank, a.heading}, to[3] = {b.pitch, b.bank, b.heading};
    TurnBetween(from, to, step.turning);
    for (float& part : step.turning) part = static_cast<float>(part / seconds);
    // One that rolls over has no heading that turns: about the vertical it turns as the whole of it does.
    step.spin = Tumbles(from) || Tumbles(to) ? step.turning[2]
                                             : static_cast<float>(Wrapped(static_cast<double>(b.heading) - a.heading) / seconds);
  }
  return step;
}

float DriveTrack::RotorSpeed(double frame) const {
  if (!flies || poses.empty() || frame < moves_from || RotorDrive(frame) <= 0) return -1.0f;
  const float seconds = static_cast<float>(frame / std::max(1, fps));
  // Seen before someone flew it, or after, it stands or hovers as it did when that began or ended.
  return rotors.empty() ? 1.0f : RotorAt(rotors, std::clamp(seconds, rotors.front().time, rotors.back().time));
}

void WorldToVehicleLocal(const float rotation[4], const float world[3], float local[3]) {
  const double len = std::sqrt(static_cast<double>(rotation[0]) * rotation[0] +
                               static_cast<double>(rotation[1]) * rotation[1] +
                               static_cast<double>(rotation[2]) * rotation[2] +
                               static_cast<double>(rotation[3]) * rotation[3]);
  if (!(len > 1e-12)) {
    for (int k = 0; k < 3; ++k) local[k] = world[k];
    return;
  }
  // Conjugate of unit quaternion: p = (-x, -y, -z, w); v' = v + w * t + cross(p.xyz, t), t = 2 * cross(p.xyz, v).
  const double px = -rotation[0] / len, py = -rotation[1] / len, pz = -rotation[2] / len, pw = rotation[3] / len;
  const double vx = world[0], vy = world[1], vz = world[2];
  const double tx = 2.0 * (py * vz - pz * vy);
  const double ty = 2.0 * (pz * vx - px * vz);
  const double tz = 2.0 * (px * vy - py * vx);
  local[0] = static_cast<float>(vx + pw * tx + (py * tz - pz * ty));
  local[1] = static_cast<float>(vy + pw * ty + (pz * tx - px * tz));
  local[2] = static_cast<float>(vz + pw * tz + (px * ty - py * tx));
}

float TrackSteering(const DriveTrack& track, double frame, float wheelbase) {
  if (track.poses.size() < 2 || !(frame >= 0) || !(wheelbase > 0) || !std::isfinite(wheelbase)) return 0.0f;
  const double last = static_cast<double>(track.poses.size() - 1);
  if (frame >= last) return 0.0f;
  const double half = std::max(1.0, 0.1 * static_cast<double>(std::max(1, track.fps)));
  const double from = std::max(0.0, frame - half), to = std::min(last, frame + half);
  if (!(to > from)) return 0.0f;
  const VehiclePose a = TrackAt(track, from), b = TrackAt(track, to);
  const double dx = static_cast<double>(b.position[0]) - a.position[0];
  const double dz = static_cast<double>(b.position[2]) - a.position[2];
  const double ds = std::hypot(dx, dz);
  if (ds < 0.02) return 0.0f;
  const double dh = std::remainder(static_cast<double>(b.heading) - static_cast<double>(a.heading), 2.0 * kPi);
  const double angle = std::atan(static_cast<double>(wheelbase) * (dh / ds));
  double steer = std::clamp(angle / static_cast<double>(kMaxSteerRadians), -1.0, 1.0);
  if (ds < 0.20) steer *= (ds - 0.02) / 0.18;
  return static_cast<float>(steer);
}

float MachineSteeringAngle(float track_steer) {
  if (!std::isfinite(track_steer)) return 0.0f;
  const float out = std::clamp(-track_steer, -1.0f, 1.0f);
  return std::fabs(out) < 1e-6f ? 0.0f : out;
}

void BlastReaction(const std::vector<Item>& items, const DriveTracks* tracks, const Clip& death,
                   double frame, int fps, float position[3]) {
  if (frame < death.start || death.label.find("Explosion") == std::string::npos) return;
  const int rate = std::max(1, fps);
  float nearest = kBlastRange, dx = 0, dz = 0;
  for (const Item& item : items) {
    // Visibility mutes the vehicle and its effects, not the independently
    // authored actor track. Use the same baked impact point for clean passes.
    if (item.kind != ItemKind::Vehicle) continue;
    const auto track = tracks ? TrackOf(*tracks, item.id) : nullptr;
    const int burst = FirstExplodeFrame(PlaybackCues(item, track.get()));
    if (burst < 0 || std::abs(death.start - burst) > rate / 4) continue;
    VehiclePose pose;
    if (track) pose = TrackAt(*track, burst);
    const float* source = track ? pose.position : item.position;
    const float x = position[0] - source[0], z = position[2] - source[2];
    const float d = std::hypot(x, z);
    if (d < 0.01f || std::hypot(d, position[1] - source[1]) >= nearest) continue;
    nearest = std::hypot(d, position[1] - source[1]);
    dx = x / d;
    dz = z / d;
  }
  // Carry horizontal momentum through the roll. The shoulders contact the
  // ground before the legs settle. Lose speed on contact, then slide to rest.
  // Use the same source time as FallHeight, including trims and retiming.
  const double end = static_cast<double>(death.start) + std::max(0, death.length - 1);
  const double t = ClipMoment(death, std::min(frame, end), rate) / 60.0;
  constexpr double contact = 0.63, skid = 0.36;
  const double slide = std::clamp(t - contact, 0.0, skid);
  const double travel = std::min(t, contact) + 0.52 * slide * (1.0 - 0.5 * slide / skid);
  double distance = 2.3 * travel;
  if (death.label.find("Stand_Death_Right_Explosion_02") != std::string::npos) {
    // Integrate a short acceleration, free flight, then shoulder contact
    // over eleven source frames. Keep velocity continuous into the skid.
    constexpr double launch = 2.0 / 60, land = 27.0 / 60, down = 38.0 / 60, rest = 60.0 / 60;
    const double push = std::clamp(t, 0.0, launch);
    const double air = std::clamp(t - launch, 0.0, land - launch);
    const double hit = std::clamp(t - land, 0.0, down - land);
    const double drag = std::clamp(t - down, 0.0, rest - down);
    distance = 4.6 * (0.5 * push * push / launch + air + hit * (1 - 0.32 * hit / (down - land)) +
                      0.36 * drag * (1 - 0.5 * drag / (rest - down)));
  }
  const float shift = static_cast<float>(distance * (1.0 - nearest / kBlastRange));
  position[0] += dx * shift;
  position[2] += dz * shift;
}

bool NeedsMotionClock(const std::vector<Item>& items, const DriveTracks* tracks) {
  for (const Item& item : items) {
    if (item.hidden) continue;
    if (item.kind == ItemKind::Actor && !item.walks.empty()) return true;
    if (item.kind != ItemKind::Vehicle || !tracks) continue;
    const auto track = TrackOf(*tracks, item.id);
    if (track && !track->flies && track->poses.size() > 1) return true;
  }
  return false;
}

namespace {

// A passer-by of a recording (Item::passing) is in the scene only while one of its drives runs: out of it it
// is a ghost that nothing stands inside (core/recorded_scene.h InScene). So is any vehicle while the game had it not.
bool InSceneAt(const Vehicle& v, int frame) {
  if (IsAway(v.away, frame)) return false;
  if (!v.item->passing) return true;
  for (const Plan& plan : v.plans) {
    if (frame >= plan.block.start && frame <= plan.block.start + plan.block.frames) return true;
  }
  return false;
}

bool FromARecording(const Vehicle& v) { return !v.item->drives.empty() && IsTakeDrive(v.item->drives.front()); }
bool OfOneRecording(const Vehicle& a, const Vehicle& b) {
  return FromARecording(a) && FromARecording(b) && !a.item->drives.front().name.empty() && a.item->drives.front().name == b.item->drives.front().name;
}

bool CanEverClash(const Vehicle& a, const Vehicle& b) {
  if (OfOneRecording(a, b)) return false;
  return !((a.item->passing || b.item->passing) && FromARecording(a) && FromARecording(b));
}

// Whether one of two vehicles can hold the other at `frame`: never while either is a passer-by out of the
// scene, nor two recorded ones when one of them is a passer-by or both are of one recording, which went where they
// went (three cars recorded queued at a crossing stood held on their marks, each inside the next one's, 2026-12-16).
bool CanClash(const Vehicle& a, const Vehicle& b, int frame) {
  return InSceneAt(a, frame) && InSceneAt(b, frame) && CanEverClash(a, b);
}

struct Bounds3D {
  float min_x = std::numeric_limits<float>::infinity();
  float max_x = -std::numeric_limits<float>::infinity();
  float min_y = std::numeric_limits<float>::infinity();
  float max_y = -std::numeric_limits<float>::infinity();
  float min_z = std::numeric_limits<float>::infinity();
  float max_z = -std::numeric_limits<float>::infinity();
  bool valid = true;
  bool any = false;

  void Include(float x, float y, float z) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
      valid = false;
      return;
    }
    if (x < min_x) min_x = x;
    if (x > max_x) max_x = x;
    if (y < min_y) min_y = y;
    if (y > max_y) max_y = y;
    if (z < min_z) min_z = z;
    if (z > max_z) max_z = z;
    any = true;
  }
  void Include(const float p[3]) { Include(p[0], p[1], p[2]); }
  void Include(const WalkPoint& p) { Include(p[0], p[1], p[2]); }
  void Pad(float pad) {
    if (!Has()) return;
    min_x -= pad;
    max_x += pad;
    min_y -= pad;
    max_y += pad;
    min_z -= pad;
    max_z += pad;
  }
  bool Has() const { return valid && any; }
};

float VehicleClashRadius(VehicleSize size) {
  return 0.5f * std::hypot(size.length + kVehicleClearance, size.width + kVehicleClearance) + 1e-3f;
}

float ActorClashRadius(VehicleSize size) {
  return std::hypot(size.length * 0.5f + kOwnSoldierRadius, size.width * 0.5f + kOwnSoldierRadius) + 1e-3f;
}

bool BoxesOverlap(const Bounds3D& a, const Bounds3D& b, float xz_margin, float y_margin) {
  if (!a.Has() || !b.Has()) return true;
  return !(a.max_x + xz_margin < b.min_x || b.max_x + xz_margin < a.min_x ||
           a.max_z + xz_margin < b.min_z || b.max_z + xz_margin < a.min_z ||
           a.max_y + y_margin < b.min_y || b.max_y + y_margin < a.min_y);
}

bool PointNearBox(const Bounds3D& box, const float p[3], float xz_margin, float y_margin) {
  if (!box.Has()) return true;
  if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) return true;
  return !(p[0] < box.min_x - xz_margin || p[0] > box.max_x + xz_margin ||
           p[2] < box.min_z - xz_margin || p[2] > box.max_z + xz_margin ||
           p[1] < box.min_y - y_margin || p[1] > box.max_y + y_margin);
}

}  // namespace

std::shared_ptr<const DriveTrack> TrackOf(const DriveTracks& tracks, int item) {
  const auto found = tracks.by_item.find(item);
  return found == tracks.by_item.end() ? nullptr : found->second;
}

DriveTracks BakeDrives(const std::vector<Item>& items, int fps, const DriveWorld& world) {
  DriveTracks tracks;
  const int rate = std::max(1, fps);
  std::vector<Vehicle> vehicles;
  for (const Item& item : items) {
    if (item.kind != ItemKind::Vehicle) continue;
    Vehicle v;
    v.item = &item;
    v.away = AwayOf(items, item);
    v.timing = DriveTimingOf(item.kit);
    v.size = VehicleSizeOf(item.kit);
    v.mark = MarkPose(item);
    if (!item.drives.empty() && IsTakeDrive(item.drives.front())) {
      // Before a recorded drive sets off the vehicle stands as it stood when the recording began: on a
      // slope its nose is up, and level it would tip at the first frame of the drive.
      v.mark.pitch = item.drives.front().take.front().pitch;
      v.mark.bank = item.drives.front().take.front().roll;
      VehicleAttitude(v.mark.heading, v.mark.pitch, v.mark.bank, v.mark.rotation);
    }
    const bool has_tkeys = !item.transform_keys.empty();
    const bool has_tilt = item.tilt[0] != 0.0f || item.tilt[1] != 0.0f;
    v.moves = ((!item.drives.empty() && v.timing.mover != VehicleMover::Fixed) || has_tkeys || has_tilt);
    vehicles.push_back(std::move(v));
  }
  std::stable_sort(vehicles.begin(), vehicles.end(), [](const Vehicle& a, const Vehicle& b) { return a.item->id < b.item->id; });

  // Each mover's drives, its ground and the poses it wants.
  for (Vehicle& v : vehicles) {
    if (!v.moves) continue;
    const Item& item = *v.item;
    if (!item.transform_keys.empty()) {
      v.end = std::max(0, item.transform_keys.back().frame);
      v.wanted.resize(static_cast<size_t>(v.end) + 1);
      TransformSample base;
      for (int k = 0; k < 3; ++k) base.position[k] = item.position[k];
      base.heading = item.heading;
      base.pitch = item.tilt[0];
      base.roll = item.tilt[1];
      for (int f = 0; f <= v.end; ++f) {
        TransformSample sample;
        SampleTransformTrack(item.transform_keys, f, &sample, &base);
        VehiclePose& pose = v.wanted[static_cast<size_t>(f)];
        pose.position[0] = sample.position[0];
        pose.position[1] = sample.position[1] + kVehicleRest;
        pose.position[2] = sample.position[2];
        pose.heading = static_cast<float>(sample.heading * kDegree);
        pose.pitch = static_cast<float>(sample.pitch * kDegree);
        pose.bank = static_cast<float>(sample.roll * kDegree);
        VehicleAttitude(pose.heading, pose.pitch, pose.bank, pose.rotation);
      }
      v.mark = v.wanted.front();
      continue;
    }
    if (item.drives.empty()) {
      // Static vehicle with custom pitch/roll tilt on its mark.
      v.end = 0;
      v.wanted = {v.mark};
      continue;
    }
    const std::vector<DriveBlock> blocks = DriveBlocks(item, rate);
    v.end = DrivesEnd(blocks);
    for (size_t k = 0; k < item.drives.size(); ++k) {
      Plan plan;
      plan.drive = &item.drives[k];
      plan.timing = DriveTimingOf(item.kit, item.drives[k]);
      const bool air = plan.timing.mover == VehicleMover::Air;
      plan.block = blocks[k];
      plan.take = IsTakeDrive(item.drives[k]);
      if (plan.take) plan.clean_take = CleanVehicleTake(item.drives[k].take);
      if (plan.take) plan.cuts = TakeCuts(TakeOf(plan));
      if (plan.take) SmoothDenseTake(&plan.clean_take, plan.cuts);
      // A plane that sets off in the air waits there for its flight (DriveBlocks moved its start up).
      if (k == 0 && plan.block.from[1] > MarkOf(item)[1]) v.mark.position[1] = plan.block.from[1] + kVehicleRest;
      if (!plan.take) {
        plan.way = WayForDrive(plan.block.from, plan.block.from_heading, *plan.drive, plan.timing, v.size.length);
        plan.run = RunOf(item.drives[k], plan.timing);
        plan.phases = PhasesOf(plan.way.total, plan.run);
        if ((plan.timing.mover == VehicleMover::Ground || air) && plan.way.total > kSamePlace) {
          const ProfileKey key{item.id, static_cast<int>(k),
                               PathHash(plan.timing, plan.block.from, plan.block.from_heading, *plan.drive, v.size.length)};
          const auto found = world.profiles.find(key);
          if (found == world.profiles.end()) {
            v.profiled = false;
          } else {
            plan.profile = &found->second;
            if (air) plan.floor = FloorOf(found->second);
            if (air && k == 0 && plan.run.rolling_start) {
              const float surface = ProfileHeight(*plan.profile, 0);
              if (std::isfinite(surface) && v.mark.position[1] < surface) {
                // The pre-roll, initial collision check and first flight sample must agree.
                plan.buried_start = true;
                v.mark.position[1] = static_cast<float>(HeightAt(v, plan, 0) + kVehicleRest);
              }
            }
          }
        }
      }
      v.plans.push_back(std::move(plan));
    }
    WantedPoses(&v, rate, world.tilt);
  }

  // A mover that stands inside something on its mark goes nowhere: it is a still vehicle, and the
  // keeper's ClearVehicleSpots sorts it out with the one it stands in.
  for (Vehicle& v : vehicles) {
    if (!v.moves) continue;
    if (!v.item->transform_keys.empty() || v.item->drives.empty()) continue;
    int blocker = 0;
    const int first = v.plans.empty() ? 0 : v.plans.front().block.start;
    for (const Vehicle& other : vehicles) {
      if (&other == &v || !CanClash(v, other, first)) continue;
      if (VehiclesOverlap(v.mark.position, v.mark.heading, v.size, other.mark.position, other.mark.heading, other.size)) {
        blocker = other.item->id;
        break;
      }
    }
    if (blocker == 0 && InSceneAt(v, first) && OnOwnSoldier(world, v.mark, v.size)) blocker = kOwnSoldier;
    if (blocker == 0) continue;
    DriveClash clash;
    clash.item = v.item->id;
    clash.frame = v.plans.empty() ? 0 : v.plans.front().block.start;
    clash.blocker = blocker;
    clash.still = true;
    tracks.clashes.push_back(clash);
    v.moves = false;
  }

  // Frame by frame, in the order of their ids, each mover goes where it wants unless that is inside
  // something: then it holds where it was for the rest of its track.
  std::vector<Vehicle*> movers;
  std::vector<const Vehicle*> still;
  for (Vehicle& v : vehicles) {
    if (v.moves) {
      movers.push_back(&v);
    } else {
      still.push_back(&v);
    }
  }
  const size_t count = movers.size();
  std::vector<VehiclePose> now(count);
  std::vector<DriveClash> held(count);
  std::vector<std::vector<VehiclePose>> poses(count);
  int last = 0;
  for (size_t i = 0; i < count; ++i) {
    last = std::max(last, movers[i]->end);
    now[i] = movers[i]->wanted.front();
    poses[i].reserve(movers[i]->wanted.size());
  }

  // Precompute frame-invariant clash filters (recording pair rules, active frame spans, and conservative 3D bounds).
  const size_t still_count = still.size();
  std::vector<float> still_radius(still_count);
  std::vector<uint8_t> still_always_in(still_count, 0);
  std::vector<uint8_t> still_ever_in(still_count, 0);
  for (size_t s = 0; s < still_count; ++s) {
    const Vehicle& sv = *still[s];
    still_radius[s] = VehicleClashRadius(sv.size);
    still_always_in[s] = static_cast<uint8_t>(!sv.item->passing && sv.away.empty());
    still_ever_in[s] = static_cast<uint8_t>(!sv.item->passing || !sv.plans.empty());
  }
  std::vector<float> mover_radius(count);
  std::vector<uint8_t> mover_always_in(count, 0);
  std::vector<int> mover_active_first(count, 0);
  std::vector<int> mover_active_last(count, last);
  std::vector<Bounds3D> mover_box(count);
  for (size_t i = 0; i < count; ++i) {
    const Vehicle& mv = *movers[i];
    mover_radius[i] = VehicleClashRadius(mv.size);
    mover_always_in[i] = static_cast<uint8_t>(!mv.item->passing && mv.away.empty());
    if (mv.item->passing) {
      if (mv.plans.empty()) {
        mover_active_first[i] = 1;
        mover_active_last[i] = 0;
      } else {
        int lo = mv.plans.front().block.start;
        int hi = mv.plans.front().block.start + mv.plans.front().block.frames;
        for (const Plan& plan : mv.plans) {
          lo = std::min(lo, plan.block.start);
          hi = std::max(hi, plan.block.start + plan.block.frames);
        }
        mover_active_first[i] = lo;
        mover_active_last[i] = hi;
      }
    }
    for (const VehiclePose& p : mv.wanted) mover_box[i].Include(p.position);
  }
  std::vector<std::vector<size_t>> candidate_still(count);
  std::vector<std::vector<size_t>> candidate_movers(count);
  for (size_t i = 0; i < count; ++i) {
    for (size_t s = 0; s < still_count; ++s) {
      if (!still_ever_in[s] || !CanEverClash(*movers[i], *still[s])) continue;
      if (!PointNearBox(mover_box[i], still[s]->mark.position, mover_radius[i] + still_radius[s], kVehicleApartInHeight)) continue;
      candidate_still[i].push_back(s);
    }
    for (size_t j = 0; j < count; ++j) {
      if (j == i || !CanEverClash(*movers[i], *movers[j])) continue;
      if (mover_active_first[i] > mover_active_last[j] || mover_active_first[j] > mover_active_last[i]) continue;
      if (!BoxesOverlap(mover_box[i], mover_box[j], mover_radius[i] + mover_radius[j], kVehicleApartInHeight)) continue;
      candidate_movers[i].push_back(j);
    }
  }
  std::vector<uint8_t> mover_in_scene(count, 0);
  for (int f = 0; f <= last; ++f) {
    for (size_t j = 0; j < count; ++j) {
      mover_in_scene[j] = static_cast<uint8_t>(mover_always_in[j] || InSceneAt(*movers[j], f));
    }
    for (size_t i = 0; i < count; ++i) {
      const Vehicle& v = *movers[i];
      if (f > v.end) continue;
      VehiclePose want = held[i].item != 0 ? now[i] : v.wanted[static_cast<size_t>(f)];
      const bool keyed_free = !v.item->transform_keys.empty() || v.item->drives.empty();
      if (!keyed_free && f > 0 && held[i].item == 0 && !SamePose(want, now[i]) && mover_in_scene[i]) {
        int blocker = 0;
        if (OnOwnSoldier(world, want, v.size)) blocker = kOwnSoldier;
        for (size_t k = 0; k < candidate_still[i].size() && blocker == 0; ++k) {
          const size_t s = candidate_still[i][k];
          if (!still_always_in[s] && !InSceneAt(*still[s], f)) continue;
          const VehiclePose& mark = still[s]->mark;
          if (std::fabs(want.position[1] - mark.position[1]) > kVehicleApartInHeight) continue;
          const float dx = want.position[0] - mark.position[0];
          const float dz = want.position[2] - mark.position[2];
          const float rr = mover_radius[i] + still_radius[s];
          if (dx * dx + dz * dz > rr * rr) continue;
          if (VehiclesOverlap(want.position, want.heading, v.size, mark.position, mark.heading, still[s]->size)) {
            blocker = still[s]->item->id;
          }
        }
        for (size_t k = 0; k < candidate_movers[i].size() && blocker == 0; ++k) {
          const size_t j = candidate_movers[i][k];
          if (!mover_in_scene[j]) continue;
          if (std::fabs(want.position[1] - now[j].position[1]) > kVehicleApartInHeight) continue;
          const float dx = want.position[0] - now[j].position[0];
          const float dz = want.position[2] - now[j].position[2];
          const float rr = mover_radius[i] + mover_radius[j];
          if (dx * dx + dz * dz > rr * rr) continue;
          // Those before it in the order where they are at this frame, the others where they were.
          if (VehiclesOverlap(want.position, want.heading, v.size, now[j].position, now[j].heading, movers[j]->size)) {
            blocker = movers[j]->item->id;
          }
        }
        if (blocker != 0) {
          held[i].item = v.item->id;
          held[i].frame = f;
          held[i].blocker = blocker;
          want = now[i];
        }
      }
      now[i] = want;
      poses[i].push_back(want);
    }
  }

  // Actors of the film in a mover's way, told of once each.
  const GaitTable gaits = MeasuredGaits();
  struct Bystander {
    const Item* item = nullptr;
    ActorPlan plan;
    std::vector<WalkPoint> places;   // where they are at each frame from `first` onward, never wiped
    Bounds3D box;
    int first = 0;
    bool stays = false;
    bool any_mover = false;
  };
  std::vector<int> mover_from(count, 0);
  std::vector<float> mover_actor_radius(count, 0.0f);
  std::vector<Bounds3D> mover_pose_box(count);
  for (size_t i = 0; i < count; ++i) {
    const Vehicle& v = *movers[i];
    mover_from[i] = v.plans.empty() ? 0 : v.plans.front().block.start;
    mover_actor_radius[i] = ActorClashRadius(v.size);
    for (int f = mover_from[i]; f < static_cast<int>(poses[i].size()); ++f) {
      const VehiclePose& pose = poses[i][static_cast<size_t>(f)];
      mover_pose_box[i].Include(pose.position[0], pose.position[1] - kVehicleRest, pose.position[2]);
    }
  }
  std::vector<Bystander> actors;
  for (const Item& item : items) {
    if (count == 0 || item.kind != ItemKind::Actor || !item.marked) continue;
    Bystander one;
    one.item = &item;
    one.plan = PlanActor(items, item, RestartOf(item), rate, gaits, world.performance_for);
    one.stays = item.walks.empty() && one.plan.carries.empty();
    const WalkPoint mark = MarkOf(item);
    if (one.stays) {
      one.box.Include(mark);
    } else if (one.plan.carries.empty() && one.plan.blocks.size() == item.walks.size()) {
      one.box.Include(mark);
      if (one.plan.restart.frame >= 0 && one.plan.restart.placed) one.box.Include(one.plan.restart.place);
      for (const WalkExit& exit : one.plan.restart.later) {
        if (exit.frame >= 0 && exit.placed) one.box.Include(exit.place);
      }
      for (size_t w = 0; w < item.walks.size(); ++w) {
        const Walk& walk = item.walks[w];
        const WalkBlock& block = one.plan.blocks[w];
        one.box.Include(block.from);
        if (block.has_end) one.box.Include(block.to);
        if (IsTake(walk)) {
          const BodyKey& first_key = walk.take.front();
          const double d = static_cast<double>(block.from_heading) - first_key.heading;
          const double cos_d = std::cos(d), sin_d = std::sin(d);
          for (const BodyKey& key : walk.take) {
            const double x = static_cast<double>(key.place[0]) - first_key.place[0];
            const double z = static_cast<double>(key.place[2]) - first_key.place[2];
            one.box.Include(static_cast<float>(block.from[0] + x * cos_d + z * sin_d),
                            static_cast<float>(block.from[1] + (static_cast<double>(key.place[1]) - first_key.place[1])),
                            static_cast<float>(block.from[2] - x * sin_d + z * cos_d));
          }
        } else {
          for (const WalkPoint& pt : walk.points) one.box.Include(pt);
        }
      }
      one.box.Pad(0.05f);
    } else {
      one.box.valid = false;
    }
    int min_from = std::numeric_limits<int>::max();
    for (size_t i = 0; i < count; ++i) {
      if (mover_from[i] >= static_cast<int>(poses[i].size())) continue;
      if (!BoxesOverlap(one.box, mover_pose_box[i], mover_actor_radius[i], kVehicleApartInHeight)) continue;
      one.any_mover = true;
      min_from = std::min(min_from, mover_from[i]);
    }
    one.first = one.any_mover ? min_from : 0;
    actors.push_back(std::move(one));
  }
  for (size_t i = 0; i < count; ++i) {
    const Vehicle& v = *movers[i];
    const int from = mover_from[i];
    if (from >= static_cast<int>(poses[i].size())) continue;
    const float actor_r = mover_actor_radius[i];
    const float actor_r_sq = actor_r * actor_r;
    for (Bystander& one : actors) {
      if (!one.any_mover) continue;
      if (!BoxesOverlap(one.box, mover_pose_box[i], actor_r, kVehicleApartInHeight)) continue;
      const Item* const actor = one.item;
      const WalkPoint mark = MarkOf(*actor);
      for (int f = from; f < static_cast<int>(poses[i].size()); ++f) {
        const VehiclePose& pose = poses[i][static_cast<size_t>(f)];
        const float pose_at[3] = {pose.position[0], pose.position[1] - kVehicleRest, pose.position[2]};
        if (!PointNearBox(one.box, pose_at, actor_r, kVehicleApartInHeight)) continue;
        while (!one.stays && static_cast<int>(one.places.size()) <= f - one.first) {
          const int next = one.first + static_cast<int>(one.places.size());
          one.places.push_back(BodyAt(*actor, one.plan, next, rate, gaits).position);
        }
        const WalkPoint& place = one.stays ? mark : one.places[static_cast<size_t>(f - one.first)];
        const float at[3] = {place[0], place[1], place[2]};
        if (std::fabs(pose_at[1] - at[1]) > kVehicleApartInHeight) continue;
        const float dx = at[0] - pose.position[0];
        const float dz = at[2] - pose.position[2];
        if (dx * dx + dz * dz > actor_r_sq) continue;
        if (!OnVehicleFootprint(at, pose.position, pose.heading, v.size, kOwnSoldierRadius)) continue;
        tracks.warnings.push_back(DriveWarning{v.item->id, f, actor->id});
        break;
      }
    }
  }

  for (size_t i = 0; i < count; ++i) {
    const Vehicle& v = *movers[i];
    auto track = std::make_shared<DriveTrack>();
    track->item = v.item->id;
    track->fps = rate;
    track->poses = std::move(poses[i]);
    for (const Plan& plan : v.plans) {
      if (!plan.take) continue;
      const std::vector<BodyKey>& take = TakeOf(plan);
      for (const size_t row : plan.cuts) {
        DriveCut cut;
        cut.since = plan.block.start + static_cast<double>(take[row - 1].seconds) * rate;
        cut.frame = plan.block.start + static_cast<double>(take[row].seconds) * rate;
        if (std::fabs(cut.frame - std::round(cut.frame)) <= kSameRow * rate) cut.frame = std::round(cut.frame);
        if (held[i].item != 0 && cut.frame >= held[i].frame) break;
        if (!track->cuts.empty() && cut.frame <= track->cuts.back().frame) continue;
        cut.before = MomentOf(v, plan, take[row - 1].seconds, false).pose;
        cut.after = MomentOf(v, plan, take[row].seconds, false).pose;
        track->cuts.push_back(cut);
      }
    }
    track->travel.resize(track->poses.size(), 0.0f);
    double accum = 0.0;
    for (size_t f = 1; f < track->poses.size(); ++f) {
      const VehiclePose& a = track->poses[f - 1];
      const VehiclePose& b = track->poses[f];
      const double dx = static_cast<double>(b.position[0]) - a.position[0];
      const double dz = static_cast<double>(b.position[2]) - a.position[2];
      const bool cuts = CutIn(*track, static_cast<double>(f) - 1, static_cast<double>(f)) != nullptr;
      if (!cuts && dx * dx + dz * dz < 25.0) {
        const double h = static_cast<double>(a.heading);
        accum += -std::sin(h) * dx - std::cos(h) * dz;
      }
      track->travel[f] = static_cast<float>(accum);
    }
    bool recorded = false;
    for (size_t p = 0; p < v.plans.size(); ++p) {
      const auto& plan = v.plans[p];
      const float starts = static_cast<float>(plan.block.start) / rate;
      constexpr double kEver = 1e12;   // before the film's first frame, and after its last
      const double next = p + 1 < v.plans.size() ? static_cast<double>(v.plans[p + 1].block.start) : kEver;
      // What a drive before says of the doors ends where this one begins.
      const std::vector<DoorKey> drive_doors = plan.take ? CleanDoorKeys(plan.drive->doors) : std::vector<DoorKey>{};
      const float stands = starts - static_cast<float>(kDoorSwings);
      const DoorsOpen left = DoorsAt(track->doors, stands);
      while (!track->doors.empty() && track->doors.back().time >= stands) track->doors.pop_back();
      if (!left.AllShut()) {
        track->doors.push_back({stands, left});
        if (!plan.take || drive_doors.empty()) track->doors.push_back({starts, DoorsOpen{}});
      }
      if (!plan.take) {
        // A drawn flight among recorded ones: at full speed.
        if (v.timing.mover == VehicleMover::Air) {
          AddRotorKey(&track->rotors, starts, 1.0f);
          AddRotorKey(&track->rotors, starts + static_cast<float>(plan.block.frames) / rate, 1.0f);
          if (plan.timing.mover != v.timing.mover) {   // Drive::as_a_car: it stands there until the next one, and before the first
            track->grounded_frames.push_back(p == 0 ? -kEver : plan.block.start);
            track->grounded_frames.push_back(next);
          }
        }
        continue;
      }
      if (track->doors.empty() && !drive_doors.empty()) {
        // A drive starting mid-film whose first door sample is already mid-swing (e.g. player opening/closing
        // a parked car's door as they enter at frame 384) must keep that door shut from frame 0 until just
        // before the drive starts, rather than clamping frame 0..start to the mid-swing angle.
        const float first_t = drive_doors.front().time + starts;
        if (first_t > 0.5f && !drive_doors.front().doors.AllShut()) {
          DoorsOpen before_doors = drive_doors.front().doors;
          bool shut_any = false;
          for (size_t d = 0; d < kVehicleDoors; ++d) {
            const uint8_t init_open = before_doors.open[d];
            if (init_open == 0) continue;
            bool changes = false;
            for (size_t k = 1; k < drive_doors.size(); ++k) {
              if (drive_doors[k].doors.open[d] != init_open) {
                changes = true;
                break;
              }
            }
            if (changes) {
              before_doors.open[d] = 0;
              shut_any = true;
            }
          }
          if (shut_any) {
            track->doors.push_back({std::max(0.0f, first_t - static_cast<float>(kDoorSwings)), before_doors});
          }
        }
      }
      for (DoorKey key : drive_doors) {
        key.time += starts;
        if (track->doors.empty() || key.time > track->doors.back().time) track->doors.push_back(key);
      }
      AddTyres(plan.drive->tyres, static_cast<float>(plan.block.start) / rate, &track->tyres);
      AddWindows(plan.drive->windows, static_cast<float>(plan.block.start) / rate, &track->windows);
      if (!recorded) {
        track->condition = plan.drive->condition;
        track->found = plan.drive->found;
      }
      recorded = true;
      if (WentUp(*plan.drive) && track->blown < 0) {
        track->blown = plan.block.start + std::max(0.0, static_cast<double>(plan.drive->blown)) * rate;
        if (plan.drive->blown >= 0) track->blown_last = std::min(plan.block.start + plan.block.frames, static_cast<int>(track->poses.size()) - 1);
      }
      for (auto w : plan.drive->wheels) {
        w.time += static_cast<float>(plan.block.start) / rate;
        track->wheels.push_back(w);
      }
      for (RotorKey key : plan.drive->rotors) {
        key.time += static_cast<float>(plan.block.start) / rate;
        if (track->rotors.empty() || key.time > track->rotors.back().time) track->rotors.push_back(key);
      }
      for (float time : plan.drive->burnouts)
        track->burnout_frames.push_back(plan.block.start + static_cast<double>(time) * rate);
      const auto at_its_end = [&](float at) { return at >= plan.drive->take.back().seconds - 0.01f; };
      // From one second of the drive to another, in turn. What is so at its end stays so until the next drive, with `goes_on`.
      const auto spans = [&](const std::vector<float>& at, bool before_too, bool goes_on, std::vector<double>* frames) {
        for (size_t k = 1; k < at.size(); k += 2) {
          const bool from_before = before_too && p == 0 && at[k - 1] <= 0;
          const bool stays = goes_on && at_its_end(at[k]);
          frames->push_back(from_before ? -kEver : plan.block.start + static_cast<double>(at[k - 1]) * rate);
          frames->push_back(stays ? next : plan.block.start + static_cast<double>(at[k]) * rate);
        }
      };
      spans(plan.drive->engine_off, true, true, &track->engine_off_frames);
      spans(plan.drive->siren_on, false, true, &track->siren_on_frames);
      // Whoever stopped the engine as they got out left no radio on. A siren goes on without either.
      const bool runs_on = plan.drive->engine_off.empty() || !at_its_end(plan.drive->engine_off.back());
      spans(plan.drive->radio_on, false, runs_on, &track->radio_on_frames);
      spans(plan.drive->horn_on, false, false, &track->horn_on_frames);   // never past the drive
    }
    std::sort(track->wheels.begin(), track->wheels.end(), [](const WheelSample& a, const WheelSample& b){ return a.time < b.time; });
    if (v.item->vehicle_switches.drift && v.timing.mover == VehicleMover::Ground && v.timing.bank_cap == 0 &&
        track->poses.size() > 2) {
      // Trigger rear tire smoke/burnout automatically while drifting sideways on a drawn path.
      bool sliding = false;
      for (size_t f = 1; f + 1 < track->poses.size(); ++f) {
        const double dx = static_cast<double>(track->poses[f + 1].position[0]) - track->poses[f - 1].position[0];
        const double dz = static_cast<double>(track->poses[f + 1].position[2]) - track->poses[f - 1].position[2];
        const double step = std::hypot(dx, dz);
        const double speed = step * rate * 0.5;
        bool now_slide = false;
        if (speed > 3.5 && step > 0.05) {
          const double course = std::atan2(-dx, -dz);
          const double slip = std::fabs(Wrapped(static_cast<double>(track->poses[f].heading) - course));
          now_slide = slip > 0.14;
        }
        if (now_slide != sliding) {
          track->burnout_frames.push_back(static_cast<double>(f));
          sliding = now_slide;
        }
      }
      if (sliding) track->burnout_frames.push_back(static_cast<double>(track->poses.size() - 1));
    }
    std::sort(track->burnout_frames.begin(), track->burnout_frames.end());
    track->profiled = v.profiled;
    track->moves_from = !v.item->transform_keys.empty() ? v.item->transform_keys.front().frame
                        : v.plans.empty()               ? 0
                                                        : v.plans.front().block.start;
    track->keyed = !v.item->transform_keys.empty() || (v.plans.empty() && (v.item->tilt[0] != 0.0f || v.item->tilt[1] != 0.0f));
    track->flies = v.timing.mover == VehicleMover::Air;
    track->taken = !v.plans.empty() && std::all_of(v.plans.begin(), v.plans.end(), [](const Plan& plan) { return static_cast<bool>(plan.take); });
    if (!held[i].item || held[i].frame > v.touchdown) track->touchdown = v.touchdown;
    if (track->touchdown >= 0) track->impact.push_back({track->touchdown, VehicleCueKind::Explode});
    if (held[i].item != 0) {
      track->clash = held[i];
      tracks.clashes.push_back(held[i]);
    }
    tracks.profiled = tracks.profiled && v.profiled;
    tracks.by_item[track->item] = std::move(track);
  }
  std::stable_sort(tracks.clashes.begin(), tracks.clashes.end(),
                   [](const DriveClash& a, const DriveClash& b) { return a.item < b.item; });
  return tracks;
}

// --- the baker ---

namespace {

// What the tracks of a shot depend on, besides the world: its vehicles and its actors (for the warnings).
uint64_t FingerprintOf(const Document& doc, const DriveWorld& world) {
  uint64_t h = MixInt(kHashStart, doc.shot_index());
  h = MixInt(h, doc.film().fps);
  for (const Item& item : doc.shot().items) {
    if (item.kind != ItemKind::Vehicle && item.kind != ItemKind::Actor) continue;
    h = MixInt(h, item.id);
    h = MixInt(h, static_cast<int64_t>(item.kind));
    h = MixText(h, item.kit);
    h = MixInt(h, item.spin_out);
    h = MixInt(h, item.vehicle_switches.drift ? 1 : 0);
    for (const float v : item.position) h = MixFloat(h, v);
    h = MixFloat(h, item.heading);
    h = MixFloat(h, item.tilt[0]);
    h = MixFloat(h, item.tilt[1]);
    h = MixInt(h, static_cast<int64_t>(item.transform_keys.size()));
    for (const TransformKey& key : item.transform_keys) {
      h = MixInt(h, key.frame);
      for (const float v : key.position) h = MixFloat(h, v);
      h = MixFloat(h, key.heading);
      h = MixFloat(h, key.pitch);
      h = MixFloat(h, key.roll);
      h = MixInt(h, static_cast<int64_t>(key.ease));
      h = MixInt(h, static_cast<int64_t>(key.mask));
    }
    h = MixInt(h, item.marked ? 1 : 0);
    for (const Away& gone : item.away) h = item.kind == ItemKind::Vehicle ? MixInt(MixInt(h, gone.from), gone.until) : h;
    for (const Drive& drive : item.drives) {
      h = MixInt(h, drive.start);
      h = MixFloat(h, drive.curve);
      h = MixFloat(h, drive.speed);
      h = MixInt(h, (drive.rolling_start ? 1 : 0) | (drive.rolling_end ? 2 : 0) | (drive.as_a_car ? 4 : 0));
      h = MixInt(h, static_cast<int64_t>(drive.points.size()));
      for (const WalkPoint& point : drive.points) {
        for (const float v : point) h = MixFloat(h, v);
      }
      h = MixInt(h, static_cast<int64_t>(drive.burnouts.size()));
      static_assert(offsetof(WheelSample, valid) == (1 + kSampledWheels) * sizeof(float));   // its time and speeds come first
      h = MixInt(h, static_cast<int64_t>(drive.wheels.size()));
      for (const WheelSample& wheels : drive.wheels) h = MixWords(h, &wheels, offsetof(WheelSample, valid));
      for (float t : drive.burnouts) h = MixFloat(h, t);
      for (const DoorKey& key : drive.doors) {
        h = MixFloat(h, key.time);
        for (const uint8_t open : key.doors.open) h = MixInt(h, open);
      }
      h = MixInt(h, static_cast<int64_t>(drive.engine_off.size()));
      for (float t : drive.engine_off) h = MixFloat(h, t);
      h = MixInt(h, static_cast<int64_t>(drive.siren_on.size()));
      for (float t : drive.siren_on) h = MixFloat(h, t);
      h = MixInt(h, static_cast<int64_t>(drive.radio_on.size()));
      for (float t : drive.radio_on) h = MixFloat(h, t);
      h = MixInt(h, static_cast<int64_t>(drive.horn_on.size()));
      for (float t : drive.horn_on) h = MixFloat(h, t);
      for (const TyreKey& key : drive.tyres) {
        h = MixFloat(h, key.time);
        h = MixInt(h, key.tyres.flat << 8 | key.tyres.gone);
      }
      for (const WindowKey& key : drive.windows) h = MixInt(MixFloat(h, key.time), key.broken);
      h = MixInt(h, drive.condition);
      h = MixFloat(h, drive.found.damage);
      h = MixFloat(h, drive.found.dents);
      h = MixInt(h, drive.found.glass ? 1 : 0);
      h = MixFloat(h, drive.blown);
      for (const RotorKey& key : drive.rotors) h = MixFloat(MixFloat(h, key.time), key.speed);
      h = MixTake(h, drive.take);
    }
    h = MixInt(h, static_cast<int64_t>(item.walks.size()));
    for (const Walk& walk : item.walks) {
      h = MixInt(h, walk.start);
      h = MixInt(h, static_cast<int64_t>(walk.gait));
      for (const GaitKey& key : walk.gait_keys) {
        h = MixInt(h, key.at);
        h = MixInt(h, static_cast<int64_t>(key.gait));
      }
      h = MixFloat(h, walk.curve);
      h = MixFloat(h, walk.pace);
      for (const WalkPoint& point : walk.points) {
        for (const float v : point) h = MixFloat(h, v);
      }
      h = MixTake(h, walk.take);
    }
    if (item.kind == ItemKind::Actor) {
      for (const int one : {item.dies_at, item.perch, item.rides, item.rides_from, item.rides_until}) h = MixInt(h, one);
      for (const Ride& ride : item.later_rides) h = MixInt(MixInt(MixInt(h, ride.vehicle), ride.from), ride.until);
    }
    // What takes its actor somewhere (the drives' warnings): not every clip there is, moved about all the time.
    for (const Clip& clip : item.clips) {
      const GamePerformance* one = item.kind == ItemKind::Actor && world.performance_for ? world.performance_for(item, clip) : nullptr;
      if (!one || one->way.empty()) continue;
      h = MixText(h, clip.label);
      h = MixInt(h, clip.start);
      h = MixInt(h, clip.length);
      h = MixInt(h, clip.in);
      h = MixFloat(h, clip.speed);
      h = MixInt(h, (clip.reverse ? 1 : 0) | (clip.hold ? 2 : 0) | (clip.upper_body ? 4 : 0));
    }
  }
  return h;
}

}  // namespace

std::shared_ptr<const DriveTracks> DriveBakery::Get(const Document& doc, const DriveWorld& world) {
  std::lock_guard<std::mutex> lock(mutex_);
  const bool same_world = baked_ && world.serial == world_serial_ && world.tilt == tilt_;
  if (same_world && doc.serial() == serial_ && doc.revision() == revision_ && doc.shot_index() == shot_) return tracks_;
  const uint64_t fingerprint = FingerprintOf(doc, world);
  serial_ = doc.serial();
  revision_ = doc.revision();
  shot_ = doc.shot_index();
  if (same_world && fingerprint == fingerprint_) return tracks_;
  DriveTracks fresh = BakeDrives(doc.shot().items, doc.film().fps, world);
  // A track that came out the same is the one it had: whoever holds it sees no change.
  if (tracks_) {
    for (auto& [item, track] : fresh.by_item) {
      const std::shared_ptr<const DriveTrack> before = TrackOf(*tracks_, item);
      if (before && SameTrack(*before, *track)) track = before;
    }
  }
  tracks_ = std::make_shared<const DriveTracks>(std::move(fresh));
  fingerprint_ = fingerprint;
  world_serial_ = world.serial;
  tilt_ = world.tilt;
  baked_ = true;
  ++bakes_;
  return tracks_;
}

uint64_t DriveBakery::bakes() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return bakes_;
}

// --- the picture ---

bool AirPointAt(const CameraView& view, float aspect, float u, float v, float ground_y, float height, float farthest,
                float out[3]) {
  if (!GroundAt(view, aspect, u, v, ground_y, farthest, out)) return false;
  out[1] = ground_y + height;
  return true;
}

}  // namespace gta6d
