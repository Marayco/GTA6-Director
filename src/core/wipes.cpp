#include "core/wipes.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "core/leads.h"
#include "core/recorded_scene.h"

namespace gta6d {
namespace {

float Apart(const WalkPoint& a, const WalkPoint& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// How far the way was set back around the wipe; below 0: it was not.
float SetBack(std::vector<BodySample> way, const Wipe& wipe) {
  std::stable_sort(way.begin(), way.end(), [](const BodySample& a, const BodySample& b) { return a.seconds < b.seconds; });
  float back = -1;
  for (size_t i = 1; i < way.size(); ++i) {
    const BodySample &was = way[i - 1], &now = way[i];
    if (now.seconds < wipe.from - kSetBackWithin) continue;
    if (was.seconds > wipe.until + kSetBackWithin) break;
    const float step = Apart(was.place, now.place);
    if (step <= std::max(static_cast<double>(kSetBackAtLeast), kNoneSoFast * (now.seconds - was.seconds)) || step <= back) continue;
    const auto here_before = [&](const BodySample& one) { return Apart(one.place, now.place) <= kSetBackTo; };
    if (std::any_of(way.begin(), way.begin() + static_cast<std::ptrdiff_t>(i), here_before)) back = step;
  }
  return back;
}

}  // namespace

std::vector<Wipe> WipesOf(const std::vector<OtherTrack>& tracks, const std::vector<BodySample>& way, double seconds) {
  struct Seen {
    double from, until;
  };
  std::vector<Seen> people;
  for (const OtherTrack& track : tracks) {
    if (!track.vehicle && !track.animal && !track.samples.empty()) people.push_back({track.samples.front().body.seconds, track.samples.back().body.seconds});
  }
  std::stable_sort(people.begin(), people.end(), [](const Seen& a, const Seen& b) { return a.until < b.until; });
  // Up to where anything was seen: with the game at rest in its menu before the end, everybody is seen last at once. Not the person
  // alone: they may play the other lead in the next try.
  double seen = 0;
  for (const BodySample& sample : way) seen = std::max(seen, sample.seconds);
  for (const OtherTrack& track : tracks) seen = track.samples.empty() ? seen : std::max(seen, track.samples.back().body.seconds);
  const double ends = std::min(seconds, seen);
  std::vector<Wipe> all;
  for (size_t i = 0; i < people.size(); ++i) {
    Wipe one;
    one.from = people[i].until;
    for (size_t j = i; j < people.size() && people[j].until <= one.from + kWipedWithin; ++j) {
      one.until = people[j].until;
      ++one.ended;
    }
    if (one.ended < kLeastWiped || one.until > ends - kGoesOnAfterIt) continue;
    // Whoever was not yet there, or was gone by then, is none of them.
    one.of = static_cast<int>(std::count_if(people.begin(), people.end(), [&](const Seen& other) { return other.from <= one.until && other.until >= one.from; }));
    if (one.ended * 2 < one.of) continue;
    // Of those that lie in each other the one with the most.
    if (!all.empty() && one.from <= all.back().until) {
      if (one.ended <= all.back().ended) continue;
      all.pop_back();
    }
    all.push_back(one);
  }
  for (Wipe& one : all) {
    one.back = SetBack(way, one);
    for (const OtherTrack& track : tracks) {   // the person may have played the other lead then
      if (track.vehicle || !track.with || !IsLeadModel(ModelKey(track.kit))) continue;
      std::vector<BodySample> theirs;
      for (const OtherSample& sample : track.samples) theirs.push_back(sample.body);
      one.back = std::max(one.back, SetBack(std::move(theirs), one));
    }
  }
  return all;
}

double ClearedAt(const std::vector<Wipe>& wipes, double last) {
  for (const Wipe& one : wipes) {
    if (last > one.until + kWipedWithin) continue;
    if (last >= one.from - kWipedWithin) return last;
    if (one.restart()) return one.until;
  }
  return -1;
}

double LayUntil(const OtherTrack& dead, const std::vector<Wipe>& wipes, double seconds) {
  if (dead.samples.empty()) return -1;
  const double last = dead.samples.back().body.seconds, cleared = ClearedAt(wipes, last);
  if (!dead.taken || last > seconds - kGoesOnAfterIt) return cleared;
  return last;
}

double NewSince(const std::vector<Wipe>& wipes, double first) {
  double since = 0;
  for (const Wipe& one : wipes) {
    if (one.restart() && first > one.from) since = std::min(first, one.until);
  }
  return since;
}

}  // namespace gta6d
