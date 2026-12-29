#include "core/away.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

#include "core/film_io.h"
#include "core/ride.h"
#include "core/take_marks.h"
#include "core/vehicle_there.h"

namespace gta6d {
namespace {

// Nobody saw them again in the whole film.
bool ForGood(const Away& gone) { return gone.until >= kMostFilmFrames; }

}  // namespace

void NobodySaw(Item* actor, int from, int until) {
  if (until <= from) return;
  const int seen = from;
  for (const Ride& ride : RidesOf(*actor)) {
    if (ride.from > seen) continue;
    if (ride.until < 0 || ride.until >= until) return;
    from = std::max(from, ride.until);
  }
  Away gone;
  gone.from = from;
  gone.until = until;
  for (const Ride& ride : RidesOf(*actor)) {
    gone.after_ride = gone.after_ride || (ride.until >= 0 && ride.until == from);
    gone.before_ride = gone.before_ride || ride.from == until;
  }
  actor->away.push_back(gone);
}

bool FoundOnTheSeat(const Item& actor, const Ride& ride) {
  return std::any_of(actor.away.begin(), actor.away.end(),
                     [&](const Away& gone) { return gone.before_ride && gone.from < gone.until && gone.until == ride.from; });
}

bool LostOnTheSeat(const Item& actor, const Ride& ride) {
  return std::any_of(actor.away.begin(), actor.away.end(), [&](const Away& gone) {
    return gone.after_ride && gone.from < gone.until && ride.until >= 0 && gone.from == ride.until;
  });
}

// The two ends may pass each other when one goes with a take and the other stays: nobody is gone then, and moved back they are.
void ShiftAway(Item* actor, int by) {
  for (Away& gone : actor->away) {
    if (!gone.after_ride) gone.from += by;
    if (!gone.before_ride && !ForGood(gone)) gone.until += by;
  }
}

void CarryAway(Item* actor, const std::vector<Walk>& now, int fps) {
  if (actor->away.empty()) return;
  std::vector<int> ends;
  for (const Away& gone : actor->away) {
    ends.push_back(gone.from);
    ends.push_back(gone.until);
  }
  ends = CarryFrames(ends, actor->walks, now, fps);
  for (size_t i = 0; i < actor->away.size(); ++i) {
    Away& gone = actor->away[i];
    const int from = ends[2 * i], until = ends[2 * i + 1];
    // Without its take an end stays where it was.
    if (from != kFrameGone && !gone.after_ride) gone.from = from;
    if (until != kFrameGone && !gone.before_ride && !ForGood(gone)) gone.until = until;
  }
}

void TrimAway(Item* actor, int first, int end) {
  std::vector<Away> kept;
  for (Away gone : actor->away) {
    if (gone.until <= first || gone.from >= end) continue;
    gone.after_ride = gone.after_ride && gone.from > first;
    gone.before_ride = gone.before_ride && gone.until < end;
    gone.from = std::max(gone.from, first) - first;
    gone.until = gone.until >= end ? kMostFilmFrames : gone.until - first;
    kept.push_back(gone);
  }
  actor->away = std::move(kept);
}

void AwayWithoutRides(Item* actor, const std::vector<Ride>& were) {
  for (Away& gone : actor->away) {
    const Away was = gone;
    for (const Ride& ride : were) {
      if (was.from >= was.until) break;
      if (was.after_ride && ride.until == was.from) gone.from = ride.from;
      if (was.before_ride && ride.from == was.until) gone.until = ride.until < 0 ? kMostFilmFrames : ride.until;
    }
    gone.after_ride = gone.before_ride = false;
  }
}

void AwayToFrameRate(Item* actor, int from_fps, int to_fps) {
  const auto to = [&](int frame) { return static_cast<int>(std::lround(static_cast<double>(frame) * to_fps / from_fps)); };
  for (Away& gone : actor->away) {
    gone.from = to(gone.from);
    if (!ForGood(gone)) gone.until = to(gone.until);
  }
}

std::vector<Away> AwayOf(const std::vector<Item>& items, const Item& vehicle) {
  if (vehicle.kind != ItemKind::Vehicle || vehicle.away.empty()) return {};
  std::vector<Away> away = vehicle.away;
  const auto recorded = std::find_if(vehicle.drives.begin(), vehicle.drives.end(), [](const Drive& drive) { return !drive.take.empty(); });
  const auto driven_in = [&](const Away& gone) {
    // The recorded drive ends a tick before the game had it no more, and one that is drawn right behind it begins there.
    const int since = recorded == vehicle.drives.end() ? gone.from : std::min(gone.from, recorded->start);
    const auto drawn_in = [&](const Drive& drive) { return drive.take.empty() && drive.start >= since && drive.start < gone.until; };
    return std::any_of(vehicle.drives.begin(), vehicle.drives.end(), drawn_in);
  };
  away.erase(std::remove_if(away.begin(), away.end(), driven_in), away.end());
  for (const Item& actor : items) {
    if (actor.kind != ItemKind::Actor || actor.passing || actor.rides == 0) continue;
    for (Ride ride : RidesOf(actor)) {
      if (ride.vehicle != vehicle.id || away.empty()) continue;
      // They come with it. Not whoever is seated from the second frame on (RidesOf has them in it from the first): it is there for them.
      if (actor.rides_from <= 0 && ride.from <= 0 && away.front().from <= 0) ride.from = away.front().until;
      ThereWithThePerson(&away, ride);
    }
  }
  return away;
}

bool IsAway(const std::vector<Away>& away, double frame) {
  return std::any_of(away.begin(), away.end(), [&](const Away& gone) { return frame >= gone.from && frame < gone.until; });
}

bool NotThere(const std::vector<Item>& items, const Item& vehicle, double frame) {
  return IsAway(vehicle.away, frame) && IsAway(AwayOf(items, vehicle), frame);
}

std::vector<Away> AwayWithDrives(std::vector<Away> away, const std::vector<Drive>& was, const std::vector<Drive>& now) {
  const auto recorded = [](const Drive& drive) { return !drive.take.empty(); };
  const auto had = std::find_if(was.begin(), was.end(), recorded), has = std::find_if(now.begin(), now.end(), recorded);
  if (had == was.end()) return away;
  if (has == now.end()) return {};
  for (Away& gone : away) {
    if (gone.from > 0) gone.from += has->start - had->start;   // what begins with the film does so however late the drive is
    if (!ForGood(gone)) gone.until += has->start - had->start;
  }
  return away;
}

}  // namespace gta6d
