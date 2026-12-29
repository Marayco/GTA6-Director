#pragma once

// The ground under the paths of drawn drives, as it comes to be known. A path is read once from end to end; where nothing was found
// the ground may only not have been there yet, for the game has it around the camera and the character alone. Those places are
// looked at again whenever one of the two is near them. A film opened far from its place had its cars go through the hills for good.
//
// And what was found while a place still came in may not be what is there in the end: the ground comes before the buildings, the road
// under a bridge before the bridge, the street before the garage under it. Such a height holds until the place is there, and is looked
// at once more then: from over the ground that goes on from the path, and never from over the street (ProfileReader).
//
// A video cannot count on that: its pass for the sound is over the bridge while the place still comes in, and its pictures are taken
// from where it began. So on the way to them ground far under a path is looked at again whether or not the place is there, until
// something is met where the path is. Over ground that leads down from the path that has to go on from the path at one of its ends: a
// bridge does, the street over an underpass does not. And what lies as deep as a road under a bridge, where the path is seen to have
// nothing that leads down to it, is left out while the place still comes in: the vehicle then keeps to the path's own height.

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
  static constexpr uint64_t kAskAgainMs = 4000;   // from one look at a path to the next, or until the place has come since
  static constexpr float kNear = 150.0f;          // metres: places this near the camera or the character are looked at again
  static constexpr float kThere = 40.0f;          // ... and this near, once the place is there, a look tells for good
  static constexpr int kLooks = 5;                // so many that count: there is nothing (water, a gap), until both have been away
  static constexpr float kSame = 0.05f;           // metres: ground found this near the height it had is the same

  using Around = std::vector<std::array<float, 3>>;   // where the camera is, and the character

  // What is to be read next of `paths`; null for nothing now. One never read comes before one that is looked at again, and of those the
  // one that has waited longest: over water, or in the air, they never end. `again`: whether any is (not while pictures are taken
  // of the film: its cars would jump in the middle of a video). `there`: the place around is all there, with what stands on it.
  // `video`: a video is on its way, from when the render queue opens its film.
  std::unique_ptr<ProfileReader> Next(const std::vector<ProfileWant>& paths, const Around& around, uint64_t now_ms, bool again,
                                      bool there, bool video = false) const;
  // `reader` is done, and the place was `there` for as long as it read. True when `*profile` is the path's from now on: the path was
  // read for the first time, whatever that found, or it has ground that was not known or was another.
  bool Read(const ProfileReader& reader, const Around& around, bool there, uint64_t now_ms, GroundProfile* profile, bool video = false);
  // Each tick: where both are far from, what is counted there begins anew.
  void Away(const std::vector<ProfileWant>& paths, const Around& around);
  // Whether a look may still change a path near: none was taken since `since_ms` with the place there, and there is something to look at.
  // What was left out for a video is waited for no longer than if it had been taken: from beside it alone.
  bool ToCome(const std::vector<ProfileWant>& paths, const Around& around, uint64_t since_ms) const;
  // It was read from end to end.
  bool Known(const ProfileKey& key) const { return paths_.count(key) != 0; }
  // Forgets all other paths.
  void Keep(const std::set<ProfileKey>& used);
  size_t size() const { return paths_.size(); }

 private:
  struct Path {
    std::vector<float> heights;   // as they were found, NaN for nothing
    std::vector<uint8_t> looks;   // of each, how many found nothing though it should have been there
    std::vector<uint8_t> sure;    // of each, whether its height was found for good, or looked at once more, with the place there
    std::vector<uint8_t> joined;  // ProfileReader::joined
    std::vector<uint8_t> left_out;   // of each that has no height, whether ground far under the path was met there for a video
    uint64_t again_at = 0;
    uint64_t there_at = 0;        // when it was last read with the place there
  };
  static std::vector<size_t> ToLook(const ProfileWant& want, const Path& path, const Around& around, bool there, bool video);
  std::map<ProfileKey, Path> paths_;
};

// The render queue waits for such a look too, once all else of a scene is there: a video sets off a moment later. Never for long, and
// once a scene: the ground may never come.
class GroundWait {
 public:
  static constexpr double kMost = 8.0;   // seconds: two looks' time
  // `now` in seconds on any clock that goes forward; `to_come`: DriveGround::ToCome.
  bool Waits(double now, bool to_come) {
    if (!to_come) return false;
    if (from_ < 0) from_ = now;
    return now - from_ < kMost;
  }

 private:
  double from_ = -1;
};

}  // namespace gta6d
