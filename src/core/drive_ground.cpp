#include "core/drive_ground.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gta6d {
namespace {

constexpr float kUnderABridge = 3.5f;   // metres: a road this far under the path may have a bridge over it, less is a step in the ground
constexpr size_t kNextTo = 3;           // places: a joint in a bridge ends nothing

// Along the ground: a road is far under a camera that looks down on it, and as much there.
float Nearest(const std::array<float, 3>& probe, const DriveGround::Around& around) {
  float nearest = std::numeric_limits<float>::max();
  for (const std::array<float, 3>& at : around) nearest = std::min(nearest, std::hypot(probe[0] - at[0], probe[1] - at[2]));
  return nearest;
}

// But the game gives things their bodies around the camera only: seen from high over it, a road may have none.
bool Beside(const std::array<float, 3>& probe, const DriveGround::Around& around) {
  return std::any_of(around.begin(), around.end(), [&](const std::array<float, 3>& at) {
    return std::hypot(probe[0] - at[0], probe[1] - at[2], probe[2] - at[1]) <= DriveGround::kThere;
  });
}

// Too far under the path to be what the path was drawn on, unless it leads through a valley.
bool FarUnder(const ProfileWant& want, size_t i, float height) { return height < want.probes[i][2] - want.over; }

// Whether what is met far under the path at `i` is only what there is so far: nothing leads down to it, and the ground next to it, as
// it was `taken`, is not nearly as deep. The road under a bridge that is to come, and not a step in a valley. Where the camera comes to
// the path in its middle nothing is known of how the ground gets there: that is taken, a dip in a road is no less likely.
bool NothingLeadsThere(size_t i, const ProfileReader& reader, const std::vector<float>& taken, const std::vector<uint8_t>& left_out) {
  const ProfileWant& want = reader.want();
  if (reader.joined()[i] || !FarUnder(want, i, reader.heights()[i])) return false;
  if (i > 0 && left_out[i - 1]) return true;   // the same road, also where it comes up again
  if (i > 0 && std::isnan(taken[i - 1])) return false;
  const float before = i > 0 ? want.probes[i - 1][2] - taken[i - 1] : 0.0f;
  return want.probes[i][2] - reader.heights()[i] > std::max(kUnderABridge, 2.0f * before);
}

// Of each place whether what was still to come has come: ground far under the path was `known` there, and now something is met where
// the path is, or that goes on from there. Over ground that leads down from the path that is a bridge only if it begins or ends at the
// path's height. A street that crosses over an underpass has the ramps of that on both its sides.
std::vector<uint8_t> HasCome(const ProfileReader& reader, const std::vector<float>& known) {
  const ProfileWant& want = reader.want();
  const std::vector<float>& found = reader.heights();
  std::vector<uint8_t> come(found.size(), 0), on_path(found.size(), 0);
  for (size_t i = 0; i < found.size(); ++i) {
    if (std::isnan(found[i]) || FarUnder(want, i, found[i])) continue;
    const bool was_under = !std::isnan(known[i]) && FarUnder(want, i, known[i]);
    come[i] = was_under && (reader.joined()[i] || found[i] <= want.probes[i][2] + want.over);
    on_path[i] = !was_under;
  }
  const auto goes_on = [&, since = size_t{0}](size_t i) mutable {
    if (come[i] && since < kNextTo) on_path[i] = 1;
    since = on_path[i] ? 0 : since + 1;
  };
  auto from_its_begin = goes_on, from_its_end = goes_on;
  for (size_t i = 0; i < found.size(); ++i) from_its_begin(i);
  for (size_t i = found.size(); i-- > 0;) from_its_end(i);
  bool over_a_ramp = false;   // from the first step up from ground that leads there on
  for (size_t i = 0; i < found.size(); ++i) {
    if (!come[i]) continue;
    over_a_ramp = over_a_ramp || !reader.joined()[i];
    come[i] = on_path[i] || !over_a_ramp;
  }
  return come;
}

// Whether what was found at `i` for the first time is what there is: it goes on from the path, or was not looked for from over ground
// that may be a wrong one itself. From over a street the street is met, wherever the garage under it has its floor.
bool FoundForGood(size_t i, const ProfileReader& reader, const std::vector<uint8_t>& sure) {
  if (reader.joined()[i] || (i > 0 && sure[i - 1])) return true;
  for (size_t before = i; before-- > 0;) {
    if (!std::isnan(reader.heights()[before])) return reader.heights()[before] <= reader.want().probes[i][2];
  }
  return true;
}

}  // namespace

std::vector<size_t> DriveGround::ToLook(const ProfileWant& want, const Path& path, const Around& around, bool there, bool video) {
  std::vector<size_t> look;
  if (path.heights.size() != want.probes.size()) return look;
  for (size_t i = 0; i < want.probes.size(); ++i) {
    const bool missing = std::isnan(path.heights[i]);
    if (missing ? path.looks[i] >= kLooks : path.sure[i] != 0) continue;
    const bool from_afar = missing || (video && FarUnder(want, i, path.heights[i]));
    if (from_afar ? Nearest(want.probes[i], around) <= kNear : there && Beside(want.probes[i], around)) look.push_back(i);
  }
  return look;
}

std::unique_ptr<ProfileReader> DriveGround::Next(const std::vector<ProfileWant>& paths, const Around& around, uint64_t now_ms, bool again,
                                                 bool there, bool video) const {
  for (const ProfileWant& want : paths) {
    if (!paths_.count(want.key)) return std::make_unique<ProfileReader>(want);
  }
  if (!again) return nullptr;
  const ProfileWant* next = nullptr;
  const Path* known = nullptr;
  std::vector<size_t> look;
  for (const ProfileWant& want : paths) {
    const Path& path = paths_.at(want.key);
    // A look at what was still coming in holds up none at what is there: the render queue waits for that one.
    const bool come_since = there && path.again_at != path.there_at + kAskAgainMs;
    if ((now_ms < path.again_at && !come_since) || (known && path.again_at >= known->again_at)) continue;
    std::vector<size_t> its = ToLook(want, path, around, there, video);
    if (its.empty()) continue;
    next = &want;
    known = &path;
    look = std::move(its);
  }
  return next ? std::make_unique<ProfileReader>(*next, known->heights, std::move(look), known->joined) : nullptr;
}

bool DriveGround::Read(const ProfileReader& reader, const Around& around, bool there, uint64_t now_ms, GroundProfile* profile,
                       bool video) {
  bool changed = !Known(reader.key());   // the page says that it is read, and a flight finds nothing for good
  Path& path = paths_[reader.key()];
  const std::vector<float>& heights = reader.heights();
  const std::vector<std::array<float, 3>>& probes = reader.want().probes;
  path.heights.resize(heights.size(), std::numeric_limits<float>::quiet_NaN());
  path.looks.resize(heights.size(), 0);
  path.sure.resize(heights.size(), 0);
  path.joined.resize(heights.size(), 0);
  path.left_out.resize(heights.size(), 0);
  const std::vector<uint8_t> has_come = video ? HasCome(reader, path.heights) : std::vector<uint8_t>(heights.size(), 0);
  for (const size_t i : reader.looked()) {
    const bool tells = there && Beside(probes[i], around);
    if (std::isnan(heights[i])) {
      if (tells) ++path.looks[i];
      continue;
    }
    const bool missing = std::isnan(path.heights[i]);
    path.left_out[i] = video && missing && !there && NothingLeadsThere(i, reader, path.heights, path.left_out) ? 1 : 0;
    if (path.left_out[i]) continue;
    if (missing || tells || has_come[i]) path.joined[i] = reader.joined()[i];
    if (missing || ((tells || has_come[i]) && std::fabs(heights[i] - path.heights[i]) > kSame)) {
      path.heights[i] = heights[i];
      changed = true;
    }
    // Also where nothing was found this time: what was found before stays.
    if (tells && (!missing || FoundForGood(i, reader, path.sure))) path.sure[i] = 1;
  }
  path.again_at = now_ms + kAskAgainMs;
  if (there) path.there_at = now_ms;
  if (changed) *profile = ProfileOf(reader.want(), path.heights);
  return changed;
}

void DriveGround::Away(const std::vector<ProfileWant>& paths, const Around& around) {
  if (around.empty()) return;
  for (const ProfileWant& want : paths) {
    const auto found = paths_.find(want.key);
    if (found == paths_.end() || found->second.looks.size() != want.probes.size()) continue;
    for (size_t i = 0; i < want.probes.size(); ++i) {
      uint8_t& looks = found->second.looks[i];
      if (looks != 0 && Nearest(want.probes[i], around) > kNear) looks = 0;
    }
  }
}

bool DriveGround::ToCome(const std::vector<ProfileWant>& paths, const Around& around, uint64_t since_ms) const {
  return std::any_of(paths.begin(), paths.end(), [&](const ProfileWant& want) {
    const auto found = paths_.find(want.key);
    if (found == paths_.end()) return true;
    const Path& path = found->second;
    if (path.there_at > since_ms) return false;
    const std::vector<size_t> look = ToLook(want, path, around, true, false);
    return std::any_of(look.begin(), look.end(), [&](size_t i) { return !path.left_out[i] || Beside(want.probes[i], around); });
  });
}

void DriveGround::Keep(const std::set<ProfileKey>& used) {
  for (auto it = paths_.begin(); it != paths_.end();) it = used.count(it->first) ? std::next(it) : paths_.erase(it);
}

}  // namespace gta6d
