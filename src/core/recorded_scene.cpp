#include "core/recorded_scene.h"

#include <algorithm>
#include <cmath>
#include <deque>

#include "core/drive_plan.h"
#include "core/ride.h"

namespace gta6d {
namespace {

float Apart(const WalkPoint& a, const WalkPoint& b) {
  return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

// How near the track came to the way the person went, metres: every fifth of each is enough to tell.
float Nearest(const std::vector<BodySample>& part, const std::vector<BodySample>& path) {
  if (path.empty()) return 0;
  float nearest = 1e9f;
  const size_t step_part = std::max<size_t>(1, part.size() / 100);
  const size_t step_path = std::max<size_t>(1, path.size() / 200);
  for (size_t i = 0; i < part.size(); i += step_part) {
    for (size_t j = 0; j < path.size(); j += step_path) nearest = std::min(nearest, Apart(part[i].place, path[j].place));
  }
  return nearest;
}

const Item* ItemOf(const Shot& shot, int id) {
  for (const Item& item : shot.items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

}  // namespace

std::vector<BodySample> PlayablePart(const OtherTrack& track) {
  const float fastest = track.vehicle ? kVehicleFastest : kPersonFastest;
  std::vector<BodySample> best, piece;
  const auto done = [&] {
    const double length = piece.size() < 2 ? 0.0 : piece.back().seconds - piece.front().seconds;
    const double had = best.size() < 2 ? 0.0 : best.back().seconds - best.front().seconds;
    if (length > had) best = piece;
    piece.clear();
  };
  for (const OtherSample& sample : track.samples) {
    if (!track.vehicle && sample.seated) {
      done();
      continue;
    }
    if (!piece.empty()) {
      const BodySample& last = piece.back();
      const double gap = sample.body.seconds - last.seconds;
      if (!(gap > 0)) continue;   // not after the one before: left out
      if (gap > kOtherMostGap || Apart(sample.body.place, last.place) > fastest * gap) done();
    }
    piece.push_back(sample.body);
  }
  done();
  if (best.size() < 2 || best.back().seconds - best.front().seconds < kOtherLeastSeconds) best.clear();
  return best;
}

namespace {

constexpr int kOnFoot = -1;
constexpr int kInNoVehicleOfTheFilm = -2;

struct Tick {
  const BodySample* body = nullptr;
  int car = kOnFoot;
  int seat = 0;
};

// The track's ticks in the order of time, each with where they were: a seated one of an unknown vehicle is in the one
// they were in the tick before, one of an unknown seat on the one they had in that vehicle. Who was never seen on a seat
// of it (they only tried to get in) was on foot.
std::vector<Tick> TicksOf(const OtherTrack& track, const std::vector<int>& cars) {
  std::vector<Tick> ticks;
  std::vector<int> from;   // the vehicle as it was seen
  for (const OtherSample& sample : track.samples) {
    if (!ticks.empty() && !(sample.body.seconds > ticks.back().body->seconds)) continue;   // not after the one before
    Tick tick;
    tick.body = &sample.body;
    tick.seat = sample.seated ? sample.seat : 0;
    int car = sample.seated ? sample.car : kOnFoot;
    if (sample.seated && car < 0) car = !from.empty() && from.back() != kOnFoot ? from.back() : kInNoVehicleOfTheFilm;
    from.push_back(car);
    tick.car = car >= 0 && std::find(cars.begin(), cars.end(), car) == cars.end() ? kInNoVehicleOfTheFilm : car;
    ticks.push_back(tick);
  }
  for (size_t i = 0; i < ticks.size();) {
    size_t end = i;
    int known = -1;
    for (; end < ticks.size() && ticks[end].car == ticks[i].car; ++end) {
      if (known < 0) known = ticks[end].seat;
    }
    if (ticks[i].car >= 0) {
      for (size_t k = i; k < end; ++k) {
        if (known < 0) ticks[k].car = kOnFoot;
        else if (ticks[k].seat >= 0) known = ticks[k].seat;
        ticks[k].seat = std::max(0, known);
      }
    }
    i = end;
  }
  return ticks;
}

double Lasts(const std::vector<Tick>& ticks) { return ticks.size() < 2 ? 0.0 : ticks.back().body->seconds - ticks.front().body->seconds; }

// The longest stretch without a gap, a jump or a vehicle the film has not.
std::vector<Tick> LongestVisit(const std::vector<Tick>& ticks) {
  std::vector<Tick> best, piece;
  const auto done = [&] {
    if (Lasts(piece) > Lasts(best)) best = piece;
    piece.clear();
  };
  for (const Tick& tick : ticks) {
    if (tick.car == kInNoVehicleOfTheFilm) {
      done();
      continue;
    }
    if (!piece.empty()) {
      const double gap = tick.body->seconds - piece.back().body->seconds;
      const float fastest = tick.car == kOnFoot && piece.back().car == kOnFoot ? kPersonFastest : kVehicleFastest;
      if (gap > kOtherMostGap || Apart(tick.body->place, piece.back().body->place) > fastest * gap) done();
    }
    piece.push_back(tick);
  }
  done();
  if (Lasts(best) < kOtherLeastSeconds) best.clear();
  return best;
}

}  // namespace

std::vector<BodySample> WalkedOver(const std::vector<BodySample>& samples, bool vehicle) {
  std::vector<BodySample> out;
  out.reserve(samples.size());
  for (const BodySample& sample : samples) {
    if (!out.empty()) {
      const BodySample& last = out.back();
      const double gap = sample.seconds - last.seconds;
      const bool long_gone = gap > kLongGone;
      const float fastest = vehicle ? (long_gone ? 0.0f : kVehicleFastest) : long_gone ? kWalksOnAt : kPersonFastest;
      if (gap > kOtherMostGap && Apart(sample.place, last.place) > std::max(fastest * static_cast<float>(gap), kHasNotMoved)) {
        BodySample stands = last;
        stands.seconds = sample.seconds - kPutThereWithin;
        stands.jumping = stands.climbing = stands.burnout = false;
        stands.wheels = {};
        out.push_back(stands);
      }
    }
    out.push_back(sample);
  }
  return out;
}

PersonWay WayOf(const OtherTrack& track, const std::vector<int>& cars) {
  PersonWay way;
  std::vector<Tick> ticks = TicksOf(track, cars);
  std::deque<BodySample> waits;   // where they stand meanwhile, each tick of it
  if (!track.with) {
    ticks = LongestVisit(ticks);
  } else {
    for (size_t i = 0; i < ticks.size(); ++i) {
      Tick& tick = ticks[i];
      if (tick.car != kInNoVehicleOfTheFilm) continue;
      BodySample stands = i > 0 ? *ticks[i - 1].body : *tick.body;
      stands.seconds = tick.body->seconds;
      stands.jumping = stands.climbing = false;
      waits.push_back(stands);
      tick.body = &waits.back();
      tick.car = kOnFoot;
      tick.seat = 0;
      way.lost = true;
    }
  }
  const auto one_tick_only = [](const PersonPart& part) { return part.car >= 0 && part.samples.size() < 2; };
  for (const Tick& tick : ticks) {
    const bool goes_on = !way.parts.empty() && way.parts.back().car == tick.car && (tick.car < 0 || way.parts.back().seat == tick.seat);
    if (!goes_on) {
      // One tick in a vehicle, or on another of its seats, is none.
      if (!way.parts.empty() && one_tick_only(way.parts.back())) {
        const BodySample alone = way.parts.back().samples.front();
        way.parts.pop_back();
        if (!way.parts.empty()) way.parts.back().samples.push_back(alone);
      }
      // On foot for a moment between two ticks on the same seat: they never got out.
      const size_t n = way.parts.size();
      if (n >= 2 && tick.car >= 0 && way.parts[n - 1].car < 0 && way.parts[n - 2].car == tick.car && way.parts[n - 2].seat == tick.seat &&
          tick.body->seconds - way.parts[n - 2].samples.back().seconds <= kOutOfItAtLeast) {
        way.parts.pop_back();
      }
    }
    if (way.parts.empty() || way.parts.back().car != tick.car || (tick.car >= 0 && way.parts.back().seat != tick.seat)) {
      PersonPart part;
      part.car = tick.car;
      part.seat = tick.seat;
      way.parts.push_back(part);
    }
    way.parts.back().samples.push_back(*tick.body);
  }
  if (!way.parts.empty() && one_tick_only(way.parts.back())) way.parts.pop_back();
  if (way.parts.empty() || !(way.seconds() > 0)) return {};
  for (PersonPart& part : way.parts) {
    if (track.with && part.car < 0) part.samples = WalkedOver(part.samples);
  }
  return way;
}

std::vector<KeptOther> KeptOthers(const std::vector<OtherTrack>& tracks, const std::vector<BodySample>& path,
                                  const std::vector<GunSample>& gun, const std::vector<int>& own_cars) {
  std::vector<KeptOther> all;   // the vehicles, then the people
  std::vector<int> first;       // in the order of `all`: 2 goes with the person, 1 aimed at, shot or dead
  const auto in_order = [&] {
    std::vector<size_t> order(all.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
      if (first[a] != first[b]) return first[a] > first[b];
      return all[a].nearest < all[b].nearest;
    });
    std::vector<KeptOther> sorted;
    std::vector<int> firsts;
    for (const size_t i : order) {
      sorted.push_back(std::move(all[i]));
      firsts.push_back(first[i]);
    }
    all = std::move(sorted);
    first = std::move(firsts);
  };

  // The vehicles: those of the ones who go with the person, then the nearest.
  std::vector<int> theirs;
  for (const OtherTrack& track : tracks) {
    if (track.vehicle || !track.with) continue;
    for (const OtherSample& sample : track.samples) {
      if (sample.seated && sample.car >= 0 && (theirs.empty() || theirs.back() != sample.car)) theirs.push_back(sample.car);
    }
  }
  for (const OtherTrack& track : tracks) {
    if (!track.vehicle || track.kit.empty()) continue;
    const bool with = track.with || (track.key >= 0 && std::find(theirs.begin(), theirs.end(), track.key) != theirs.end());
    KeptOther kept;
    kept.track = &track;
    kept.with = with;
    if (with) {
      std::vector<BodySample> samples;
      for (const OtherSample& sample : track.samples) {
        if (samples.empty() || sample.body.seconds > samples.back().seconds) samples.push_back(sample.body);
      }
      if (samples.size() >= 2) kept.part = WalkedOver(samples, true);
    } else {
      kept.part = PlayablePart(track);
    }
    if (kept.part.empty()) continue;
    kept.nearest = Nearest(kept.part, path);
    first.push_back(with ? 2 : 0);
    all.push_back(std::move(kept));
  }
  in_order();
  std::vector<int> cars = own_cars;
  size_t vehicles = 0;
  while (vehicles < all.size() && (all[vehicles].with || vehicles < static_cast<size_t>(kMostKeptVehicles))) {
    if (all[vehicles].track->key >= 0) cars.push_back(all[vehicles].track->key);
    ++vehicles;
  }
  all.resize(vehicles);
  first.resize(vehicles);

  // The people.
  for (const OtherTrack& track : tracks) {
    if (track.vehicle || track.kit.empty()) continue;
    KeptOther kept;
    kept.track = &track;
    kept.with = track.with;
    if (track.died >= 0) {
      // What they did until they died: after that they lie where they fell.
      OtherTrack alive = track;
      alive.samples.erase(std::remove_if(alive.samples.begin(), alive.samples.end(),
                                         [&](const OtherSample& sample) { return sample.body.seconds > track.died; }),
                          alive.samples.end());
      kept.way = WayOf(alive, cars);
    } else {
      kept.way = WayOf(track, cars);
    }
    if (kept.way.parts.empty()) continue;
    kept.nearest = 1e9f;
    for (const PersonPart& part : kept.way.parts) kept.nearest = std::min(kept.nearest, Nearest(part.samples, path));
    const bool shot = track.key >= 0 && std::any_of(gun.begin(), gun.end(), [&](const GunSample& sample) {
                        return sample.target == track.key && (sample.aiming || sample.shooting);
                      });
    first.push_back(track.with ? 2 : shot || track.died >= 0 ? 1 : 0);
    all.push_back(std::move(kept));
  }
  in_order();
  // Who has the wheel of a vehicle comes before those beside and behind them.
  const auto rides = [](const KeptOther& kept, bool wheel) {
    return std::any_of(kept.way.parts.begin(), kept.way.parts.end(), [&](const PersonPart& part) { return part.car >= 0 && (!wheel || part.seat == 0); });
  };
  std::vector<bool> stays(all.size(), false);
  int riders = 0, walkers = 0;
  for (const bool wheel : {true, false}) {
    for (size_t i = 0; i < all.size(); ++i) {
      if (stays[i]) continue;
      if (all[i].track->vehicle || all[i].with) {
        stays[i] = true;
      } else if (rides(all[i], false)) {
        if (wheel && !rides(all[i], true)) continue;
        stays[i] = riders < kMostKeptRiders;
        riders += stays[i] ? 1 : 0;
      } else if (wheel) {
        stays[i] = walkers < kMostKeptPeople;
        walkers += stays[i] ? 1 : 0;
      }
    }
  }
  std::vector<KeptOther> out;
  for (size_t i = 0; i < all.size(); ++i) {
    if (stays[i]) out.push_back(std::move(all[i]));
  }
  return out;
}

bool OnlySatInARecording(const Shot& shot, const Item& item, std::string* take) {
  take->clear();
  if (item.kind != ItemKind::Actor || item.rides == 0 || item.seat_body.has()) return false;
  if (std::any_of(item.walks.begin(), item.walks.end(), IsTake)) return false;
  for (const Ride& ride : RidesOf(item)) {
    const Item* vehicle = ItemOf(shot, ride.vehicle);
    if (!vehicle || !take->empty()) continue;
    for (const Drive& drive : vehicle->drives) {
      if (take->empty() && !drive.take.empty()) *take = drive.name;
    }
  }
  return item.passing || (item.stands_in && !take->empty());
}

bool InScene(const Shot& shot, const Item& item, double frame, int fps, const GaitTable& gaits) {
  Riding riding;
  if (item.kind == ItemKind::Actor && RidesAt(shot, item, static_cast<int>(std::floor(frame)), &riding)) {
    const Item* vehicle = ItemOf(shot, riding.vehicle);
    if (vehicle && vehicle->kind == ItemKind::Vehicle) return InScene(shot, *vehicle, frame, fps, gaits);
  }
  if (!item.passing) return true;
  if (item.kind == ItemKind::Vehicle) {
    for (const DriveBlock& block : DriveBlocks(item, fps)) {
      if (frame >= block.start && frame <= block.start + block.frames) return true;
    }
    return false;
  }
  if (item.kind == ItemKind::Actor) {
    const std::vector<WalkBlock> blocks = WalkBlocksOf(item, fps, gaits);
    const std::vector<Ride> rides = RidesOf(item);
    if (!rides.empty()) {
      // On foot before, between or after the rides: there from the first of it all to the last.
      // A last ride without an end counts from its beginning on: they may stand and wait for the seat before it.
      double begins = rides.front().from, ends = rides.back().until < 0 ? rides.back().from : rides.back().until;
      if (const Item* vehicle = ItemOf(shot, rides.front().vehicle); vehicle && vehicle->passing) {
        const std::vector<DriveBlock> drives = DriveBlocks(*vehicle, fps);
        if (!drives.empty()) begins = std::max(begins, static_cast<double>(drives.front().start));
      }
      if (!blocks.empty()) {
        begins = std::min(begins, static_cast<double>(blocks.front().start));
        ends = std::max(ends, static_cast<double>(blocks.back().start + blocks.back().frames));
      }
      return frame >= begins && (item.dies_at >= 0 || frame <= ends);
    }
    if (item.dies_at >= 0 && !blocks.empty()) return frame >= blocks.front().start;   // and lies where it fell
    for (const WalkBlock& block : blocks) {
      if (frame >= block.start && frame <= block.start + block.frames) return true;
    }
    return false;
  }
  return true;
}

}  // namespace gta6d
