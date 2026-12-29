#include "core/body_follow.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <numeric>

namespace gta6d {

namespace {

// Whether one at `distance` takes the place of one at `had`: those who come last (kFollowLast) are a class of their own.
bool TakesThePlace(float distance, float had) {
  const bool last = distance >= kFollowLast;
  if (last != (had >= kFollowLast)) return !last;
  const float from = last ? kFollowLast : 0.0f;
  return had - from > (distance - from) * kFollowNearer + kFollowMetres;
}

}  // namespace

std::vector<int> PlacesOfTheNearest(const std::vector<float>& distance, const std::vector<int>& has, int places, int at_once) {
  std::vector<int> out(distance.size(), -1);
  std::vector<int> holder(static_cast<size_t>(std::max(0, places)), -1);
  for (size_t i = 0; i < distance.size() && i < has.size(); ++i) {
    if (!(distance[i] >= 0) || has[i] < 0 || has[i] >= places || holder[static_cast<size_t>(has[i])] >= 0) continue;
    out[i] = has[i];
    holder[static_cast<size_t>(has[i])] = static_cast<int>(i);
  }
  if (at_once < 0 || at_once > places) at_once = std::max(0, places);
  int taken = static_cast<int>(std::count_if(holder.begin(), holder.end(), [](int one) { return one >= 0; }));
  const auto held_at = [&](size_t place) { return holder[place] < 0 ? -1.0f : distance[static_cast<size_t>(holder[place])]; };
  for (; taken > at_once; --taken) {
    size_t gives = 0;
    for (size_t k = 1; k < holder.size(); ++k) {
      if (held_at(k) > held_at(gives)) gives = k;
    }
    out[static_cast<size_t>(holder[gives])] = -1;
    holder[gives] = -1;
  }
  std::vector<size_t> order;
  for (size_t i = 0; i < distance.size(); ++i) {
    if (distance[i] >= 0 && out[i] < 0) order.push_back(i);
  }
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return distance[a] < distance[b]; });
  for (const size_t i : order) {
    int place = -1;
    float farthest = -1;
    for (size_t k = 0; k < holder.size(); ++k) {
      if (holder[k] < 0) {
        if (taken >= at_once) continue;
        place = static_cast<int>(k);
        break;
      }
      if (held_at(k) > farthest && TakesThePlace(distance[i], held_at(k))) {
        farthest = held_at(k);
        place = static_cast<int>(k);
      }
    }
    if (place < 0) break;   // those behind are farther still
    if (holder[static_cast<size_t>(place)] >= 0) out[static_cast<size_t>(holder[static_cast<size_t>(place)])] = -1;
    else ++taken;
    holder[static_cast<size_t>(place)] = static_cast<int>(i);
    out[i] = place;
  }
  return out;
}

int FollowedAtOnce(uint64_t bytes, uint64_t limit, int most) {
  if (limit == 0) return most;
  const double full = static_cast<double>(bytes) / static_cast<double>(limit);
  // `many` until this part of the room is taken, `few` from that part on.
  const auto fewer = [full](int many, int few, double until, double from) {
    const double left = std::clamp((from - full) / (from - until), 0.0, 1.0);
    return few + static_cast<int>(std::ceil((many - few) * left));
  };
  const int crowd = std::min(most, kFollowCrowd);
  if (full < kFollowCrowdUntil) return fewer(most, crowd, kFollowAllUntil, kFollowCrowdFrom);
  return fewer(crowd, std::min(crowd, kFollowAtLeast), kFollowCrowdUntil, 1.0);
}

RoomFor RoomIsFor(uint64_t bytes, uint64_t limit, RoomFor had) {
  if (limit == 0) return had;
  const double full = static_cast<double>(bytes) / static_cast<double>(limit);
  return std::max(had, full >= kFollowWithUntil ? RoomFor::Leads : full >= kFollowLeadsFrom ? RoomFor::WhoIsWith : RoomFor::Everybody);
}

double RoomLasts::Left(uint64_t bytes, uint64_t limit, RoomFor room) const {
  const double leads = leads_.ASecond(), with = leads + std::max(0.0, with_.ASecond()), whole = static_cast<double>(limit);
  if (leads <= 0 || bytes >= limit) return -1;
  const struct {
    RoomFor room;
    double until, a_second;
  } parts[] = {{RoomFor::Everybody, kFollowLeadsFrom * whole, all_.ASecond()},
               {RoomFor::WhoIsWith, kFollowWithUntil * whole, with},
               {RoomFor::Leads, whole, leads}};
  double taken = static_cast<double>(bytes), left = 0;
  for (const auto& part : parts) {
    if (part.room < room || part.until <= taken) continue;
    if (part.a_second < 0) return -1;
    left += (part.until - taken) / std::max(1.0, part.a_second);   // what is given up may be as much as what comes
    taken = part.until;
  }
  return left;
}

int LeftSaid::Of(double left) {
  if (left < 0) return said_;
  if (left > (said_ ? kTakenBack : kBefore)) return said_ = 0;
  const int tens = std::max(1, static_cast<int>(std::ceil(left / kStep))) * kStep;
  if (!said_ || tens < said_ || tens > said_ + kStep) said_ = tens;
  return said_;
}

std::string HowLongTheyMoved(double others_until, double leads_until) {
  if (others_until < 0 && leads_until < 0) return {};
  const auto first = [](double seconds) {
    char text[48];
    std::snprintf(text, sizeof text, "for the first %.0f seconds", seconds);
    return std::string(text);
  };
  constexpr const char* kNoMore = ": there is no room for more. After that ";
  if (others_until < 0) return "The movement of the bodies was taken " + first(leads_until) + kNoMore + "everyone is walked again.";
  const std::string others = "The movement of the people around was taken " + first(others_until);
  if (leads_until < 0) return others + kNoMore + "they are walked again. Your own was taken to the end.";
  return others + ", your own " + first(leads_until) + kNoMore + "everyone is walked again.";
}

size_t TracksAtMost(uint64_t bytes, uint64_t limit) {
  if (limit == 0) return kTracksWithRoom;
  const double full = static_cast<double>(bytes) / static_cast<double>(limit);
  const double left = std::clamp((kFollowCrowdUntil - full) / (kFollowCrowdUntil - kTracksWithRoomUntil), 0.0, 1.0);
  return kTracksWithoutRoom + static_cast<size_t>(std::ceil(static_cast<double>(kTracksWithRoom - kTracksWithoutRoom) * left));
}

uint64_t TakenByTheCrowd(std::vector<size_t> tracks) {
  if (tracks.size() > kTracksWithoutRoom) {
    std::nth_element(tracks.begin(), tracks.begin() + kTracksWithoutRoom, tracks.end(), std::greater<size_t>());
    tracks.resize(kTracksWithoutRoom);
  }
  return std::accumulate(tracks.begin(), tracks.end(), uint64_t{0});
}

int TrackToGiveUp(const std::vector<TrackWorth>& tracks) {
  int least = -1;
  const auto sooner = [](const TrackWorth& a, const TrackWorth& b) { return a.rides != b.rides ? b.rides : a.samples < b.samples; };
  for (size_t i = 0; i < tracks.size(); ++i) {
    if (tracks[i].cast || !tracks[i].free) continue;
    if (least < 0 || sooner(tracks[i], tracks[static_cast<size_t>(least)])) least = static_cast<int>(i);
  }
  return least;
}

std::vector<size_t> TracksToKeep(const std::vector<TrackWorth>& tracks, size_t most) {
  std::vector<size_t> order;
  for (size_t i = 0; i < tracks.size(); ++i) {
    if (tracks[i].samples > 0) order.push_back(i);
  }
  if (order.size() > most) {
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
      const bool film = tracks[a].in_film >= 0;
      if (film != (tracks[b].in_film >= 0)) return film;
      if (film) return tracks[a].in_film < tracks[b].in_film;
      if (tracks[a].cast != tracks[b].cast) return tracks[a].cast;
      return tracks[a].samples > tracks[b].samples;
    });
    order.resize(most);
    std::sort(order.begin(), order.end());
  }
  return order;
}

}  // namespace gta6d
