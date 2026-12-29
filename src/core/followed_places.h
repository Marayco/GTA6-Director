#pragma once

// Whose place among those a recording follows (plugin/record.h) goes to one that comes much nearer, once all are taken.
// Nothing here knows the game.

#include <cmath>
#include <cstddef>
#include <vector>

#include "core/story.h"

namespace gta6d {

struct HeldPlace {
  float away = 0;       // metres from the person
  bool stays = false;   // goes with the person, is taken by one who does, or the person ran into it
  bool came_near = false;   // a vehicle: it was within kCameNear once
  double had = 1e9;     // seconds it has had it for
  int story = kOfTheStreet;   // core/story.h
};
// The new one must be at less than this share of the other's distance, and this many metres nearer: or two that pass each
// other would change places again and again.
inline constexpr float kPlaceShare = 0.5f;
inline constexpr float kPlaceMetres = 20.0f;

// The farthest of `held` that does not stay, when one `away` metres off is that much nearer; -1 when none gives its place.
inline int PlaceGiven(const std::vector<HeldPlace>& held, float away) {
  int farthest = -1;
  for (size_t i = 0; i < held.size(); ++i) {
    if (held[i].stays) continue;
    if (farthest < 0 || held[i].away > held[static_cast<size_t>(farthest)].away) farthest = static_cast<int>(i);
  }
  if (farthest < 0) return -1;
  const float had = held[static_cast<size_t>(farthest)].away;
  return away < had * kPlaceShare && away + kPlaceMetres < had ? farthest : -1;
}

// The same of the vehicles, which are seen from much farther off: one that came this near at any time, metres, has its place before all
// that never did. Those give it to one that is this near now, and to the police, wherever these are. Among the near ones only one much
// nearer has it, or one of the police that is nearer. In a street with more far ones than there are places every near one had to wait
// until it was at half their distance.
inline constexpr float kCameNear = 100.0f;

inline int VehiclePlaceGiven(const std::vector<HeldPlace>& held, float away, bool police) {
  std::vector<HeldPlace> near_ones = held, far_ones = held;
  int near_one = -1, far_one = -1;   // the farthest of each that does not stay
  for (size_t i = 0; i < held.size(); ++i) {
    const bool was_near = held[i].came_near || held[i].away <= kCameNear;
    near_ones[i].stays = held[i].stays || !was_near;
    far_ones[i].stays = held[i].stays || was_near;
    int* farthest = was_near ? &near_one : &far_one;
    if (!held[i].stays && (*farthest < 0 || held[i].away > held[static_cast<size_t>(*farthest)].away)) *farthest = static_cast<int>(i);
  }
  if (far_one >= 0 && (police || (away <= kCameNear && away + kPlaceMetres < held[static_cast<size_t>(far_one)].away))) return far_one;
  if (police && near_one >= 0 && away < held[static_cast<size_t>(near_one)].away) return near_one;
  return PlaceGiven(away <= kCameNear ? near_ones : far_ones, away);
}

// In a dense crowd all are near, and none was that much nearer: with forty within 27 m somebody 3 m off was not followed. So
// one on foot this near gets the place of the farthest who is beyond kGivesBeyond and so many metres farther off than they are.
inline constexpr float kNearEnough = 12.0f, kGivesBeyond = 15.0f, kFartherBy = 5.0f;
// Each change is a hole in what somebody did: nobody gives a place they have had for less than kHasHadIt, and who gave theirs
// takes nobody's back for kGaveItWithin. `gave`: how long ago that was, seconds.
inline constexpr double kHasHadIt = 3.0, kGaveItWithin = 10.0;

inline int PlaceGivenToTheNear(const std::vector<HeldPlace>& held, float away, double gave = 1e9) {
  if (!(away <= kNearEnough) || gave < kGaveItWithin) return -1;
  int farthest = -1;
  for (size_t i = 0; i < held.size(); ++i) {
    if (held[i].stays || held[i].had < kHasHadIt || held[i].away <= kGivesBeyond || held[i].away < away + kFartherBy) continue;
    if (farthest < 0 || held[i].away > held[static_cast<size_t>(farthest)].away) farthest = static_cast<int>(i);
  }
  return farthest;
}

// Whose place somebody on foot `away` metres off has, by the rules above: first among the people of the street alone, so that one a
// mission placed gives theirs only when nobody of the street can. One of a mission themselves (`story`) has that of the farthest of the
// street who is farther off than they are.
inline int FootPlaceGiven(const std::vector<HeldPlace>& held, float away, double gave, int story) {
  const auto given = [&](const std::vector<HeldPlace>& of) {
    const int one = PlaceGiven(of, away);
    return one < 0 ? PlaceGivenToTheNear(of, away, gave) : one;
  };
  std::vector<HeldPlace> street = held;
  for (HeldPlace& one : street) one.stays = one.stays || one.story > kOfTheStreet;
  if (const int one = given(street); one >= 0) return one;
  int farthest = -1;
  for (size_t i = 0; story > kOfTheStreet && gave >= kGaveItWithin && i < street.size(); ++i) {
    if (street[i].stays || street[i].had < kHasHadIt || street[i].away <= away) continue;
    if (farthest < 0 || street[i].away > street[static_cast<size_t>(farthest)].away) farthest = static_cast<int>(i);
  }
  return farthest < 0 ? given(held) : farthest;
}

// Since when somebody there is no place for has been where they are. Followed later on, they are in the film as standing there from
// then on (core/stood_on.h): not from when they were noticed somewhere else.
inline constexpr float kHasNotLeft = 0.5f;   // metres
struct Waits {
  bool seen = false;
  double since = 0;
  float at[3] = {};   // where they were then

  void Seen(const float place[3], double now) {
    if (seen && std::hypot(place[0] - at[0], place[1] - at[1], place[2] - at[2]) <= kHasNotLeft) return;
    seen = true;
    since = now;
    for (int i = 0; i < 3; ++i) at[i] = place[i];
  }
};

}  // namespace gta6d
