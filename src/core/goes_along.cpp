#include "core/goes_along.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

#include "core/performance_carry.h"
#include "core/ride.h"
#include "core/vehicle_kinds.h"

namespace gta6d {
namespace {

constexpr double kLooksEvery = 0.1;    // seconds
constexpr double kFindsEvery = 0.5;    // ... at first, for a vehicle that may have them
constexpr double kMissesFor = 0.3;     // they may seem off the place for so long, and are on it still

struct Mover {
  const Item* item = nullptr;
  const DriveTrack* track = nullptr;
  VehicleSize size;
};

struct Look {
  double frame = 0;
  VehicleLook look;
};
// Where they are on the vehicle at a frame of the take. False when they are not on it, or have a seat then.
using LooksAt = std::function<bool(double frame, Look* one)>;

double Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// One of the actor's takes on foot.
struct Way {
  const Walk* walk = nullptr;
  const WalkBlock* block = nullptr;
  double first = 0, last = 0;   // frames
  int fps = 60;

  OnPath At(double frame) const { return TakeAt(walk->take, block->from, block->from_heading, (frame - block->start) / fps); }
};

// All recorded walks of an actor as one timeline, bridging 1-2 frame seams between consecutive fragmented walks
// so actors riding inside a moving vehicle across short walk splits (e.g. 0.1-1.0 s chunks) stay attached cleanly.
struct ActorWays {
  const std::vector<ClockTick>* clock = nullptr;   // Shot::scene_clock

  bool InAScene(double frame) const { return clock && !clock->empty() && gta6d::InAScene(*clock, frame / fps); }
  std::vector<Way> ways;
  double first = 0, last = 0;
  int fps = 60;

  bool At(double frame, OnPath* out) const {
    if (ways.empty() || frame < first || frame > last) return false;
    // First look for a walk that actually contains `frame` (never let a prior walk's seam shadow the next walk).
    const auto it = std::lower_bound(ways.begin(), ways.end(), frame,
                                     [](const Way& w, double f) { return w.last < f; });
    if (it != ways.end() && frame >= it->first && frame <= it->last) {
      *out = it->At(frame);
      return true;
    }
    // Otherwise bridge only a tiny 1-2 frame seam strictly between two consecutive fragmented walks.
    constexpr double kSeam = 2.0;   // frames
    if (it != ways.end() && it != ways.begin() && frame >= it->first - kSeam && frame <= (it - 1)->last + kSeam) {
      *out = it->At(it->first);
      return true;
    }
    return false;
  }
};

// Where they are on the vehicle at a frame, and how fast it goes. False when they are nowhere near it.
bool LookAt(const ActorWays& ways, const Mover& mover, double frame, VehicleLook* out) {
  constexpr float kNoFurther = 12.0f;      // metres beside or over it
  constexpr float kTeleportSpeed = 90.0f;  // m/s: skip cutscene teleport jumps so they never poison fitting/smoothing
  OnPath on;
  if (!ways.At(frame, &on)) return false;
  const VehiclePose pose = TrackAt(*mover.track, frame);
  if (Apart(pose.position, on.position.data()) > mover.size.length * 0.5f + kNoFurther) return false;
  const float ground[3] = {pose.position[0], pose.position[1] - kVehicleRest, pose.position[2]};
  const float turn[3] = {pose.pitch, pose.bank, pose.heading};
  out->at = PlaceOnVehicle(ground, turn, on.position, on.heading);
  const double half = kLooksEvery * ways.fps / 2, ends = static_cast<double>(mover.track->poses.size()) - 1;
  const double since = std::max(0.0, std::min(frame, ends) - half), until = std::min(ends, frame + half);   // not over the ends of its track
  const VehiclePose before = TrackAt(*mover.track, since), after = TrackAt(*mover.track, until);
  const float forward[3] = {-std::sin(pose.heading) * std::cos(pose.pitch), std::sin(pose.pitch), -std::cos(pose.heading) * std::cos(pose.pitch)};
  float goes = 0;
  for (int i = 0; i < 3; ++i) goes += (after.position[i] - before.position[i]) * forward[i];
  out->speed = until > since ? goes * static_cast<float>(ways.fps / (until - since)) : 0;
  if (std::fabs(out->speed) > kTeleportSpeed) return false;
  // As late as somebody may be read, they are behind it by that much.
  constexpr float kAlongBeat = 0.025f;   // seconds: absorbs ~33 ms async recording-tick beat at 30+ m/s
  const float late = kMostLate * std::fabs(out->speed) + kAlongBeat * std::fabs(out->speed);
  VehiclePlace place = out->at;
  place.along += std::clamp(-place.along, -late, late);
  return IsOnVehicle(place, mover.size, kOnItWithin);
}

bool Within(const VehicleLook& look, const VehiclePlace& at, float late) {
  constexpr float kAlongBeat = 0.025f;
  return std::fabs(look.at.across - at.across) <= kSamePlaceOn && std::fabs(look.at.up - at.up) <= kSamePlaceOn &&
         std::fabs(std::remainder(look.at.turn - at.turn, 6.2831853f)) <= kSameTurnOn &&
         std::fabs(look.at.along + late * look.speed - at.along) <= kSamePlaceOn + kAlongBeat * std::fabs(look.speed);
}

bool SamePlace(const VehiclePlace& a, const VehiclePlace& b) {
  VehicleLook look;
  look.at = a;
  return Within(look, b, 0);
}

// Where they are on the vehicle as it stands, by the looks `from` up to `until`, in which they are in one place across it.
// False when they do not go along in these.
bool PlaceIn(const std::vector<Look>& looks, size_t from, size_t until, const Mover& mover, VehiclePlace* at, float* late) {
  std::vector<VehicleLook> all, fast;
  for (size_t i = from; i < until; ++i) {
    all.push_back(looks[i].look);
    if (std::fabs(looks[i].look.speed) >= kFasterThanAlong) fast.push_back(looks[i].look);
  }
  if (static_cast<double>(fast.size()) * kLooksEvery < kAlongAtLeast) return false;
  // By the looks in which it drives alone: where they were before it set off may be another place. But when it goes at one
  // speed only those in which it stands tell how late they are.
  *late = 0;
  PlaceAtAStand(fast, at, late);
  if (*late > 0 && IsOnVehicle(*at, mover.size, kOnItWithin)) return true;
  VehiclePlace with_all;
  float by = 0;
  PlaceAtAStand(all, &with_all, &by);
  const auto there = std::count_if(fast.begin(), fast.end(), [&](const VehicleLook& look) { return Within(look, with_all, by); });
  if (static_cast<size_t>(there) * 2 > fast.size()) {
    *at = with_all;
    *late = by;
  }
  if (IsOnVehicle(*at, mover.size, kOnItWithin)) return true;
  // None of them: as late as they usually are.
  constexpr float kUsuallyLate = 0.04f;   // seconds
  for (VehicleLook& look : fast) {
    look.at.along += kUsuallyLate * look.speed;
    look.speed = 0;
  }
  PlaceAtAStand(fast, at);
  *late = kUsuallyLate;
  return IsOnVehicle(*at, mover.size, kOnItWithin);
}

// How far they keep that place from a look at which they have it, frame by frame `by` 1 or -1 and to a part of one, and no
// further than `last`: the film may cut them away between two looks, and in that moment they are gone from it. `is`: gets where
// they are on it there.
constexpr int kHalvings = 8;
double KeepsItTo(double frame, double by, double last, const std::function<bool(double, VehiclePlace*)>& keeps, VehiclePlace* is) {
  while (frame != last) {
    double next = by > 0 ? std::min(frame + by, last) : std::max(frame + by, last);
    if (keeps(next, is)) {
      frame = next;
      continue;
    }
    for (int i = 0; i < kHalvings; ++i) {
      const double half = (frame + next) / 2;
      (keeps(half, is) ? frame : next) = half;
    }
    break;
  }
  return frame;
}

// The stretches among looks that follow one another, in which they keep that place on it.
void StretchesAt(const std::vector<Look>& looks, const LooksAt& look, const ActorWays& ways, const Mover& mover, const VehiclePlace& at, float late,
                 std::vector<AlongWith>* out) {
  const auto keeps = [&](double frame, VehiclePlace* is) {
    Look one;
    if (!look(frame, &one) || !Within(one.look, at, late)) return false;
    *is = one.look.at;
    // So far behind their place as it goes, they are not brought to where the film has them: they would slide out there.
    if (std::fabs(is->along - at.along) > kSamePlaceOn) is->along = at.along;
    return true;
  };
  const int misses = static_cast<int>(std::lround(kMissesFor / kLooksEvery));
  for (size_t i = 0; i < looks.size();) {
    if (!Within(looks[i].look, at, late)) {
      ++i;
      continue;
    }
    size_t last = i;
    int drove = 0, missed = 0;
    for (size_t k = i; k < looks.size() && missed <= misses; ++k) {
      if (!Within(looks[k].look, at, late)) {
        ++missed;
        continue;
      }
      missed = 0;
      last = k;
      if (std::fabs(looks[k].look.speed) >= kFasterThanAlong) ++drove;
    }
    if (drove * kLooksEvery >= kAlongAtLeast) {
      AlongWith with;
      with.vehicle = mover.item->id;
      with.at = with.begins = with.ends = at;
      keeps(looks[i].frame, &with.begins);
      keeps(looks[last].frame, &with.ends);
      with.from = KeepsItTo(looks[i].frame, -1, ways.first, keeps, &with.begins);
      with.until = std::min(ways.last, KeepsItTo(looks[last].frame, 1, ways.last, keeps, &with.ends) + std::ldexp(1.0, -kHalvings));
      // When the vehicle is parked/stopped (<0.5 m/s) during part of a static stretch and the actor's exact
      // recorded cabin position differs from the moving-stretch fit `at` by >6 cm (e.g. Raul sitting 20 cm further
      // back while parked with a tight interior camera right behind his head), preserve exact parked coordinates
      // via `with.keys` while keeping the moving portion rock-solid at `at` (zero high-speed jitter).
      const size_t span_count = last - i + 1;
      bool parked_differs = false;
      for (size_t k = 0; k < span_count && !parked_differs; ++k) {
        const Look& lk = looks[i + k];
        if (std::fabs(lk.look.speed) < 0.5f) {
          const VehiclePlace& p = lk.look.at;
          if (std::fabs(p.across - at.across) > 0.06f || std::fabs(p.along - at.along) > 0.06f ||
              std::fabs(p.up - at.up) > 0.06f || std::fabs(std::remainder(p.turn - at.turn, 6.2831853f)) > 0.12f) {
            parked_differs = true;
          }
        }
      }
      if (parked_differs && span_count >= 2) {
        with.keys.reserve(span_count + 2);
        if (with.from < looks[i].frame) with.keys.push_back({with.from, with.begins});
        for (size_t k = 0; k < span_count; ++k) {
          const Look& lk = looks[i + k];
          const float spd = std::fabs(lk.look.speed);
          if (spd < 0.5f) {
            with.keys.push_back({lk.frame, lk.look.at});
          } else if (spd < 2.0f) {
            const float blend = (spd - 0.5f) / 1.5f;
            VehiclePlace p = lk.look.at;
            p.across += (at.across - p.across) * blend;
            p.along += (at.along - p.along) * blend;
            p.up += (at.up - p.up) * blend;
            p.turn = std::remainder(p.turn + std::remainder(at.turn - p.turn, 6.2831853f) * blend, 6.2831853f);
            with.keys.push_back({lk.frame, p});
          } else {
            with.keys.push_back({lk.frame, at});
          }
        }
        if (with.until > looks[last].frame) with.keys.push_back({with.until, with.ends});
      }
      out->push_back(std::move(with));
    }
    i = last + 1;
  }
}

// The stretches in which they are on it by the looks `from` up to `until`: in the place they have most of the time, and then in
// those they have in what that leaves over, for they may have moved over by less than would tell the two apart at once.
void PlacesIn(const std::vector<Look>& looks, size_t from, size_t until, const LooksAt& look, const ActorWays& ways, const Mover& mover,
              std::vector<AlongWith>* out) {
  VehiclePlace at;
  float late = 0;
  if (from >= until || !PlaceIn(looks, from, until, mover, &at, &late)) return;
  std::vector<AlongWith> found;
  StretchesAt(looks, look, ways, mover, at, late, &found);
  out->insert(out->end(), found.begin(), found.end());
  const auto held = [&](size_t i) { return AlongAt(found, looks[i].frame) != nullptr; };
  for (size_t i = from, next = from; i < until; i = next) {
    while (next < until && held(next) == held(i)) ++next;
    if (!held(i) && next - i < until - from) PlacesIn(looks, i, next, look, ways, mover, out);
  }
}

float MedianOf(std::vector<float>& vals) {
  const auto mid = vals.begin() + static_cast<ptrdiff_t>(vals.size() / 2);
  std::nth_element(vals.begin(), mid, vals.end());
  return *mid;
}

// The looks that are of a scene of the game, taken out of `looks`. In play somebody's place is read a tick later than the vehicle's,
// now and then two. In a scene both are read as one, and the rows of both have the scene's time (core/scene_clock.h): they go
// along with it as they were recorded, frame by frame, and are neither moved on nor held in one place.
// What is left are the stretches of looks in play, each without a gap.
std::vector<std::vector<Look>> AlongInScenes(const ActorWays& ways, const Mover& mover, const LooksAt& look, double step, const std::vector<Look>& looks,
                                             std::vector<AlongWith>* out) {
  constexpr double kSceneAtLeast = 0.5;   // seconds; for less they are put where they were
  std::vector<std::vector<Look>> play(1);
  for (size_t a = 0; a < looks.size();) {
    if (!ways.InAScene(looks[a].frame)) {
      play.back().push_back(looks[a++]);
      continue;
    }
    if (!play.back().empty()) play.emplace_back();
    size_t b = a;
    int fast = 0;
    for (; b < looks.size() && ways.InAScene(looks[b].frame); ++b) fast += std::fabs(looks[b].look.speed) >= kFasterThanAlong ? 1 : 0;
    if (fast * kLooksEvery >= kSceneAtLeast) {
      AlongWith with;
      with.vehicle = mover.item->id;
      with.from = looks[a].frame;
      with.until = std::min(ways.last, b < looks.size() ? looks[b].frame : looks[b - 1].frame + step);
      Look one;
      for (double frame = with.from; frame <= with.until; frame += 1) {
        if (look(frame, &one)) with.keys.push_back({frame, one.look.at});
      }
      if (with.keys.size() >= 2) {
        with.at = with.begins = with.keys.front().at;
        with.ends = with.keys.back().at;
        with.until = std::min(with.until, with.keys.back().frame + 1);
        out->push_back(std::move(with));
      }
    }
    a = b;
  }
  return play;
}

// The stretches among looks of play that follow one another.
void AlongInPlay(const ActorWays& ways, const Mover& mover, const LooksAt& look, double step, const std::vector<Look>& looks, std::vector<AlongWith>* out) {
  // They are in one place on it as long as they are there across it, over the ground and in the way they face, whatever the speed.
  size_t begins = 0;
  VehiclePlace least, most;
  for (size_t i = 0; i <= looks.size(); ++i) {
    if (i < looks.size()) {
      const VehiclePlace& now = looks[i].look.at;
      const float turn = i == begins ? 0 : std::remainder(now.turn - looks[begins].look.at.turn, 6.2831853f);
      if (i == begins) {
        least = most = now;
        least.turn = most.turn = 0;
      }
      VehiclePlace low = least, high = most;
      low.across = std::min(low.across, now.across), high.across = std::max(high.across, now.across);
      low.up = std::min(low.up, now.up), high.up = std::max(high.up, now.up);
      low.turn = std::min(low.turn, turn), high.turn = std::max(high.turn, turn);
      if (high.across - low.across <= 2 * kSamePlaceOn && high.up - low.up <= 2 * kSamePlaceOn && high.turn - low.turn <= 2 * kSameTurnOn) {
        least = low, most = high;
        continue;
      }
    }
    PlacesIn(looks, begins, i, look, ways, mover, out);
    if (i == looks.size()) break;
    begins = i--;   // the one that is elsewhere begins the next
  }
  // Actors moving/turning inside a speeding cabin (e.g. bus) stay inside the vehicle's footprint even though
  // they exceed the static kSamePlaceOn/kSameTurnOn thresholds. Denoise the async recording-tick sawtooth in `along`
  // with median + moving-average filtering, and collapse nearly-stationary spans to static attachments so the ped
  // rides rock-solid with zero per-tick re-attach jitter.
  constexpr float kCabinUsuallyLate = 0.04f;
  const float half_len = mover.size.length * 0.5f + kOnItWithin;
  for (size_t a = 0; a < looks.size();) {
    if (AlongAt(*out, looks[a].frame) != nullptr) {
      ++a;
      continue;
    }
    size_t b = a;
    int fast_count = 0;
    while (b < looks.size() && AlongAt(*out, looks[b].frame) == nullptr) {
      if (std::fabs(looks[b].look.speed) >= kFasterThanAlong) ++fast_count;
      ++b;
    }
    const size_t count = b - a;
    if (static_cast<double>(fast_count) * kLooksEvery >= kAlongAtLeast && count >= 2) {
      std::vector<VehicleLook> sub(count);
      for (size_t k = 0; k < count; ++k) sub[k] = looks[a + k].look;
      VehiclePlace est{};
      float est_late = 0.0f;
      if (!PlaceAtAStand(sub, &est, &est_late) || est_late <= 0.005f) est_late = kCabinUsuallyLate;

      std::vector<VehiclePlace> raw(count);
      for (size_t k = 0; k < count; ++k) {
        VehiclePlace p = looks[a + k].look.at;
        p.along = std::clamp(p.along + est_late * looks[a + k].look.speed, -half_len, half_len);
        raw[k] = p;
      }
      // Step 1: median filter (9-sample = 0.9 s on `along` to crush 5-10 Hz recording-tick sawtooth; 3-sample on across/up/turn).
      std::vector<VehiclePlace> med(count);
      std::vector<float> buf;
      buf.reserve(11);
      for (size_t k = 0; k < count; ++k) {
        const size_t al_lo = k >= 4 ? k - 4 : 0;
        const size_t al_hi = std::min(count - 1, k + 4);
        buf.clear();
        for (size_t j = al_lo; j <= al_hi; ++j) buf.push_back(raw[j].along);
        med[k].along = MedianOf(buf);

        const size_t lo = k >= 1 ? k - 1 : 0;
        const size_t hi = std::min(count - 1, k + 1);
        buf.clear();
        for (size_t j = lo; j <= hi; ++j) buf.push_back(raw[j].across);
        med[k].across = MedianOf(buf);
        buf.clear();
        for (size_t j = lo; j <= hi; ++j) buf.push_back(raw[j].up);
        med[k].up = MedianOf(buf);
        const float ref_t = raw[k].turn;
        buf.clear();
        for (size_t j = lo; j <= hi; ++j) buf.push_back(std::remainder(raw[j].turn - ref_t, 6.2831853f));
        med[k].turn = std::remainder(ref_t + MedianOf(buf), 6.2831853f);
      }
      // Step 2: moving average (7-sample on `along`, 5-sample on across/up/turn).
      std::vector<VehiclePlace> smooth(count);
      float min_ac = 1e9f, max_ac = -1e9f, min_al = 1e9f, max_al = -1e9f, min_up = 1e9f, max_up = -1e9f;
      float min_dt = 1e9f, max_dt = -1e9f;
      const float base_turn = med.front().turn;
      for (size_t k = 0; k < count; ++k) {
        if (std::fabs(looks[a + k].look.speed) < 0.5f) {
          smooth[k] = raw[k];
        } else {
          const size_t al_lo = k >= 3 ? k - 3 : 0;
          const size_t al_hi = std::min(count - 1, k + 3);
          float sum_al = 0.0f;
          for (size_t j = al_lo; j <= al_hi; ++j) sum_al += med[j].along;
          smooth[k].along = sum_al / static_cast<float>(al_hi - al_lo + 1);

          const size_t lo = k >= 2 ? k - 2 : 0;
          const size_t hi = std::min(count - 1, k + 2);
          const float n = static_cast<float>(hi - lo + 1);
          float sum_ac = 0.0f, sum_up = 0.0f, sum_dt = 0.0f;
          const float ref_t = med[k].turn;
          for (size_t j = lo; j <= hi; ++j) {
            sum_ac += med[j].across;
            sum_up += med[j].up;
            sum_dt += std::remainder(med[j].turn - ref_t, 6.2831853f);
          }
          smooth[k].across = sum_ac / n;
          smooth[k].up = sum_up / n;
          smooth[k].turn = std::remainder(ref_t + sum_dt / n, 6.2831853f);
        }

        min_ac = std::min(min_ac, smooth[k].across);
        max_ac = std::max(max_ac, smooth[k].across);
        min_al = std::min(min_al, smooth[k].along);
        max_al = std::max(max_al, smooth[k].along);
        min_up = std::min(min_up, smooth[k].up);
        max_up = std::max(max_up, smooth[k].up);
        const float dt = std::remainder(smooth[k].turn - base_turn, 6.2831853f);
        min_dt = std::min(min_dt, dt);
        max_dt = std::max(max_dt, dt);
      }

      AlongWith with;
      with.vehicle = mover.item->id;
      with.from = looks[a].frame;
      with.until = std::min(ways.last, b < looks.size() ? looks[b].frame : looks[b - 1].frame + step);
      const bool essentially_static = (max_ac - min_ac) <= 0.12f && (max_al - min_al) <= 0.20f &&
                                      (max_up - min_up) <= 0.12f && (max_dt - min_dt) <= 0.15f;
      if (essentially_static) {
        VehiclePlace center{};
        buf.resize(count);
        for (size_t k = 0; k < count; ++k) buf[k] = smooth[k].across;
        center.across = MedianOf(buf);
        for (size_t k = 0; k < count; ++k) buf[k] = smooth[k].along;
        center.along = MedianOf(buf);
        for (size_t k = 0; k < count; ++k) buf[k] = smooth[k].up;
        center.up = MedianOf(buf);
        for (size_t k = 0; k < count; ++k) buf[k] = std::remainder(smooth[k].turn - base_turn, 6.2831853f);
        center.turn = std::remainder(base_turn + MedianOf(buf), 6.2831853f);
        with.at = with.begins = with.ends = center;
      } else {
        with.keys.reserve(count);
        for (size_t k = 0; k < count; ++k) with.keys.push_back({looks[a + k].frame, smooth[k]});
        with.at = with.begins = with.keys.front().at;
        with.ends = with.keys.back().at;
      }
      out->push_back(std::move(with));
    }
    a = b;
  }
}

// All of a take in which they are near one vehicle, around the frame `found`: how far that goes, and the stretches in it.
double AroundIt(const ActorWays& ways, const Mover& mover, double found, const std::vector<Ride>& rides, std::vector<AlongWith>* out) {
  const double step = std::max(1.0, std::round(kLooksEvery * ways.fps));
  const LooksAt anywhere = [&](double frame, Look* one) {
    if (frame < ways.first || frame > ways.last) return false;
    if (std::any_of(rides.begin(), rides.end(), [&](const Ride& ride) { return frame >= ride.from && (ride.until < 0 || frame < ride.until); })) return false;
    one->frame = frame;
    return LookAt(ways, mover, frame, &one->look);
  };
  std::vector<Look> looks;
  Look one;
  for (double frame = found - step; anywhere(frame, &one); frame -= step) looks.push_back(one);
  std::reverse(looks.begin(), looks.end());
  double frame = found;
  for (; anywhere(frame, &one); frame += step) looks.push_back(one);
  const LooksAt look = [&](double at, Look* is) { return !ways.InAScene(at) && anywhere(at, is); };
  for (const std::vector<Look>& part : AlongInScenes(ways, mover, anywhere, step, looks, out)) AlongInPlay(ways, mover, look, step, part, out);
  return std::max(frame, found + step);
}

}  // namespace

std::vector<AlongWith> GoesAlongWith(const Shot& shot, const Item& actor, const std::vector<WalkBlock>& blocks, const DriveTracks& tracks, int fps) {
  std::vector<AlongWith> out;
  fps = std::max(1, fps);
  ActorWays ways;
  ways.fps = fps;
  ways.clock = &shot.scene_clock;
  for (size_t w = 0; w < actor.walks.size() && w < blocks.size(); ++w) {
    Way way;
    way.walk = &actor.walks[w];
    way.block = &blocks[w];
    way.fps = fps;
    if (!IsTake(*way.walk) || way.walk->take.size() < 2) continue;
    way.first = way.block->start;
    way.last = way.first + TakeSeconds(way.walk->take) * fps;
    ways.ways.push_back(way);
  }
  if (ways.ways.empty()) return out;
  std::sort(ways.ways.begin(), ways.ways.end(), [](const Way& a, const Way& b) { return a.first < b.first; });
  ways.first = ways.ways.front().first;
  ways.last = ways.ways.front().last;
  for (const Way& w : ways.ways) ways.last = std::max(ways.last, w.last);

  const double coarse = std::max(1.0, std::round(kFindsEvery * fps));
  const float fast = static_cast<float>(kFasterThanAlong * coarse / fps);   // metres from one to the next
  std::vector<Mover> movers;
  std::vector<Ride> rides;
  std::vector<double> done;   // up to which frame each vehicle was looked at
  OnPath before;
  bool has_before = false;
  for (double frame = ways.first; frame <= ways.last; frame += coarse) {
    OnPath now;
    if (!ways.At(frame, &now)) {
      has_before = false;
      continue;
    }
    const bool moved = has_before && Apart(before.position.data(), now.position.data()) >= fast;
    before = now;
    has_before = true;
    if (!moved) continue;
    if (movers.empty()) {
      for (const Item& item : shot.items) {
        const auto track = item.kind == ItemKind::Vehicle ? tracks.by_item.find(item.id) : tracks.by_item.end();
        if (track == tracks.by_item.end() || !track->second || track->second->poses.size() < 2) continue;
        movers.push_back({&item, track->second.get(), VehicleSizeOf(item.kit)});
      }
      if (movers.empty()) return out;
      rides = RidesOf(actor);
    }
    done.resize(movers.size(), -1);
    for (size_t i = 0; i < movers.size(); ++i) {
      if (frame < done[i]) continue;
      // Near it all through this step, and it went as far.
      constexpr float kNear = 8.0f;
      const std::vector<VehiclePose>& poses = movers[i].track->poses;
      const auto pose_at = [&](double at) { return poses[std::min(poses.size() - 1, static_cast<size_t>(std::max(0.0, at)))].position; };
      const float* const there = pose_at(frame);
      if (Apart(there, now.position.data()) > kNear + movers[i].size.length * 0.5f || Apart(there, pose_at(frame - coarse)) < fast) continue;
      VehicleLook look;
      if (LookAt(ways, movers[i], frame, &look)) done[i] = AroundIt(ways, movers[i], frame, rides, &out);
    }
  }
  std::sort(out.begin(), out.end(), [](const AlongWith& a, const AlongWith& b) { return a.from < b.from; });
  // With one vehicle at a time, the one they were with first. One place that was found twice is one stretch.
  size_t kept = 0;
  for (const AlongWith& with : out) {
    AlongWith* const before_w = kept > 0 ? &out[kept - 1] : nullptr;
    if (before_w && before_w->keys.empty() && with.keys.empty() && before_w->vehicle == with.vehicle &&
        with.from <= before_w->until + kMissesFor * fps && SamePlace(with.at, before_w->at)) {
      if (with.until > before_w->until) {
        before_w->until = with.until;
        before_w->ends = with.ends;
      }
    } else if (!before_w || with.from >= before_w->until) {
      if (before_w && before_w->vehicle == with.vehicle && with.from > before_w->until &&
          with.from <= before_w->until + kMissesFor * fps) {
        before_w->until = with.from;
      }
      out[kept++] = with;
    } else if (before_w->vehicle == with.vehicle && (!before_w->keys.empty() || !with.keys.empty())) {
      // Never drop a stretch when a moving-cabin keyed stretch slightly overlaps an adjacent static stretch on the same vehicle.
      if (!before_w->keys.empty() && with.keys.empty() && with.until > before_w->until) {
        before_w->until = std::min(before_w->until, with.from);
        if (before_w->until <= before_w->from) {
          *before_w = with;
        } else {
          out[kept++] = with;
        }
      } else if (before_w->keys.empty() && !with.keys.empty() && with.until > before_w->until) {
        AlongWith rest = with;
        rest.from = before_w->until;
        out[kept++] = std::move(rest);
      }
    } else if (before_w->keys.empty() && with.keys.empty() && before_w->vehicle == with.vehicle &&
               with.until - before_w->until >= kAlongAtLeast * fps) {
      // They moved on it by so little that for a moment they are at both places.
      AlongWith rest = with;
      rest.from = before_w->until;
      rest.begins = before_w->ends;
      out[kept++] = rest;
    }
  }
  out.resize(kept);
  return out;
}

uint64_t AlongMadeOf(const Item& actor, const ActorPlan& plan) {
  uint64_t sum = plan.made_of;   // the walks, their takes and the frames a second
  const auto add = [&](const auto& value) {
    uint32_t bits = 0;
    static_assert(sizeof(value) == sizeof(bits));
    std::memcpy(&bits, &value, sizeof(bits));
    sum = (sum ^ bits) * 1099511628211ull;
    sum ^= sum >> 32;
  };
  for (const Ride& ride : RidesOf(actor)) {
    for (const int one : {ride.vehicle, ride.from, ride.until}) add(one);
  }
  for (const WalkBlock& block : plan.blocks) {
    add(block.start);
    for (const float one : block.from) add(one);
    add(block.from_heading);
  }
  return sum;
}

const AlongWith* AlongAt(const std::vector<AlongWith>& stretches, double frame) {
  for (const AlongWith& with : stretches) {
    if (frame >= with.from && frame < with.until) return &with;
  }
  return nullptr;
}

VehiclePlace PlaceAlong(const AlongWith& with, double frame, int fps) {
  if (!with.keys.empty()) {
    if (frame <= with.keys.front().frame) return with.keys.front().at;
    if (frame >= with.keys.back().frame) return with.keys.back().at;
    const auto hi = std::lower_bound(with.keys.begin(), with.keys.end(), frame,
                                     [](const AlongWith::Key& k, double f) { return k.frame < f; });
    if (hi == with.keys.begin()) return hi->at;
    const AlongWith::Key& a = *(hi - 1);
    const AlongWith::Key& b = *hi;
    const double span = b.frame - a.frame;
    const float t = span > 1e-6 ? static_cast<float>(std::clamp((frame - a.frame) / span, 0.0, 1.0)) : 0.0f;
    VehiclePlace out;
    out.across = a.at.across + (b.at.across - a.at.across) * t;
    out.along = a.at.along + (b.at.along - a.at.along) * t;
    out.up = a.at.up + (b.at.up - a.at.up) * t;
    out.turn = std::remainder(a.at.turn + std::remainder(b.at.turn - a.at.turn, 6.2831853f) * t, 6.2831853f);
    return out;
  }
  VehiclePlace at = with.at;
  const double over = std::min(kGoesOverIn * std::max(1, fps), (with.until - with.from) / 2);
  const auto bring = [&](const VehiclePlace& to, double away) {
    if (away >= over) return;
    const float share = static_cast<float>(0.5 + 0.5 * std::cos(3.14159265 * std::max(0.0, away) / over));
    at.across += (to.across - with.at.across) * share;
    at.along += (to.along - with.at.along) * share;
    at.up += (to.up - with.at.up) * share;
    at.turn += std::remainder(to.turn - with.at.turn, 6.2831853f) * share;
  };
  bring(with.begins, frame - with.from);
  bring(with.ends, with.until - frame);
  return at;
}

}  // namespace gta6d
