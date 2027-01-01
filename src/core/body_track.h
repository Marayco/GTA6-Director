#pragma once

// How a body moved in a recording: where it was in the world, and the turns, places and sizes of its skeleton's bones,
// sample by sample, kept small. A skeleton comes in groups of bones (the body, a head of hair, a jacket), each known by a
// key made of its own bones; two samples with the same groups can be mixed, two with others never are. What a bone does
// within a block of samples is kept as few keys as its movement needs. Where a body is at a moment follows from the moment
// alone, so a frame exported twice shows the same pose, and a film played backwards, slowed or cut works by asking for
// other moments.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/back_guns.h"
#include "core/face_frames.h"
#include "core/held_things.h"
#include "core/old_falls.h"

namespace gta6d {

inline constexpr size_t kBodyMostBones = 2048;    // of one skeleton, all its groups together
inline constexpr size_t kBodyMostGroups = 48;
inline constexpr size_t kBodyMostLayouts = 64;    // of one person in one recording
inline constexpr uint32_t kBodyBlock = 32;        // samples
inline constexpr uint32_t kBodyChunkBlocks = 4;   // consecutive blocks grouped into one v3 compressed chunk
// Two samples further apart than this have nothing between them: the game did not move the body then.
inline constexpr double kBodyGap = 0.5;           // seconds
// A stretch shorter than this is not played: the body would be the recording's for a blink.
inline constexpr double kBodyShortest = 0.6;      // seconds
// Sentinel feet_below stored in BodyTrack::feet_below for rigged prop skeletons (CObjects such as duffel bags).
// Every ped/animal track has feet_below >= 0.0f; keeping this sentinel avoids breaking .g6move v2/v3 compatibility.
inline constexpr float kPropTrackFeet = -1.0f;

struct BodyGroup {
  uint32_t key = 0;
  uint16_t bones = 0;
  bool operator==(const BodyGroup& other) const { return key == other.key && bones == other.bones; }
};
struct BodyLayout {
  std::vector<BodyGroup> groups;
  size_t bones() const;
  bool operator==(const BodyLayout& other) const { return groups == other.groups; }
};

// What one of a bone's three values is: as the skeleton rests, a value of its own, or the game's to say.
enum class BodyIs : uint8_t { Rest, Value, Live };

struct BodyBone {
  float turn[4] = {0, 0, 0, 1};   // x, y, z, w, within the bone it hangs on
  float place[3] = {0, 0, 0};     // metres
  float size[3] = {1, 1, 1};
  BodyIs turn_is = BodyIs::Rest;
  BodyIs place_is = BodyIs::Rest;
  BodyIs size_is = BodyIs::Rest;
  uint8_t unused = 0;             // nothing between two bones: they are compared byte by byte
};

// One decoded v3 chunk (up to kBodyChunkBlocks consecutive BodyBlock payloads) pinned while read.
struct BodyDecodedChunk {
  std::vector<uint8_t> storage;
  uint32_t offsets[kBodyChunkBlocks] = {};
  uint32_t sizes[kBodyChunkBlocks] = {};
  uint8_t count = 0;

  const uint8_t* data(uint8_t slot) const { return storage.data() + offsets[slot]; }
  size_t size(uint8_t slot) const { return sizes[slot]; }
  size_t memory_bytes() const { return sizeof(BodyDecodedChunk) + storage.capacity(); }
};

// Thread-safe demand pager for v3 .g6move files (implemented in core/body_file.cpp).
class BodyChunkPager {
 public:
  virtual ~BodyChunkPager() = default;
  virtual std::shared_ptr<const BodyDecodedChunk> GetChunk(uint32_t track_index, uint32_t chunk_index) = 0;
  virtual bool ReadRawChunk(uint32_t track_index, uint32_t chunk_index, std::vector<uint8_t>* out,
                            uint32_t* raw_bytes, uint8_t* codec, uint8_t* transform) const = 0;
  virtual void AddFallbackPath(const std::wstring& path) = 0;
  virtual size_t CacheBytes() const = 0;
  virtual size_t CacheLimit() const = 0;
  virtual uint64_t CacheHits() const = 0;
  virtual uint64_t CacheMisses() const = 0;
  virtual uint64_t CacheEvictions() const = 0;
};

// A stretch of samples. Its first bone is none of the skeleton's: it is the body's own place in the world.
struct BodyBlock {
  uint16_t layout = 0;
  std::vector<uint32_t> times;    // ten thousandths of a second from the track's start, growing
  uint32_t low = 0;               // the samples the game made with few of the bones, one bit each
  std::vector<uint8_t> data;      // bone by bone (empty when demand-paged from a v3 file)
  uint32_t pager_chunk = 0;       // chunk index within the track when demand-paged
  uint8_t pager_slot = 0;         // block slot within the chunk (0..kBodyChunkBlocks-1)
  uint32_t root_offset = 0;       // byte offset into BodyTrack::root_data for bones [0..min(2, bones+1))
  uint32_t root_size = 0;         // byte length in BodyTrack::root_data (0 when not populated)
};

// A stretch of time, in seconds, in which the body really was seen moving.
struct BodyStretch {
  double from = 0;
  double until = 0;
};

// Where the game put the body elsewhere between two samples, in ticks: there is no pose and no place between them, only the
// one or the other (core/leaps.h). Two that are too far apart to have anything between them are one as well when the body is
// elsewhere after them; so are the last sample of an old fall and the next one (core/old_falls.h).
struct BodyLeap {
  uint32_t before = 0;       // the last sample whose pose and place belong together
  uint32_t after = 0;        // the first one at the new place
  bool pose_first = false;   // one sample lies between them, with the new pose at the old place: it is never shown
  // When the body goes there. In one tick, as a scene does that cuts: with the first sample that has something of the new place,
  // as the picture does (core/view_cuts.h). Over a longer gap: half-way.
  double goes = 0;
};

// How a track ends: with a body that moves or stands, or with one that lies still. Fell: its middle came down shortly before.
// Lies: it leans over, or its hips are at its feet, whatever it did before.
enum class BodyEnd : uint8_t { Moves, Fell, Lies };

struct BodyTrack {
  uint64_t model = 0;             // whose body it is: the model's key
  float feet_below = 0;           // how far the body's middle is above its feet
  std::vector<BodyLayout> layouts;
  std::vector<BodyBlock> blocks;  // in order; one begins with the last sample of the one before when nothing changed
  std::vector<HeldSpan> held;     // what they had in their hands and on them that is no weapon (core/held_things.h)
  std::vector<BackGunSpan> back;  // the long gun on them and in no hand (core/back_guns.h)
  FaceTimeline face;              // live recorded facial expression channels (core/face_frames.h)
  // Worked out when the track is made or read (WorkOut), and in no file:
  std::vector<BodyLeap> leaps;    // in the order of time
  std::vector<OldFall> falls;     // likewise; the readers below have the lean in them
  std::vector<BodyStretch> seen;  // SeenStretches
  BodyEnd ends = BodyEnd::Moves;  // EndOf
  bool to_the_end = false;        // SayWhoIsSeenToTheEnd
  bool lies_down = false;         // LiesAtTheEnd
  // Demand-paged v3 backing (null for in-memory / v1 / v2 tracks).
  std::shared_ptr<BodyChunkPager> pager;
  uint32_t pager_track = 0;
  size_t pager_uncompressed_bytes = 0;
  std::vector<uint8_t> root_data;       // resident bone-0 + bone-1 prefix bytes for zero-IO BodyAt / RootsOf / WorkOut
  mutable size_t blocks_bytes_ = 0;     // cached byte total across blocks_counted_ blocks
  mutable size_t blocks_counted_ = 0;

  bool empty() const { return blocks.empty(); }
  bool is_prop() const { return feet_below < -0.5f; }
  double first() const;           // seconds
  double last() const;
  size_t bytes() const;           // about as many as it takes in memory and in a file
};

// What of a track follows from its samples.
void WorkOut(BodyTrack* track);
// What the log says of a recording's leaps from one tick to the next: how many there were, how many of them with the pose
// first, and the first kLeapsNamed of the tracks `leads` with the second they were there and how far off it was. Empty when
// there was none.
inline constexpr size_t kLeapsNamed = 8;
std::string LeapsSaid(const std::vector<BodyTrack>& tracks, const std::vector<int>& leads);

// Says of each track of one recording, while all of them are together, whether it goes on to the end of it: up to so many seconds
// before the last sample of all. There the recording stopped, and not the look at them: what they did then was still going on.
inline constexpr double kSeenToTheEnd = 0.3;
void SayWhoIsSeenToTheEnd(std::vector<BodyTrack>* tracks);
// Every sample as it was recorded, once each: where the body was, and the skeleton's first bone.
struct BodyRoot {
  uint32_t at = 0;        // BodyBlock::times
  bool few = false;       // made with few of the bones
  BodyBone body, root;
};
std::vector<BodyRoot> RootsOf(const BodyTrack& track);

// Of the tracks of one model's bodies, the one seen the longest, those of `but` left out; -1 when it has none.
int LongestTrackOf(const std::vector<BodyTrack>& tracks, uint64_t model, const std::vector<int>& but = {});
// The tracks of one whose body the game made anew during the recording (a lead after a death), as their model's: the one seen
// the longest first, then each that has nothing of the time of those before it. Two that share some are not of one body.
std::vector<int> TracksOfOne(const std::vector<BodyTrack>& tracks, uint64_t model, const std::vector<int>& but = {});
// Puts them together in the first of them, which has them in the order of time then; the others are left empty.
void JoinTracks(std::vector<BodyTrack>* tracks, const std::vector<int>& of_one);

inline constexpr double kBodyTicks = 10000.0;     // BodyBlock::times in a second

// The key of a group: from the first words of its bones as the game keeps them, `words` of `stride` 32-bit words a bone.
uint32_t BodyGroupKey(const uint32_t* words, size_t bones, size_t stride);

// Whether a sample was made with few of the bones, as the game does with someone far away or unseen.
bool FewBones(const BodyBone* bones, size_t count);

// Keyframe simplification profile for BodyWriter: defaults match Option A (Lossless).
struct BodyCaptureProfile {
  float group0_turn_deg = 0.03f;       // Group 0 (body) turn slack in degrees
  float group0_place_m = 0.0002f;      // Group 0 (body) place slack in metres
  float secondary_turn_deg = 0.03f;    // Group 1+ (cloth/hair) turn slack in degrees
  float secondary_place_m = 0.0002f;   // Group 1+ (cloth/hair) place slack in metres
  bool drop_secondary_groups = false;  // omit Group 1+ so playback leaves cloth/hair BodyIs::Live
};

inline constexpr BodyCaptureProfile kBodyProfileLossless{};
inline constexpr BodyCaptureProfile kBodyProfileCompactLead{0.08f, 0.0005f, 0.25f, 0.0010f, false};
inline constexpr BodyCaptureProfile kBodyProfileCompactNpc{0.30f, 0.0015f, 0.30f, 0.0015f, true};

// Makes a track out of samples in the order of time.
class BodyWriter {
 public:
  explicit BodyWriter(BodyTrack* track, const BodyCaptureProfile& profile = kBodyProfileLossless)
      : track_(track), profile_(profile) {
    if (track_ && track_->blocks.empty()) {
      track_->blocks_bytes_ = 0;
      track_->blocks_counted_ = 0;
    }
  }
  void SetProfile(const BodyCaptureProfile& profile) { profile_ = profile; }
  const BodyCaptureProfile& profile() const { return profile_; }
  // False, and nothing kept, for a sample that is not later than the last one or that no track can hold. A value whose
  // numbers are none is taken as at rest. `body`: where the body was, its middle in the world and the way it faced; at
  // rest when it had none of its own (in a vehicle).
  bool Add(double seconds, const BodyLayout& layout, const BodyBone& body, const BodyBone* bones, size_t count);
  void Finish();   // writes what is held, and works out what follows from it (WorkOut)
  size_t samples() const { return samples_; }
  // Nobody is followed for now: writes what is held but for the last sample, with which they go on should they be back at
  // once, and gives the memory of it back. A body of 850 bones holds more than a megabyte.
  void Rest();
  size_t held() const { return held_.capacity() * sizeof(BodyBone); }   // bytes beside the track's

 private:
  void Flush(bool goes_on);
  BodyTrack* track_;
  BodyCaptureProfile profile_;
  int layout_ = -1;
  size_t bones_ = 0;
  size_t samples_ = 0;
  bool carried_ = false;          // the block's first sample is the last one of the block before
  std::vector<uint32_t> times_;
  uint32_t low_ = 0;
  std::vector<BodyBone> held_;    // the block's samples, one after the other
  std::vector<uint8_t> block_scratch_;
  std::vector<uint8_t> value_scratch_;
};

struct BodyPose {
  int layout = -1;
  BodyBone body;                // where it was in the world (BodyWriter::Add)
  std::vector<BodyBone> bones;
};

// Reads poses out of one track. Keeps memory between two calls, and nothing else but what AtKept says.
class BodyReader {
 public:
  BodyReader();
  ~BodyReader();

  // The pose at a moment; before the first sample and after the last one those hold. False for an empty track.
  bool At(const BodyTrack& track, double seconds, BodyPose* pose);
  // Where the body was then, as At has it, without reading its bones.
  bool BodyAt(const BodyTrack& track, double seconds, BodyBone* body);
  // Where the body and its skeleton's first bone (root) were then, reading at most 2 bones (zero-IO on v3).
  bool RootAt(const BodyTrack& track, double seconds, BodyBone* body, BodyBone* root);
  // The same as At, for one that is asked for moments close together, as a film that plays does: what a block says is
  // taken apart once and kept. A track asked for so has to stay as it is and where it is until Forget.
  // When `raw_out` is given and low-LOD FillIn modifies missing bones, `raw_out` receives the pre-FillIn pose (otherwise cleared).
  bool AtKept(const BodyTrack& track, double seconds, BodyPose* pose, BodyPose* raw_out = nullptr);
  void Forget();   // and what it was told of the track:
  // Those bones of one of its layouts (one each, 0 for the others) that hold a thing or are a thing's: where a sample made
  // with few of the bones has no place for one, it is where a whole sample beside it has it, never half-way between two that
  // have it elsewhere.
  void HoldsWith(int layout, std::vector<uint8_t> bones);
  // How the body lies at the end of one of its falls that is not `known` (LiesSo). Not told, that fall is as it was recorded.
  void LiesAt(size_t fall, const float lies[4]);

  struct Moment;

 private:
  struct Kept;
  bool Read(const BodyTrack& track, double seconds, size_t most, Moment* moment);
  void Lean(const BodyTrack& track, double ticks, const BodyBone& body, BodyBone* root) const;
  const std::vector<uint8_t>* Holding(int layout) const;
  std::vector<BodyBone> now_, before_, after_;
  std::vector<uint8_t> missing_, unused_;
  std::vector<std::vector<uint8_t>> holding_;   // by layout
  struct Lies {
    size_t fall = 0;
    float turn[4] = {0, 0, 0, 1};
  };
  std::vector<Lies> lies_;
  std::unique_ptr<Kept> kept_;
};

// The times at which the body really was seen moving, joined over gaps of up to kBodyGap; none shorter than kBodyShortest.
std::vector<BodyStretch> SeenStretches(const BodyTrack& track);
BodyEnd EndOf(const BodyTrack& track);
// Whether the middle of somebody who is still seen at the end of the track is lower there than at one of its seconds, as after a
// fall, or was so within 10 s of it: as a body stops being limp the game puts its middle up over its hips again.
bool CameDownSince(const BodyTrack& track, double second);
// Whether somebody who may be alive lies as the track ends, or leans as far over on a bench: BodyEnd::Lies is also said of one
// who crouches there, whose hips are as low. It reads the whole pose: BodyTrack::lies_down has it.
bool LiesAtTheEnd(const BodyTrack& track);

// Whether a block's bytes are what a writer makes of a skeleton of `bones` bones: read from a file, nothing else is
// trusted.
bool BlockHolds(const BodyBlock& block, size_t bones);
// Validates just the bone stream (`data`, `data_size`) for `time_count` samples and `bones` skeleton bones.
bool BlockDataHolds(size_t time_count, const uint8_t* data, size_t data_size, size_t bones);
// Validates a prefix stream containing exactly `prefix_bones` encoded bones (e.g. 2 for body + root).
bool BlockPrefixHolds(size_t time_count, const uint8_t* data, size_t data_size, size_t prefix_bones);
// Exact byte prefix length covering the first `max_bones` bones (including bone 0 world body) in `data`.
bool BlockBonePrefixBytes(size_t time_count, const uint8_t* data, size_t data_size, size_t max_bones, size_t* prefix_bytes);

// Lossless Structure-of-Arrays + cross-block delta + byte-plane transform for a v3 chunk of 1..kBodyChunkBlocks blocks.
struct BodyChunkBlockRef {
  uint16_t layout = 0;
  uint16_t time_count = 0;
  size_t bones = 0;            // skeleton bones (layout.bones(), excluding bone 0 world body)
  const uint8_t* data = nullptr;
  size_t size = 0;
};
bool EncodeBodyChunkSoA(const BodyChunkBlockRef* blocks, size_t count, std::vector<uint8_t>* out);
bool DecodeBodyChunkSoA(const uint8_t* src, size_t src_size, const BodyChunkBlockRef* expected, size_t count,
                        BodyDecodedChunk* out);

// The shortest way from one turn to another, `part` 0 to 1.
void MixTurns(const float a[4], const float b[4], float part, float out[4]);
// How far two turns are apart, in degrees.
float DegreesApart(const float a[4], const float b[4]);

// Turns packed into six bytes (exported for their test).
void PackTurn(const float turn[4], uint8_t out[6]);
void UnpackTurn(const uint8_t in[6], float turn[4]);

}  // namespace gta6d
