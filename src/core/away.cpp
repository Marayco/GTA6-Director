#include "core/away.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

#include "core/film_io.h"
#include "core/ride.h"
#include "core/take_marks.h"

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

}  // namespace gta6d
