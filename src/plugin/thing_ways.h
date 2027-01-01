#pragma once

// Records and replays loose mission/cutscene script props and ElevatorManager cabs as time-sampled
// ThingWay paths (core/thing_ways.h).
//
// TickRecording(), Keep(), Clear(), and Owns() run on the game's script thread. BeginRecording()
// and EndRecording() are safe to call from any thread.

#include <array>
#include <vector>

#include "core/film.h"
#include "core/thing_ways.h"
#include "core/world_things.h"
#include "plugin/natives.h"

namespace gta6d::thing_ways {

// Recorder.
void BeginRecording();
// `who`: the people, and the explosions of the last seconds. `cut`: the picture cut in this tick.
void TickRecording(double seconds, const float at[3], const std::vector<ThingPasser>& who, bool cut = false);
std::vector<ThingWay> SnapshotRecording(double seconds, int fps);
std::vector<ThingWay> EndRecording(double seconds, int fps);

// Player (script thread).
void Keep(const Shot& shot, double moment, int fps, const float camera[3]);
struct ActiveProp {
  natives::Entity entity;
  uint64_t model = 0;
  float at[3] = {};
  double seconds = 0;   // of its recording (core/thing_ways.h ThingWaySeconds)
};
void ActiveProps(std::vector<ActiveProp>* out);
void ActiveElevatorCabs(std::vector<std::array<float, 3>>* out);
struct LiveElevatorCab {
  uint32_t number = 0;
  uint32_t elev_id = 0;
  uint64_t model = 0;
  float at[3] = {};
  bool shown = false;
};
void LiveElevatorCabs(std::vector<LiveElevatorCab>* out);
void Clear();
bool Owns(const natives::Entity& entity);

}  // namespace gta6d::thing_ways
