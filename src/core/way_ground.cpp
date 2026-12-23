#include "core/way_ground.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {

constexpr size_t kMostProfiles = 4096;   // more than a film has carries: a plan asks for all of its own in turn
constexpr double kFine = 1.0 / 64;      // of a performance: how finely its way is followed for the next look
constexpr double kSame = 1e-6;
constexpr int kAskAgain = 60;           // rounds of Read between two looks for ground that was not there
constexpr int kMisses = 5;              // looks for the ground along the way before it is taken for a drop
constexpr size_t kMostLooks = 4000;

bool SameStart(const Carried& a, const Carried& b) {
  if (a.one != b.one || (a.into_until < a.into) != (b.into_until < b.into) || std::fabs(a.into - b.into) > 1e-4 ||
      std::fabs(std::remainder(a.heading - b.heading, 6.28318531f)) > 1e-3f) return false;
  for (size_t i = 0; i < 3; ++i) {
    if (std::fabs(a.place[i] - b.place[i]) > 0.002f) return false;
  }
  return true;
}

void PlaceAt(const Carried& carry, double into, float place[3]) {
  for (size_t i = 0; i < 3; ++i) place[i] = carry.place[i];
  float heading = carry.heading;
  CarryBy(GoneSince(carry, into), place, &heading);
}

}  // namespace

WayGrounds::Profile* WayGrounds::Find(const Carried& carry) {
  for (auto it = profiles_.begin(); it != profiles_.end(); ++it) {
    if (!SameStart(it->carry, carry)) continue;
    if (it != profiles_.begin()) profiles_.splice(profiles_.begin(), profiles_, it);
    return &profiles_.front();
  }
  Profile fresh;
  fresh.carry = carry;
  fresh.wanted = carry.into;
  profiles_.push_front(std::move(fresh));
  while (profiles_.size() > kMostProfiles) profiles_.pop_back();
  return &profiles_.front();
}

bool WayGrounds::At(const Carried& carry, double into, float* height) {
  if (!carry.one || carry.one->way.empty()) return false;
  std::lock_guard<std::mutex> lock(mutex_);
  Profile& profile = *Find(carry);
  // A reversed clip goes back along its way: how far it has got is counted from its start all the same.
  const double gone = std::fabs(into - carry.into);
  profile.carry.into_until = carry.into_until;
  profile.wanted = std::max(profile.wanted, carry.into + gone);
  if (profile.off || profile.into.empty()) return false;
  const auto next = std::lower_bound(profile.into.begin(), profile.into.end(), gone - kSame);
  if (next == profile.into.end()) {
    *height = profile.heights.back();
    return true;
  }
  const size_t i = static_cast<size_t>(next - profile.into.begin());
  if (i == 0) {
    *height = profile.heights.front();
    return true;
  }
  const double length = profile.into[i] - profile.into[i - 1];
  const float t = length > 0 ? static_cast<float>(std::clamp((gone - profile.into[i - 1]) / length, 0.0, 1.0)) : 1.0f;
  *height = profile.heights[i - 1] + (profile.heights[i] - profile.heights[i - 1]) * t;
  return true;
}

int WayGrounds::Read(int casts, const std::function<bool(const float place[3], float* height)>& ground) {
  std::lock_guard<std::mutex> lock(mutex_);
  int made = 0;
  for (Profile& profile : profiles_) {
    if (made >= casts) break;
    if (profile.waits > 0) {
      --profile.waits;
      continue;
    }
    if (profile.off && profile.misses >= kMisses) continue;
    const double end = profile.wanted - profile.carry.into;
    const double way = profile.carry.into_until < profile.carry.into ? -1.0 : 1.0;
    float place[3] = {};
    if (profile.into.empty()) {
      PlaceAt(profile.carry, profile.carry.into, place);
      float height = 0;
      ++made;
      if (!ground(place, &height)) {
        profile.waits = kAskAgain;
        continue;
      }
      if (std::fabs(height - place[1]) >= kOffTheGround) {
        // Looked at again a few times: a part of the map comes in coarse at first.
        profile.off = true;
        ++profile.misses;
        profile.waits = kAskAgain;
        continue;
      }
      profile.off = false;
      profile.misses = 0;
      profile.into.push_back(0);
      profile.heights.push_back(height);
      profile.seen[0] = place[0];
      profile.seen[1] = place[2];
      ++serial_;
    }
    const size_t before = profile.into.size();
    while (made < casts && profile.into.back() < end - kSame && profile.into.size() < kMostLooks) {
      double at = profile.into.back();
      do {
        at = std::min(end, at + kFine);
        PlaceAt(profile.carry, profile.carry.into + at * way, place);
      } while (at < end - kSame && std::hypot(place[0] - profile.seen[0], place[2] - profile.seen[1]) < kWayGroundStep);
      place[1] = profile.heights.back();
      float height = place[1];
      ++made;
      if (!ground(place, &height)) {
        // Not there yet, or a drop: meanwhile (and in the end) it goes on as high as it was.
        if (++profile.misses < kMisses) {
          profile.waits = kAskAgain;
          break;
        }
        height = place[1];
      } else {
        profile.misses = 0;
      }
      profile.into.push_back(at);
      profile.heights.push_back(height);
      profile.seen[0] = place[0];
      profile.seen[1] = place[2];
    }
    if (profile.into.size() != before) ++serial_;
  }
  return made;
}

uint64_t WayGrounds::serial() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return serial_;
}

}  // namespace gta6d
