#pragma once

// The ground under the paths of drawn drives, as it comes to be known. A path is read once from end to end; where nothing was found
// the ground may only not have been there yet, for the game has it around the camera and the character alone. Those places are
// looked at again whenever one of the two is near them. A film opened far from its place had its cars go through the hills for good.

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <vector>

#include "core/drive_plan.h"

namespace gta6d {

class DriveGround {
 public:
  static constexpr uint64_t kAskAgainMs = 4000;   // from one look at a path's missing places to the next
  static constexpr float kNear = 150.0f;          // metres: places this near the camera or the character are looked at again
  static constexpr float kThere = 40.0f;          // ... and this near, in a place that is loaded, a look that finds nothing counts
  static constexpr int kLooks = 5;                // so many that count: there is nothing (water, a gap)

  using Around = std::vector<std::array<float, 3>>;   // where the camera is, and the character

  // What is to be read next of `paths`; null for nothing now. One never read comes before one that is looked at again. `again`:
  // whether any is (not while pictures are taken of the film: its cars would jump in the middle of a video).
  std::unique_ptr<ProfileReader> Next(const std::vector<ProfileWant>& paths, const Around& around, uint64_t now_ms, bool again) const;
  // `reader` is done. True when it found ground that was not known: `*profile` is the path's from now on.
  bool Read(const ProfileReader& reader, const Around& around, bool loaded, uint64_t now_ms, GroundProfile* profile);
  // Forgets all other paths.
  void Keep(const std::set<ProfileKey>& used);
  size_t size() const { return paths_.size(); }

 private:
  struct Path {
    std::vector<float> heights;   // as they were found, NaN for nothing
    std::vector<uint8_t> looks;   // of each, how many found nothing though it should have been there
    uint64_t again_at = 0;
  };
  std::map<ProfileKey, Path> paths_;
};

}  // namespace gta6d
