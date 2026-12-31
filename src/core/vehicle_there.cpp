#include "core/vehicle_there.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <string>

#include "core/drive_plan.h"
#include "core/film_io.h"
#include "core/recorded_scene.h"
#include "core/ride.h"

namespace gta6d {
namespace {

bool OnItsWay(const std::vector<BodySample>& samples) {
  for (size_t i = 1; i < samples.size() && samples[i].seconds - samples[i - 1].seconds <= kOtherMostGap; ++i) {
    const double since = samples[i].seconds - samples.front().seconds;
    if (since < kOnItsWayFor) continue;
    const WalkPoint &a = samples.front().place, &b = samples[i].place;
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) >= kOnItsWay * since;
  }
  return false;
}

}  // namespace

VehicleThere Since(VehicleThere there, double first) {
  if (there.seen >= 0) there.seen = std::max(0.0, there.seen - first);
  if (there.gone >= 0) there.gone = std::max(0.0, there.gone - first);
  return there;
}

std::vector<Away> WhenItWasNot(const VehicleThere& there, const std::vector<BodySample>& samples, const std::vector<Wipe>& wipes, double seconds,
                               int fps) {
  std::vector<Away> out;
  if (samples.empty()) return out;
  const auto frame = [&](double second) { return static_cast<int>(std::lround(second * fps)); };
  const double first = samples.front().seconds, last = samples.back().seconds;
  const double seen = there.seen < 0 ? first : std::min(first, there.seen);
  const double from = std::max(OnItsWay(samples) ? first : there.came ? seen : 0, NewSince(wipes, seen));
  if (from >= kThereFromTheStart) out.push_back({0, frame(from)});
  double until = there.gone >= 0 && seconds - there.gone >= kGoneForAtLeast ? std::max(there.gone, last) : -1;
  for (const Wipe& one : wipes) {
    if (until < 0 && one.restart() && last <= one.until + kWipedWithin) until = std::max(one.until, last);
  }
  if (until >= 0) out.push_back({frame(until), kMostFilmFrames});
  return out;
}

void ThereWithThePerson(std::vector<Away>* vehicle, const Ride& ride) {
  std::vector<Away>& away = *vehicle;
  for (Away& gone : away) {
    if (gone.from <= ride.from) gone.until = std::min(gone.until, ride.from);
    else gone.from = std::max(gone.from, ride.until);
  }
  away.erase(std::remove_if(away.begin(), away.end(), [](const Away& gone) { return gone.from >= gone.until; }), away.end());
}

void MendTwins(Shot* shot, int fps) {
  const auto one_drive = [](const Item& item) {
    return item.kind == ItemKind::Vehicle && !item.passing && item.away.empty() && !item.parts.empty() && item.drives.size() == 1 &&
           !item.drives.front().take.empty() && !item.drives.front().name.empty();
  };
  const auto twins = [](const Item& a, const Item& b) {
    return a.kit == b.kit && a.parts == b.parts && a.drives.front().name == b.drives.front().name;
  };
  struct One {
    Item* item;
    int from, until;
  };
  for (size_t i = 0; i < shot->items.size(); ++i) {
    if (!one_drive(shot->items[i])) continue;
    std::vector<One> all;
    for (size_t j = 0; j < shot->items.size(); ++j) {
      Item& item = shot->items[j];
      if (!one_drive(item) || !twins(shot->items[i], item)) continue;
      const DriveBlock block = DriveTimes(item, fps).front();
      all.push_back({&item, block.start, block.start + block.frames});
    }
    std::stable_sort(all.begin(), all.end(), [](const One& a, const One& b) { return a.from < b.from; });
    const auto at_once = [](const One& a, const One& b) { return b.from < a.until; };
    if (all.size() < 2 || std::adjacent_find(all.begin(), all.end(), at_once) != all.end()) continue;
    for (size_t n = 0; n < all.size(); ++n) {   // it has these now, and is looked at no more
      if (n > 0 && all[n].from > 0) all[n].item->away.push_back({0, all[n].from});
      if (n + 1 < all.size()) all[n].item->away.push_back({all[n + 1].from, kMostFilmFrames});
    }
  }
}

namespace {

constexpr double kInOnePlace = 0.35;       // metres
constexpr double kOneFor = 1.0;            // seconds they go as one, at least
constexpr int kSliver = 3;                 // frames: a ride that short is the rest of one that ended with the vehicle's own drive
constexpr double kApartFor = 0.35;         // ... and are apart meanwhile, at most: at a cut one is moved a tick before the other

// "bus2" of "Vehicles/Vans & Buses/bus2_dmg/Bus (Damaged)": the make, without how damaged it is.
std::string MakeOf(const std::string& kit) {
  size_t from = 0;
  for (int i = 0; i < 2; ++i) {
    const size_t next = kit.find('/', from);
    if (next == std::string::npos) return {};
    from = next + 1;
  }
  const std::string model = kit.substr(from, kit.find('/', from) - from);
  return model.substr(0, model.find('_'));
}

// Where its take has a vehicle at a second of the film. False before and after it, and while it is not in the scene.
bool PlaceThen(const Item& item, double second, int fps, double place[3]) {
  for (const Away& gone : item.away) {
    if (second * fps >= gone.from && second * fps < gone.until) return false;
  }
  for (const Drive& drive : item.drives) {
    const double at = second - static_cast<double>(drive.start) / fps;
    if (drive.take.size() < 2 || at < drive.take.front().seconds || at > drive.take.back().seconds) continue;
    const auto after = std::upper_bound(drive.take.begin(), drive.take.end(), at, [](double t, const BodyKey& key) { return t < key.seconds; });
    const BodyKey &a = *std::prev(after), &b = after == drive.take.end() ? *std::prev(after) : *after;
    const double wide = static_cast<double>(b.seconds) - a.seconds, f = wide > 0 ? (at - a.seconds) / wide : 0;
    for (int i = 0; i < 3; ++i) place[i] = a.place[i] + (static_cast<double>(b.place[i]) - a.place[i]) * f;
    return true;
  }
  return false;
}

// Who rides in `gone` between these frames rides in `kept`.
void RideInTheOther(Item* actor, int gone, int kept, int from, int until) {
  std::vector<Ride> rides;
  for (const Ride& ride : RidesOf(*actor)) {
    const int ends = ride.until < 0 ? kMostFilmFrames : ride.until;
    if (ride.vehicle != gone || ends <= from + kSliver || ride.from >= until - kSliver) {
      rides.push_back(ride);
      continue;
    }
    if (ride.from < from - kSliver) rides.push_back({gone, ride.seat, ride.from, from});
    rides.push_back({kept, ride.seat, ride.from < from - kSliver ? from : ride.from, ends <= until + kSliver ? ride.until : until});
    if (ends > until + kSliver) rides.push_back({gone, ride.seat, until, ride.until});
  }
  std::vector<Ride> all;
  for (const Ride& ride : rides) {   // one that went over to the other and back only sat there
    if (!all.empty() && all.back().vehicle == ride.vehicle && all.back().seat == ride.seat && all.back().until >= 0 && ride.from - all.back().until <= 2) {
      all.back().until = ride.until;
    } else {
      all.push_back(ride);
    }
  }
  if (all.empty()) return;
  actor->rides = all.front().vehicle;
  actor->seat = all.front().seat;
  actor->rides_from = all.front().from;
  actor->rides_until = all.front().until;
  actor->later_rides.assign(all.begin() + 1, all.end());
}

}  // namespace

bool MendDoubles(Shot* shot, int fps) {
  bool any = false;
  const double seconds = static_cast<double>(shot->length) / std::max(1, fps);
  for (size_t i = 0; i < shot->items.size(); ++i) {
    for (size_t j = i + 1; j < shot->items.size(); ++j) {
      Item &a = shot->items[i], &b = shot->items[j];
      if (a.kind != ItemKind::Vehicle || b.kind != ItemKind::Vehicle || a.drives.empty() || b.drives.empty()) continue;
      if (a.kit == b.kit || MakeOf(a.kit).empty() || MakeOf(a.kit) != MakeOf(b.kit) || a.drives.front().name != b.drives.front().name) continue;
      std::vector<Away> one;
      double from = -1, last = -1;
      const auto close = [&] {
        if (from >= 0 && last - from >= kOneFor) one.push_back({static_cast<int>(std::floor(from * fps)), static_cast<int>(std::ceil(last * fps)) + 1});
        from = last = -1;
      };
      for (double at = 0; at <= seconds; at += 1.0 / fps) {
        double pa[3], pb[3];
        const bool together = PlaceThen(a, at, fps, pa) && PlaceThen(b, at, fps, pb) &&
                              std::hypot(pa[0] - pb[0], pa[1] - pb[1], pa[2] - pb[2]) < kInOnePlace;
        if (together) {
          if (from < 0) from = at;
          last = at;
        } else if (from >= 0 && at - last > kApartFor) {
          close();
        }
      }
      close();
      if (one.empty()) continue;
      Item &gone = a.passing && !b.passing ? a : b, &kept = &gone == &a ? b : a;
      for (const Away& stretch : one) {
        gone.away.push_back(stretch);
        for (Item& actor : shot->items) {
          if (actor.kind == ItemKind::Actor) RideInTheOther(&actor, gone.id, kept.id, stretch.from, stretch.until);
        }
      }
      std::sort(gone.away.begin(), gone.away.end(), [](const Away& x, const Away& y) { return x.from < y.from; });
      any = true;
    }
  }
  return any;
}

}  // namespace gta6d
