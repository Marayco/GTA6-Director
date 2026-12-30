#pragma once

// Records and replays loose mission/cutscene script props and ElevatorManager cabs as time-sampled
// ThingWay paths (core/thing_ways.h).
//
// TickRecording(), Keep(), Clear(), and Owns() run on the game's script thread. BeginRecording()
// and EndRecording() are safe to call from any thread.

#include <vector>

#include "core/film.h"
#include "core/thing_ways.h"
#include "plugin/natives.h"

namespace gta6d::thing_ways {

// Recorder.
void BeginRecording();
void TickRecording(double seconds, const float at[3]);
std::vector<ThingWay> EndRecording(double seconds, int fps);

// Player (script thread).
void Keep(const Shot& shot, double moment, int fps, const float camera[3]);
struct ActiveProp {
  natives::Entity entity;
  uint64_t model = 0;
  float at[3] = {};
};
void ActiveProps(std::vector<ActiveProp>* out);
void Clear();
bool Owns(const natives::Entity& entity);

}  // namespace gta6d::thing_ways
