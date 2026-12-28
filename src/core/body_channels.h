#pragma once

// A skeleton's pose as the game hands it from its animation to its bones: a frame of numbers, and for every bone three
// places in it where its turn, its place and its size are. All bits set in place of a number mean that the bone has none
// and stays as it rests. Some places are shared by every bone that nothing moves: those may be read and never written.
// Here only the numbers are dealt with; whose frame it is and whether it may be touched is the caller's to know.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/body_track.h"

namespace gta6d {

// A bone's three places in the frame, counted in floats. The highest bit says that the place is a shared one.
struct BoneChannels {
  uint16_t place, turn, size;
  uint16_t unused[3];
};
static_assert(sizeof(BoneChannels) == 12);
inline constexpr uint16_t kSharedChannel = 0x8000;

// How a bone rests, as the game's skeleton has it, one after the other.
struct RestBone {
  float turn[4];
  float place[4];
  float size[4];
  uint32_t more[8];
};
static_assert(sizeof(RestBone) == 0x50);

// A bone's numbers as they are in the frame.
struct RawBone {
  float turn[4];
  float place[4];
  float size[4];
};

// Copies the numbers of `count` bones out of a frame.
void ReadChannels(const float* frame, const BoneChannels* channels, size_t count, RawBone* out);
// What they say, with the parts of a value the game left at rest filled from the bone's rest. A place or a size that is
// the rest's own number counts as at rest.
BodyBone Meaning(const RawBone& raw, const RestBone& rest);

struct WrittenChannels {
  uint32_t written = 0;
  uint32_t shared = 0;    // values the recording has for bones whose places are shared: they stay as they are
  uint32_t outside = 0;   // places beyond the frame's end
};
// Which part of the body a bone is of: each part can be the recording's by another share.
enum BodyPart : uint8_t { kBodyLower, kBodyUpper, kBodyFace, kBodyParts };
struct BodyShares {
  float of[kBodyParts] = {1, 1, 1};   // 0: the game's, 1: the recording's
};
// Writes a pose over what is in the frame, each bone by its part's share. `parts`: one a bone, null when all are of the
// first. `frame_floats`: where the frame ends, 0 when that is not known.
void WriteChannels(float* frame, size_t frame_floats, const BoneChannels* channels, const RestBone* rest, const BodyBone* pose,
                   const uint8_t* parts, size_t count, const BodyShares& shares, WrittenChannels* told);

// A number out of the turns in a frame that are the bones' own to write: a frame that gives the number it gave after it was
// written is written already.
uint64_t SumOfTurns(const float* frame, const BoneChannels* channels, size_t count);

// The part each bone is of: `parents` as for Compare; what hangs on `spine` is the upper body, what hangs on `head` the
// face. Either below 0: not known, and none is of that part.
std::vector<uint8_t> PartsOf(const int16_t* parents, size_t count, int spine, int head);

// Which hand's own bones they are, a bit each: the fingers and all else that hangs on a hand, and the bone a thing in it is
// fastened to (`holds`), not the hand itself. A number below 0: not known.
enum HandBit : uint8_t { kRightHand = 1, kLeftHand = 2 };
std::vector<uint8_t> HandsOf(const int16_t* parents, size_t count, int right, int right_holds, int left, int left_holds);

// Where a bone of a pose is within the body, along the bones it hangs on. False for a bone that is none.
bool BoneWithin(const BodyBone* pose, const RestBone* rest, const int16_t* parents, size_t count, int bone, float out[3]);
// How a bone at rest is turned within the body. False for a bone that is none.
bool RestTurn(const RestBone* rest, const int16_t* parents, size_t count, int bone, float out[4]);

// Finds the groups of a recorded layout among those a skeleton has now: for each of `now`, where its bones begin in the
// recording, or -1. By key and number of bones, each once; the body itself (the first group) by its number of bones alone
// when no key fits.
std::vector<int> MatchGroups(const BodyLayout& recorded, const BodyLayout& now);

// How far two poses of the same skeleton are apart, for the bones both have a value or a rest for.
struct PoseApart {
  float degrees = 0;       // the largest difference of one bone's turn within the bone it hangs on
  int turned = -1;         // that bone
  float centimetres = 0;   // the largest distance between two places within the body
  int moved = -1;
  int compared = 0;
  double degrees_in_all = 0;   // over all of them
};
// `parents`: for each bone the one it hangs on, itself counted before its children, or -1.
PoseApart Compare(const BodyBone* a, const BodyBone* b, const RestBone* rest, const int16_t* parents, size_t count, const uint8_t* skip = nullptr);

}  // namespace gta6d
