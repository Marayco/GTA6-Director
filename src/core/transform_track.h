#pragma once

// Keyframed 6-DOF transform tracks (X, Y, Z position + Heading, Pitch, Roll in degrees) for
// vehicles and scene props. Interpolates with smooth Catmull-Rom splines, monotonic rotation
// tangents (no unwanted overshoot), unwrapped degrees (so 0 -> 360 performs a full roll or flip),
// and the same KeyEase modes (Smooth, Linear, Ease, EaseIn, EaseOut, Hold) as camera keys.

#include <cstdint>
#include <vector>

#include "core/key_ease.h"

namespace gta6d {

inline constexpr uint8_t kTransformAxisAll = 0x3Fu;
inline constexpr uint8_t TransformAxisBit(int ch) { return static_cast<uint8_t>(1u << ch); }

struct TransformKey {
  int frame = 0;
  float position[3] = {0, 0, 0};  // metres: X, Y, Z
  float heading = 0.0f;           // degrees (Item::heading convention)
  float pitch = 0.0f;             // degrees (+ nose up)
  float roll = 0.0f;              // degrees (+ right side down)
  KeyEase ease = KeyEase::Smooth;
  uint8_t mask = kTransformAxisAll;  // bit 0..5 = X, Y, Z, Yaw, Pitch, Roll

  bool operator==(const TransformKey& other) const {
    return frame == other.frame && position[0] == other.position[0] && position[1] == other.position[1] &&
           position[2] == other.position[2] && heading == other.heading && pitch == other.pitch &&
           roll == other.roll && ease == other.ease && mask == other.mask;
  }
  bool operator!=(const TransformKey& other) const { return !(*this == other); }
};

struct TransformSample {
  float position[3] = {0, 0, 0};
  float heading = 0.0f;
  float pitch = 0.0f;
  float roll = 0.0f;
};

// Sorts keys by ascending frame, removes duplicates (keeping the last at a given frame), and
// clamps non-finite values safely.
void SettleTransformKeys(std::vector<TransformKey>* keys);

// Inserts or replaces the key at `key.frame`, keeping the list sorted.
void SetTransformKey(std::vector<TransformKey>* keys, const TransformKey& key);

// Per-axis keyframe helpers (axis 0..5 = X, Y, Z, Yaw, Pitch, Roll).
bool HasAxisKeys(const std::vector<TransformKey>& keys, int axis);
bool HasAxisKeyAt(const std::vector<TransformKey>& keys, int frame, int axis);
void SetTransformAxisKey(std::vector<TransformKey>* keys, int frame, int axis, float value,
                         const TransformSample& fallback);
bool RemoveTransformAxisKey(std::vector<TransformKey>* keys, int frame, int axis);
void ClearTransformAxisKeys(std::vector<TransformKey>* keys, int axis);
int PrevTransformAxisKey(const std::vector<TransformKey>& keys, int frame, int axis);
int NextTransformAxisKey(const std::vector<TransformKey>& keys, int frame, int axis);

// Removes the key at `frame` if present. Returns true if removed.
bool RemoveTransformKey(std::vector<TransformKey>* keys, int frame);

// Moves a key from `from` to `to` (rejected if `to` already has another key). Returns true if moved.
bool MoveTransformKey(std::vector<TransformKey>* keys, int from, int to);

// Returns pointer to the key at `frame`, or nullptr if none.
const TransformKey* FindTransformKey(const std::vector<TransformKey>& keys, int frame);

// Nearest key strictly before / after `frame`, or -1 if none.
int PrevTransformKey(const std::vector<TransformKey>& keys, int frame);
int NextTransformKey(const std::vector<TransformKey>& keys, int frame);

// Evaluates the 6-DOF transform at fractional `frame`. Unkeyed axes fall back to `base` when given.
// Returns false if `keys` is empty.
bool SampleTransformTrack(const std::vector<TransformKey>& keys, double frame, TransformSample* out,
                          const TransformSample* base = nullptr);

// Trims keys to [first, end), shifting frames by -first and pinning boundary samples when cut mid-curve.
void TrimTransformKeys(std::vector<TransformKey>* keys, int first, int end);

}  // namespace gta6d
