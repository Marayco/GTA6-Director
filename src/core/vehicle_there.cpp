#include "core/vehicle_there.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "core/drive_plan.h"
#include "core/film_io.h"
#include "core/recorded_scene.h"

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
  double from = OnItsWay(samples) ? first : there.came ? seen : 0;
  if (const double since = NewSince(wipes, seen); since > 0) from = std::max(from, seen - since <= kCameWithTheTry ? seen : since);
  if (from >= kThereFromTheStart) out.push_back({0, frame(from)});
  double until = there.gone >= 0 && seconds - there.gone >= kGoneForAtLeast ? std::max(there.gone, last) : -1;
  for (const Wipe& one : wipes) {
    if (until < 0 && one.restart() && last <= one.until + kWipedWithin) until = std::max(one.until, last);
  }
  if (until >= 0) out.push_back({frame(until), kMostFilmFrames});
  return out;
}

void ThereWithThePerson(Item* vehicle, const Ride& ride) {
  std::vector<Away>& away = vehicle->away;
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

}  // namespace gta6d
