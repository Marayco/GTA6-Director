#pragma once

// Where the game put somebody elsewhere from one tick to the next, as it does at the cuts of a cutscene. There is no way
// between the two places: whoever is asked for in between is at the one or at the other. Such a step is told by standing
// alone: it is far faster than every step just before and just after it. Who is thrown by a car, falls or is carried along
// is as fast for some ticks on end, and one the game moves only every few ticks makes one step like the other.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace gta6d {

struct WayPoint {
  double seconds = 0;
  float place[3] = {};
  bool placed = true;   // false: it is not known where they were then
};

inline constexpr float kLeapAtLeast = 0.5f;        // metres
inline constexpr float kLeapFasterThan = 10.0f;    // m/s: nobody runs so fast
inline constexpr float kLeapTimes = 3.0f;          // as fast as each step beside it, at least
inline constexpr double kLeapBeside = 0.25;        // seconds before it and after it that are looked at
inline constexpr float kLeapAloneOver = 70.0f;     // m/s, with no step beside it to compare: no vehicle carries anybody so fast

// The place of a body is read in a tick, its pose as the game gives it out later in the same frame. Whoever the game puts
// elsewhere between the two has the new pose at the old place in one sample. The pose tells it: it changes more in the step
// up to that sample than in the step to the new place, and far more than in the step before. When it lasts longer than one
// of those, as where the game stands still for a moment, it has more of any movement: the other counts for as much more.
inline constexpr float kPoseLeapAtLeast = 4.0f;    // degrees a bone turns, on average
inline constexpr float kPoseLeapTimes = 3.0f;      // as much as in the step before it, at least
inline constexpr size_t kPoseLeapBones = 90;       // the first ones of the body itself are looked at
inline constexpr size_t kPoseLeapFewest = 8;       // with fewer that turned in both samples nothing is told

// The points a leap ends at, by their numbers. `way`: in the order of time. Two points further apart than `gap` seconds have
// no step between them.
std::vector<size_t> LeapsOf(const std::vector<WayPoint>& way, double gap);

// Whether a leap ends at the last of `samples` (each with its `seconds` and its `place`), and that is of this very moment: by what
// is known so far, for the recorder, which asks with each tick.
template <typename Samples>
bool LeaptNow(const Samples& samples, double now, double gap) {
  if (samples.size() < 2 || samples.back().seconds < now) return false;
  const auto& a = samples[samples.size() - 2].place;
  const auto& b = samples.back().place;
  if (!(std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]) > kLeapAtLeast)) return false;
  std::vector<WayPoint> way;
  for (size_t i = samples.size(); i-- > 0 && now - samples[i].seconds < 2 * kLeapBeside;) {
    way.push_back({samples[i].seconds, {samples[i].place[0], samples[i].place[1], samples[i].place[2]}});
  }
  if (way.size() < 2) return false;
  std::reverse(way.begin(), way.end());
  const std::vector<size_t> leaps = LeapsOf(way, gap);
  return !leaps.empty() && leaps.back() + 1 == way.size();
}

}  // namespace gta6d
