#include "core/body_follow.h"

#include <algorithm>
#include <cstddef>

namespace gta6d {

std::vector<int> PlacesOfTheNearest(const std::vector<float>& distance, const std::vector<int>& has, int places) {
  std::vector<int> out(distance.size(), -1);
  std::vector<int> holder(static_cast<size_t>(std::max(0, places)), -1);
  for (size_t i = 0; i < distance.size() && i < has.size(); ++i) {
    if (!(distance[i] >= 0) || has[i] < 0 || has[i] >= places || holder[static_cast<size_t>(has[i])] >= 0) continue;
    out[i] = has[i];
    holder[static_cast<size_t>(has[i])] = static_cast<int>(i);
  }
  std::vector<size_t> order;
  for (size_t i = 0; i < distance.size(); ++i) {
    if (distance[i] >= 0 && out[i] < 0) order.push_back(i);
  }
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return distance[a] < distance[b]; });
  for (const size_t i : order) {
    int place = -1;
    float farthest = distance[i] * kFollowNearer + kFollowMetres;
    for (size_t k = 0; k < holder.size(); ++k) {
      if (holder[k] < 0) {
        place = static_cast<int>(k);
        break;
      }
      if (distance[static_cast<size_t>(holder[k])] > farthest) {
        farthest = distance[static_cast<size_t>(holder[k])];
        place = static_cast<int>(k);
      }
    }
    if (place < 0) break;   // those behind are farther still
    if (holder[static_cast<size_t>(place)] >= 0) out[static_cast<size_t>(holder[static_cast<size_t>(place)])] = -1;
    holder[static_cast<size_t>(place)] = static_cast<int>(i);
    out[i] = place;
  }
  return out;
}

int TrackToGiveUp(const std::vector<TrackWorth>& tracks) {
  int least = -1;
  for (size_t i = 0; i < tracks.size(); ++i) {
    if (tracks[i].cast || !tracks[i].free) continue;
    if (least < 0 || tracks[i].samples < tracks[static_cast<size_t>(least)].samples) least = static_cast<int>(i);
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
      if (tracks[a].cast != tracks[b].cast) return tracks[a].cast;
      return tracks[a].samples > tracks[b].samples;
    });
    order.resize(most);
    std::sort(order.begin(), order.end());
  }
  return order;
}

}  // namespace gta6d
