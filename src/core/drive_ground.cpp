#include "core/drive_ground.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gta6d {
namespace {

// Along the ground: a road is far under a camera that looks down on it, and as much there.
float Nearest(const std::array<float, 3>& probe, const DriveGround::Around& around) {
  float nearest = std::numeric_limits<float>::max();
  for (const std::array<float, 3>& at : around) nearest = std::min(nearest, std::hypot(probe[0] - at[0], probe[1] - at[2]));
  return nearest;
}

}  // namespace

std::unique_ptr<ProfileReader> DriveGround::Next(const std::vector<ProfileWant>& paths, const Around& around, uint64_t now_ms, bool again) const {
  for (const ProfileWant& want : paths) {
    if (!paths_.count(want.key)) return std::make_unique<ProfileReader>(want);
  }
  if (!again) return nullptr;
  for (const ProfileWant& want : paths) {
    const Path& path = paths_.at(want.key);
    if (now_ms < path.again_at || path.heights.size() != want.probes.size()) continue;
    std::vector<size_t> look;
    for (size_t i = 0; i < want.probes.size(); ++i) {
      if (std::isnan(path.heights[i]) && path.looks[i] < kLooks && Nearest(want.probes[i], around) <= kNear) look.push_back(i);
    }
    if (!look.empty()) return std::make_unique<ProfileReader>(want, path.heights, std::move(look));
  }
  return nullptr;
}

bool DriveGround::Read(const ProfileReader& reader, const Around& around, bool loaded, uint64_t now_ms, GroundProfile* profile) {
  Path& path = paths_[reader.key()];
  const std::vector<float>& heights = reader.heights();
  const std::vector<std::array<float, 3>>& probes = reader.want().probes;
  path.heights.resize(heights.size(), std::numeric_limits<float>::quiet_NaN());
  path.looks.resize(heights.size(), 0);
  bool found = false;
  for (size_t i = 0; i < heights.size(); ++i) {
    if (!std::isnan(heights[i])) found = found || std::isnan(path.heights[i]);
  }
  for (const size_t i : reader.looked()) {
    if (std::isnan(heights[i]) && loaded && Nearest(probes[i], around) <= kThere) ++path.looks[i];
  }
  path.heights = heights;
  path.again_at = now_ms + kAskAgainMs;
  if (found) *profile = reader.Profile();
  return found;
}

void DriveGround::Keep(const std::set<ProfileKey>& used) {
  for (auto it = paths_.begin(); it != paths_.end();) it = used.count(it->first) ? std::next(it) : paths_.erase(it);
}

}  // namespace gta6d
