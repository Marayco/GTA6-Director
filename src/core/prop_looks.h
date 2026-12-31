#pragma once

// Which of the objects of a recording have their skeleton recorded (plugin/body_capture.cpp FollowProp): a bag that is full, a laptop
// that is open. Made anew for the film an object has the shape its bones rest in, and that is what a bag looks like that is empty.
//
// There is room for a few only, and nearly everything that lies about is as it rests: who has a track is one that was seen in another
// shape. All others are looked at now and then. Nothing here touches the game.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/body_channels.h"
#include "core/body_track.h"

namespace gta6d {

// How far a pose is from the one its bones rest in: how many of them are off it, and the most.
struct OffItsRest {
  int bones = 0;
  float degrees = 0, centimetres = 0, size = 0;   // `size`: a share of the rest's own
  bool any() const { return bones > 0; }
};
inline constexpr float kOffDegrees = 1.0f, kOffCentimetres = 0.3f, kOffSize = 0.01f;   // less is what a bone at rest is read with
inline OffItsRest HowFarOffRest(const BodyBone* pose, const RestBone* rest, size_t count) {
  OffItsRest off;
  for (size_t i = 0; i < count; ++i) {
    const BodyBone& bone = pose[i];
    float degrees = 0, centimetres = 0, size = 0;
    if (bone.turn_is == BodyIs::Value) degrees = DegreesApart(bone.turn, rest[i].turn);
    if (bone.place_is == BodyIs::Value) {
      centimetres = 100 * std::hypot(bone.place[0] - rest[i].place[0], bone.place[1] - rest[i].place[1], bone.place[2] - rest[i].place[2]);
    }
    if (bone.size_is == BodyIs::Value) {
      for (int k = 0; k < 3; ++k) size = std::max(size, std::fabs(bone.size[k] - rest[i].size[k]) / std::max(0.01f, std::fabs(rest[i].size[k])));
    }
    if (degrees > kOffDegrees || centimetres > kOffCentimetres || size > kOffSize) ++off.bones;
    off.degrees = std::max(off.degrees, degrees);
    off.centimetres = std::max(off.centimetres, centimetres);
    off.size = std::max(off.size, size);
  }
  return off;
}

// When an object without a track is looked at. The game may give it its skeleton some moments after the object itself, or only once
// somebody comes near.
class PropLook {
 public:
  bool Due(double now) const { return !never_ && now >= next_; }
  void HasNone(double now) { next_ = now + (++none_ < kQuickLooks ? 0.25 : 5.0); }   // no skeleton to be read
  void AtRest(double now) { next_ = now + 0.5; }                                     // or no room for it just now
  void Never() { never_ = true; }                                                    // a single bone: it has one shape

 private:
  static constexpr int kQuickLooks = 8;
  double next_ = 0;
  int none_ = 0;
  bool never_ = false;
};

struct PropWorth {
  uint64_t model = 0;
  bool held = false;      // in somebody's hand or on them, at any time
  size_t samples = 0;
};
inline constexpr size_t kPropTracks = 24;   // of a recording
inline constexpr size_t kLooseOfAModel = 6;   // the money of one table is thirty of the same thing
// Whether one more object has a track beside `all`. `instead`: which of those gives its own up for that, -1 for none: what somebody
// carries is seen close by, and goes before what lies about.
inline bool PropGetsATrack(const std::vector<PropWorth>& all, uint64_t model, bool held, int* instead, size_t most = kPropTracks) {
  *instead = -1;
  if (!held) {
    const auto same = std::count_if(all.begin(), all.end(), [&](const PropWorth& one) { return !one.held && one.model == model; });
    return all.size() < most && static_cast<size_t>(same) < kLooseOfAModel;
  }
  if (all.size() < most) return true;
  for (size_t i = 0; i < all.size(); ++i) {
    if (!all[i].held && (*instead < 0 || all[i].samples < all[static_cast<size_t>(*instead)].samples)) *instead = static_cast<int>(i);
  }
  return *instead >= 0;
}

}  // namespace gta6d
