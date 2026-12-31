#pragma once

// Compact storage and interpolation of live animated facial expression tracks captured from the
// game's animation frame buffers (facialTranslation / secondary morph channels). Stored directly
// inside BodyTrack so .g6move v3 recordings carry synchronized facial expressions alongside body
// movement with zero extra sidecar files.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace gta6d {

inline constexpr size_t kFaceMaxChannels = 256;
inline constexpr size_t kFaceMaxFloats = 512;
inline constexpr uint16_t kFaceUnset = 0xFFFFu;
inline constexpr uint32_t kFaceKeyframeStride = 32;
inline constexpr double kFaceTicks = 10000.0;   // 10,000ths of a second (matches kBodyTicks)

struct FaceChannelId {
  uint32_t id = 0;       // 32-bit channel hash from the animation layout descriptor
  uint8_t floats = 0;    // 1 or 2 float components
  uint8_t second = 0;    // 0 = primary facial track kind, 1 = secondary kind

  bool operator==(const FaceChannelId& o) const {
    return id == o.id && floats == o.floats && second == o.second;
  }
  bool operator!=(const FaceChannelId& o) const { return !(*this == o); }
};

// IEEE-754 binary16 packing with kFaceUnset (0xFFFF) reserved for unset/NaN channels.
uint16_t FacePackFloat(float value);
float FaceUnpackFloat(uint16_t packed);

struct FaceTimeline {
  std::vector<FaceChannelId> channels;
  std::vector<uint32_t> times;     // ascending 10,000ths of a second from track start
  std::vector<uint8_t> is_key;     // 1 = full frame (total_floats u16s), 0 = sparse (slot, val) pairs
  std::vector<uint32_t> offsets;   // times.size() + 1 offsets into `data` (in uint16_t elements)
  std::vector<uint16_t> data;

  bool empty() const { return times.empty() || channels.empty(); }
  size_t total_floats() const;
  size_t bytes() const;

  // Samples interpolated packed half-float values (size == total_floats()) at `seconds`.
  // Reuses `out_values` capacity to avoid per-tick allocations.
  bool Sample(double seconds, std::vector<uint16_t>* out_values) const;

  // Reconstructs exact values of sample index `idx` (0..times.size()-1).
  bool DecodeSample(size_t idx, std::vector<uint16_t>* out_values) const;

  // Appends later timeline samples (used when joining split tracks of one lead).
  void AppendFrom(const FaceTimeline& other);

  // Compact binary serialization with full bounds validation for .g6move v3 FaceSection.
  void WriteBinary(std::vector<uint8_t>* out) const;
  bool ReadBinary(const uint8_t* bytes, size_t size);
};

// Incrementally builds a delta-encoded FaceTimeline during live recording.
class FaceTimelineWriter {
 public:
  explicit FaceTimelineWriter(FaceTimeline* timeline) : timeline_(timeline) {}

  // Adds one captured facial snapshot at `seconds` (monotonic). Returns true if stored.
  bool Add(double seconds, const FaceChannelId* ids, size_t id_count, const uint16_t* values, size_t value_count);
  size_t samples() const { return timeline_ ? timeline_->times.size() : 0; }

 private:
  FaceTimeline* timeline_ = nullptr;
  std::vector<uint16_t> last_values_;
  std::vector<uint16_t> cur_values_;
  double last_seconds_ = -1.0;
};

}  // namespace gta6d
