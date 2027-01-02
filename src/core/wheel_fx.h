#pragma once

// Tire marks, surface-specific wheel particle effects, character stains (wetness, sweat, blood,
// mud/dirt), and vehicle dirt/mud tracks.
// - Captures timestamped wheel FX & skid-mark events with positions, surface materials, RGB tint,
//   and slip parameters.
// - Derives wheel slip from recorded vehicle velocity, heading, wheel radius, and rotational speed
//   as a backward-compatible fallback for older recordings.
// - Supports asphalt, dirt, sand, grass, and wet surfaces.
// - Tracks stamped world decals so backward scrubbing removes stale decals and cleanly recreates
//   decals up to the new playhead.
// Pure core logic (zero game dependencies).

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_set>
#include <vector>

#include "core/film.h"

namespace gta6d {

// Maps a 32-bit RAGE physics material hash + wetness/water flags to a WheelSurface category.
WheelSurface ClassifySurfaceMaterial(uint32_t material_hash, bool wet_ground = false, bool in_water = false);

const char* WheelSurfaceName(WheelSurface surface);
bool ParseWheelSurface(const std::string& name, WheelSurface* out);

// Returns the verified GTA VI 1.0.2.1 `core` PTFX effect name for a wheel on `surface`.
const char* WheelPtfxForSurface(WheelSurface surface, bool burnout, bool wet);

// Default particle RGB tint for a surface when no custom tire smoke color is set.
void DefaultWheelColor(WheelSurface surface, bool wet, uint8_t out_rgb[3]);

// Physics-based wheel slip derivation (used both during capture and as backward-compatible
// fallback for older recordings without explicit wheel_fx events).
struct DerivedWheelSlip {
  float forward_speed = 0.0f;      // m/s along vehicle heading
  float lateral_speed = 0.0f;      // m/s perpendicular to heading
  float longitudinal_slip = 0.0f;  // 0..1 from |omega * r - v_fwd|
  float lateral_slip = 0.0f;       // 0..1 from drift / sideways slide
  float combined_slip = 0.0f;      // 0..1 overall effect strength
  float ptfx_scale = 0.0f;         // recommended PTFX scale
  float skid_alpha = 0.0f;         // recommended skid-mark opacity (0..1)
  bool burnout = false;            // stationary / low-speed high-omega wheelspin
  bool active = false;             // true when wheel should emit FX / skid marks
};

DerivedWheelSlip DeriveWheelSlip(const float velocity_xyz[3], float heading_rad, float wheel_radius, float wheel_omega,
                                 bool recorded_burnout, WheelSurface surface, bool wet = false);

// Recorded wheel FX event on the recording clock (seconds).
struct RecordedWheelFxEvent {
  double seconds = 0.0;
  uint8_t wheel = 0;
  WheelSurface surface = WheelSurface::Asphalt;
  float at[3] = {};
  float heading = 0.0f;
  float slip = 0.0f;
  float scale = 1.0f;
  float skid_width = 0.28f;
  float skid_alpha = 0.0f;
  uint8_t color[3] = {235, 235, 235};
  bool burnout = false;
  bool wet = false;
};

struct RecordedWheelFx {
  int vehicle_key = 0;  // 0 = player's primary car, else tracked Other key
  std::vector<RecordedWheelFxEvent> events;
  bool empty() const { return events.empty(); }
};

// Recorded ped stain / wetness / sweat / blood / dirt sample on the recording clock.
struct RecordedPedStainSample {
  double seconds = 0.0;
  float wetness = 0.0f;     // 0..1
  float wet_height = 0.0f;  // metres
  float sweat = 0.0f;       // 0..1
  float blood = 0.0f;       // 0..1
  float dirt = 0.0f;        // 0..1
  uint32_t zone_mask = 0;
};

struct RecordedPedStains {
  int ped_key = 0;  // 0 = player character, else tracked Other key
  std::vector<RecordedPedStainSample> samples;
  bool empty() const { return samples.empty(); }
};

// Recorded vehicle dirt / mud / blood sample on the recording clock.
struct RecordedVehicleDirtSample {
  double seconds = 0.0;
  float dirt = 0.0f;   // 0..15
  float mud = 0.0f;    // 0..1
  float blood = 0.0f;  // 0..1
};

struct RecordedVehicleDirt {
  int vehicle_key = 0;
  std::vector<RecordedVehicleDirtSample> samples;
  bool empty() const { return samples.empty(); }
};

// Delta-thinned timeline recorder for wheel FX events (~15 Hz per active slipping wheel).
class WheelFxLog {
 public:
  static constexpr double kMinInterval = 0.065;
  static constexpr size_t kMostEvents = 24000;

  void Add(int vehicle_key, const RecordedWheelFxEvent& ev);
  void PruneBefore(double cutoff_s);
  std::vector<RecordedWheelFx> Kept() const;
  size_t count() const;
  void Clear() { tracks_.clear(); }

 private:
  struct Track {
    int vehicle_key = 0;
    double last_s[4] = {-1.0, -1.0, -1.0, -1.0};
    std::vector<RecordedWheelFxEvent> events;
  };
  std::vector<Track> tracks_;
};

// Delta-thinned recorder for ped stains/wetness/sweat/blood.
class PedStainLog {
 public:
  static constexpr double kMinInterval = 0.15;
  static constexpr size_t kMostSamples = 8000;

  void Look(int ped_key, const RecordedPedStainSample& s);
  void PruneBefore(double cutoff_s);
  std::vector<RecordedPedStains> Kept() const;
  void Clear() { tracks_.clear(); }

 private:
  std::vector<RecordedPedStains> tracks_;
};

// Delta-thinned recorder for vehicle dirt/mud/blood.
class VehicleDirtLog {
 public:
  static constexpr double kMinInterval = 0.25;
  static constexpr size_t kMostSamples = 4000;

  void Look(int vehicle_key, const RecordedVehicleDirtSample& s);
  void PruneBefore(double cutoff_s);
  std::vector<RecordedVehicleDirt> Kept() const;
  void Clear() { tracks_.clear(); }

 private:
  std::vector<RecordedVehicleDirt> tracks_;
};

// Rebase helpers.
void StartLater(std::vector<RecordedWheelFx>* fx, double seconds);
void StartLater(std::vector<RecordedPedStains>* stains, double seconds);
void StartLater(std::vector<RecordedVehicleDirt>* dirt, double seconds);

// Convert recorded tracks to frame-indexed shot tracks.
std::vector<WorldWheelFx> WheelFxOfTake(const std::vector<RecordedWheelFx>& fx, int fps, int by, int default_item = 0);
std::vector<WorldPedStains> PedStainsOfTake(const std::vector<RecordedPedStains>& stains, int fps, int by, int default_item = 0);
std::vector<WorldVehicleDirt> VehicleDirtOfTake(const std::vector<RecordedVehicleDirt>& dirt, int fps, int by, int default_item = 0);

bool HasWheelFx(const Shot& shot, const WorldWheelFx& fx);
bool HasPedStains(const Shot& shot, const WorldPedStains& stains);
bool HasVehicleDirt(const Shot& shot, const WorldVehicleDirt& dirt);

// Playback evaluation & interpolation.
std::vector<WheelFxEvent> WheelFxActiveAt(const WorldWheelFx& fx, double frame, double window_frames = 3.0);
PedStainKey PedStainsAt(const WorldPedStains& stains, double frame);
VehicleDirtKey VehicleDirtAt(const WorldVehicleDirt& dirt, double frame);

// Returns true when seeking backwards from stained/bloody/wet -> cleaner state, signaling that
// ped blood/mud/wetness decals should be cleared before applying the target state.
bool PedStainsNeedClear(const PedStainKey& prev, const PedStainKey& want);
bool VehicleDirtNeedsWash(const VehicleDirtKey& prev, const VehicleDirtKey& want);

// Backward-scrub decal lifecycle tracker: records every stamped skid/blood decal with its frame
// and world coordinate; when the playhead scrubs backwards, reports exact stale decals & clear zones
// so the plugin removes them cleanly and re-stamps up to the new playhead.
struct DecalStamp {
  double frame = 0.0;
  uint64_t key = 0;
  float at[3] = {};
  float radius = 1.0f;
  int handle = 0;
};

struct ClearZone {
  float at[3] = {};
  float radius = 1.5f;
};

class DecalRewindTracker {
 public:
  bool HasStamp(uint64_t key) const;
  void RecordStamp(const DecalStamp& stamp);
  // Call each tick with the current playhead frame. When `frame < last_frame - 1e-4`, populates
  // `removed_handles` and deduplicated `clear_zones` for all stamps placed after `frame`, removes
  // them from active tracking, and returns true.
  bool Step(double frame, std::vector<int>* removed_handles, std::vector<ClearZone>* clear_zones);
  size_t active_count() const { return stamps_.size(); }
  void Clear() {
    stamps_.clear();
    stamp_keys_.clear();
    has_last_ = false;
    last_frame_ = 0.0;
  }

 private:
  std::deque<DecalStamp> stamps_;
  std::unordered_set<uint64_t> stamp_keys_;
  bool has_last_ = false;
  double last_frame_ = 0.0;
};

// Trims wheel_fx, ped_stains, and vehicle_dirt tracks to [first, end) and shifts frames so `first` becomes 0.
void TrimWheelFxAndStains(Shot* shot, int first, int end);

}  // namespace gta6d
