#pragma once

// Recorded interactive vegetation (bushes, shrubs, palms, articulated plants):
// - Captures changing branch-bone transforms selectively when actors or vehicles interact with plants.
// - Records vegetation damage state (object broken flag + per-branch broken mask) and world position
//   separately from branch-bone transform keyframes.
// - Smoothly interpolates branch movement (quaternion SLERP + translation LERP) across playback,
//   scrubbing, slow motion, and export.
// - Plans intact restoration when seeking backwards from damaged -> intact, and damage reconstruction
//   when seeking forwards into recorded damage.
// Pure core logic (zero game dependencies).

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/film.h"

namespace gta6d {

// Maximum articulated branch joints supported per recorded plant (matches 64-bit broken_mask).
inline constexpr uint32_t kMaxVegJoints = 64;
// Selective recording radius around moving actors & vehicles (metres).
inline constexpr float kVegInteractRadius = 8.0f;
// Position matching radius when resolving a recorded plant without a persistent map ID (metres).
inline constexpr float kVegMatchRadius = 1.75f;

// Significant movement thresholds for sparse branch-bone capture.
inline constexpr float kVegBranchAngleMin = 0.015f;   // ~0.86 degrees
inline constexpr float kVegBranchShiftMin = 0.008f;   // 8 mm
inline constexpr float kVegBranchAngleStep = 0.025f;  // ~1.4 degrees between kept keys
inline constexpr float kVegBranchShiftStep = 0.012f;  // 12 mm between kept keys

struct VegRecordedDamage {
  double seconds = 0.0;
  bool broken = false;
  uint64_t broken_mask = 0;
};

struct VegRecordedKey {
  double seconds = 0.0;
  std::vector<VegBranchDelta> branches;
};

struct RecordedVegetation {
  uint64_t id = 0;        // persistent 64-bit map id when available, else 0
  uint64_t model = 0;     // 64-bit model hash
  float at[3] = {};       // world position in director axes (stored separately)
  uint16_t joints = 0;    // total branch joint count on this plant
  std::vector<VegRecordedDamage> damage;
  std::vector<VegRecordedKey> keys;

  bool empty() const { return damage.empty() && keys.empty(); }
};

// Raw live snapshot of one active plant's articulated joints (12-float row-major 3x4 matrices).
struct VegLiveFrame {
  uint64_t id = 0;
  uint64_t model = 0;
  float at[3] = {};       // world position in director axes
  bool broken = false;    // object-level broken state (kBroken)
  uint32_t joint_count = 0;
  const float* joints_3x4 = nullptr;  // joint_count * 12 floats (row-major 3x4 delta matrices)
};

// Decomposes a single 12-float row-major 3x4 delta matrix from body->joints (+0x1B0) into a unit
// quaternion (turn[4], w >= 0), shift[3], and broken flag (true when matrix scale < 0.5).
// Returns false if the matrix is corrupt / non-finite / invalid.
bool DecomposeVegJoint(const float m[12], uint16_t bone, VegBranchDelta* out, bool* is_rest = nullptr);

// Composes a VegBranchDelta back into a 12-float row-major 3x4 matrix (all zeros when broken).
void ComposeVegJoint(const VegBranchDelta& d, float out[12]);

// Extracts sparse non-rest branch deltas + per-branch broken bitmask from a live joint array.
// Returns false if the joint array is invalid.
bool ExtractVegBranches(const float* joints_3x4, uint32_t joint_count, std::vector<VegBranchDelta>* out_branches,
                        uint64_t* out_broken_mask);

// Selective, delta-thinned timeline recorder for interactive vegetation.
// Only plants whose branches actually bend or whose damage state changes are emitted by Kept().
class VegetationLog {
 public:
  static constexpr double kMinInterval = 0.05;  // up to 20 Hz while actively bending
  static constexpr size_t kMostPlants = 256;
  static constexpr size_t kMostKeysPerPlant = 4096;

  void Look(double seconds, const VegLiveFrame& live);
  void PruneBefore(double cutoff_s);
  std::vector<RecordedVegetation> Kept() const;
  size_t tracked() const { return plants_.size(); }
  size_t active() const;
  void Clear() { plants_.clear(); }

 private:
  struct Tracked {
    uint64_t key_hash = 0;
    RecordedVegetation rec;
    bool moved_or_damaged = false;
    bool has_last_dmg = false;
    bool last_broken = false;
    uint64_t last_mask = 0;
    bool has_last_pose = false;
    double last_key_s = -1.0;
    std::vector<VegBranchDelta> last_branches;
  };
  std::vector<Tracked> plants_;
};

// Rebases recorded vegetation timestamps so they start at `seconds`.
void StartLater(std::vector<RecordedVegetation>* veg, double seconds);

// Converts recorded vegetation tracks to frame-indexed WorldVegetation entries.
std::vector<WorldVegetation> VegetationOfTake(const std::vector<RecordedVegetation>& veg, int fps, int by);

int VegetationBy(const Shot& shot, const WorldVegetation& veg);
bool HasVegetation(const Shot& shot, const WorldVegetation& veg);
bool VegetationSamePlant(const WorldVegetation& a, const WorldVegetation& b);

// Evaluated vegetation pose & damage state at a fractional frame.
struct VegPoseNow {
  bool active = false;            // true if any branch is displaced/broken or object is damaged
  bool broken = false;            // target object-level broken flag
  uint64_t broken_mask = 0;       // target per-branch broken bitmask
  std::vector<VegBranchDelta> branches;  // smoothly interpolated branch deltas
};

// Evaluates separate damage state and SLERP/LERP interpolated branch transforms at `frame`.
VegPoseNow VegetationAt(const WorldVegetation& veg, double frame);

// Seek-direction damage action planner for playback & scrubbing.
enum class VegDamageAction {
  Hold,           // live state already matches target
  RestoreIntact,  // seeking backwards from damaged -> intact (or less damaged): call FIX_OBJECT_FRAGMENT
  ApplyDamage,    // seeking forwards into recorded damage: break recorded pieces
};

VegDamageAction PlanVegetationDamage(bool live_broken, uint64_t live_mask, bool want_broken, uint64_t want_mask);

// Trims WorldVegetation tracks to [first, end) and shifts frames so `first` becomes 0.
void TrimVegetation(Shot* shot, int first, int end);

// Hex formatting/parsing helpers for 64-bit ids/models/masks.
std::string VegHex64(uint64_t v);
bool ParseVegHex64(const std::string& text, uint64_t* out);

}  // namespace gta6d
