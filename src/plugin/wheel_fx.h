#pragma once

// Surface-specific wheel FX, tire marks, ped stains (wetness/sweat/blood/mud), and vehicle dirt
// capture and playback for GTA VI Xbox Series 1.0.2.1 (core/wheel_fx.h).
// Script thread only except Get().

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/film.h"
#include "core/wheel_fx.h"
#include "core/wheel_sample.h"
#include "plugin/natives.h"

namespace gta6d::wheel_fx {

// Probes the 32-bit surface material hash directly beneath `director_at` via
// START_SYNC_LOS_PROBE + GET_SHAPE_TEST_RESULT_INCLUDING_MATERIAL and classifies it into
// Asphalt / Dirt / Sand / Grass / Wet.
WheelSurface ProbeSurface(const float director_at[3], bool* out_wet = nullptr, uint32_t* out_hash = nullptr);

// Reads a ped's live wetness, wet height, sweat, and blood/dirt state (build 1.0.2.1 ECS).
bool ReadPedStains(const natives::Entity& ped, RecordedPedStainSample* out);

// Applies interpolated ped stains/wetness/sweat/blood; clears stale decals on backward scrub.
void ApplyPedStains(int item_id, const natives::Entity& ped, const PedStainKey& want);

// Recording lifecycle.
void BeginRecording();
void TickVehicleRecording(double seconds, int vehicle_key, const natives::Entity& car, const float place[3],
                          const float heading_rad, const WheelSample& wheels, bool burnout, float world_wetness);
void TickPedRecording(double seconds, int ped_key, const natives::Entity& ped);
void PruneBefore(double cutoff_s);
void SnapshotRecording(double from_s, std::vector<RecordedWheelFx>* fx_out, std::vector<RecordedPedStains>* ped_out,
                       std::vector<RecordedVehicleDirt>* dirt_out);
void EndRecording(std::vector<RecordedWheelFx>* fx_out, std::vector<RecordedPedStains>* ped_out,
                  std::vector<RecordedVehicleDirt>* dirt_out);

// Playback, scrubbing, slow-mo & export.
struct LiveVehicleRef {
  int item_id = 0;
  natives::Entity entity;
  float pos[3] = {};
  float vel[3] = {};
  float heading = 0.0f;
  bool burnout = false;
  WheelSample wheels{};
};
struct LiveActorRef {
  int item_id = 0;
  natives::Entity ped;
};
void Keep(const Shot& shot, double frame, float world_wetness, const std::vector<LiveVehicleRef>& live_vehicles,
          const std::vector<LiveActorRef>& live_actors);
void GiveBack();

// Diagnostic helpers for the `wheelfx` pipe command.
bool TestSurfaceEffect(WheelSurface surface, const float director_at[3], bool wet, std::string* info);
void ClearTestEffects();

struct State {
  bool recording = false;
  size_t rec_wheel_events = 0;
  size_t active_emitters = 0;
  size_t active_decals = 0;
  uint64_t decal_rewinds = 0;
  uint64_t ped_clears = 0;
  uint64_t legacy_fallbacks = 0;
};
State Get();

}  // namespace gta6d::wheel_fx
