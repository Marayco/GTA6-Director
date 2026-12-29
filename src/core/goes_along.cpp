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

// Where they are on the vehicle at a frame, and how fast it goes. False when they are nowhere near it.
bool LookAt(const Way& way, const Mover& mover, double frame, VehicleLook* out) {
  constexpr float kNoFurther = 12.0f;   // metres beside or over it
  const VehiclePose pose = TrackAt(*mover.track, frame);
  const OnPath on = way.At(frame);
  if (Apart(pose.position, on.position.data()) > mover.size.length * 0.5f + kNoFurther) return false;
  const float ground[3] = {pose.position[0], pose.position[1] - kVehicleRest, pose.position[2]};
  const float turn[3] = {pose.pitch, pose.bank, pose.heading};
  out->at = PlaceOnVehicle(ground, turn, on.position, on.heading);
  const double half = kLooksEvery * way.fps / 2, ends = static_cast<double>(mover.track->poses.size()) - 1;
  const double since = std::max(0.0, std::min(frame, ends) - half), until = std::min(ends, frame + half);   // not over the ends of its track
  const VehiclePose before = TrackAt(*mover.track, since), after = TrackAt(*mover.track, until);
  const float forward[3] = {-std::sin(pose.heading) * std::cos(pose.pitch), std::sin(pose.pitch), -std::cos(pose.heading) * std::cos(pose.pitch)};
  float goes = 0;
  for (int i = 0; i < 3; ++i) goes += (after.position[i] - before.position[i]) * forward[i];
  out->speed = until > since ? goes * static_cast<float>(way.fps / (until - since)) : 0;
  // As late as somebody may be read, they are behind it by that much.
  const float late = kMostLate * std::fabs(out->speed) + kLateVaries * std::fabs(out->speed);
  VehiclePlace place = out->at;
  place.along += std::clamp(-place.along, -late, late);
  return IsOnVehicle(place, mover.size, kOnItWithin);
}

bool Within(const VehicleLook& look, const VehiclePlace& at, float late) {
  return std::fabs(look.at.across - at.across) <= kSamePlaceOn && std::fabs(look.at.up - at.up) <= kSamePlaceOn &&
         std::fabs(std::remainder(look.at.turn - at.turn, 6.2831853f)) <= kSameTurnOn &&
         std::fabs(look.at.along + late * look.speed - at.along) <= kSamePlaceOn + kLateVaries * std::fabs(look.speed);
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
void StretchesAt(const std::vector<Look>& looks, const LooksAt& look, const Way& way, const Mover& mover, const VehiclePlace& at, float late,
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
      with.from = KeepsItTo(looks[i].frame, -1, way.first, keeps, &with.begins);
      with.until = std::min(way.last, KeepsItTo(looks[last].frame, 1, way.last, keeps, &with.ends) + std::ldexp(1.0, -kHalvings));
      out->push_back(with);
    }
    i = last + 1;
  }
}

// The stretches in which they are on it by the looks `from` up to `until`: in the place they have most of the time, and then in
// those they have in what that leaves over, for they may have moved over by less than would tell the two apart at once.
void PlacesIn(const std::vector<Look>& looks, size_t from, size_t until, const LooksAt& look, const Way& way, const Mover& mover, std::vector<AlongWith>* out) {
  VehiclePlace at;
  float late = 0;
  if (from >= until || !PlaceIn(looks, from, until, mover, &at, &late)) return;
  std::vector<AlongWith> found;
  StretchesAt(looks, look, way, mover, at, late, &found);
  out->insert(out->end(), found.begin(), found.end());
  const auto held = [&](size_t i) { return AlongAt(found, looks[i].frame) != nullptr; };
  for (size_t i = from, next = from; i < until; i = next) {
    while (next < until && held(next) == held(i)) ++next;
    if (!held(i) && next - i < until - from) PlacesIn(looks, i, next, look, way, mover, out);
  }
}

// All of a take in which they are near one vehicle, around the frame `found`: how far that goes, and the stretches in it.
double AroundIt(const Way& way, const Mover& mover, double found, const std::vector<Ride>& rides, std::vector<AlongWith>* out) {
  const double step = std::max(1.0, std::round(kLooksEvery * way.fps));
  const LooksAt look = [&](double frame, Look* one) {
    if (frame < way.first || frame > way.last) return false;
    if (std::any_of(rides.begin(), rides.end(), [&](const Ride& ride) { return frame >= ride.from && (ride.until < 0 || frame < ride.until); })) return false;
    one->frame = frame;
    return LookAt(way, mover, frame, &one->look);
  };
  std::vector<Look> looks;
  Look one;
  for (double frame = found - step; look(frame, &one); frame -= step) looks.push_back(one);
  std::reverse(looks.begin(), looks.end());
  double frame = found;
  for (; look(frame, &one); frame += step) looks.push_back(one);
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
    PlacesIn(looks, begins, i, look, way, mover, out);
    if (i == looks.size()) break;
    begins = i--;   // the one that is elsewhere begins the next
  }
  return std::max(frame, found + step);
}

}  // namespace

std::vector<AlongWith> GoesAlongWith(const Shot& shot, const Item& actor, const std::vector<WalkBlock>& blocks, const DriveTracks& tracks, int fps) {
  std::vector<AlongWith> out;
  fps = std::max(1, fps);
  const double coarse = std::max(1.0, std::round(kFindsEvery * fps));
  const float fast = static_cast<float>(kFasterThanAlong * coarse / fps);   // metres from one to the next
  std::vector<Mover> movers;
  std::vector<Ride> rides;
  for (size_t w = 0; w < actor.walks.size() && w < blocks.size(); ++w) {
    Way way;
    way.walk = &actor.walks[w];
    way.block = &blocks[w];
    way.fps = fps;
    if (!IsTake(*way.walk) || way.walk->take.size() < 2) continue;
    way.first = way.block->start;
    way.last = way.first + TakeSeconds(way.walk->take) * fps;
    OnPath before = way.At(way.first);
    std::vector<double> done;   // up to which frame each vehicle was looked at in this take
    for (double frame = way.first + coarse; frame <= way.last; frame += coarse) {
      const OnPath now = way.At(frame);
      const double went = Apart(before.position.data(), now.position.data());
      before = now;
      if (went < fast) continue;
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
        if (LookAt(way, movers[i], frame, &look)) done[i] = AroundIt(way, movers[i], frame, rides, &out);
      }
    }
  }
  std::sort(out.begin(), out.end(), [](const AlongWith& a, const AlongWith& b) { return a.from < b.from; });
  // With one vehicle at a time, the one they were with first. One place that was found twice is one stretch.
  size_t kept = 0;
  for (const AlongWith& with : out) {
    AlongWith* const before = kept > 0 ? &out[kept - 1] : nullptr;
    if (before && before->vehicle == with.vehicle && with.from <= before->until + kMissesFor * fps && SamePlace(with.at, before->at)) {
      if (with.until > before->until) {
        before->until = with.until;
        before->ends = with.ends;
      }
    } else if (!before || with.from >= before->until) {
      out[kept++] = with;
    } else if (before->vehicle == with.vehicle && with.until - before->until >= kAlongAtLeast * fps) {
      // They moved on it by so little that for a moment they are at both places.
      AlongWith rest = with;
      rest.from = before->until;
      rest.begins = before->ends;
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
