#pragma once
#include "core/wheel_sample.h"
#include "plugin/natives.h"
namespace gta6d::wheel_feed {
void Init();
bool Stop();
WheelSample Read(const natives::Entity& car);
void Play(const natives::Entity& car, const WheelSample& sample);
// Directly drives every wheel's visual spin angle and physics angular velocity on any vehicle
// (player, NPC, mission vehicle, playback, slow-mo, or scrubbing). When `recorded` and `angles`
// are non-null, per-wheel recorded angular velocities/angles are applied (e.g. burnouts);
// otherwise `slip` turns the rear ones on over that, and cumulative forward `travel` (metres) and `speed` (m/s) roll every wheel by its radius.
bool Spin(const natives::Entity& car, float travel, float speed, const WheelSample* recorded = nullptr,
          const float* angles = nullptr, const WheelSlip* slip = nullptr);
// `car wheels <calls>`: that many of the next calls of Spin go into the log, with what the first wheel had before and after.
void Watch(int calls);
}
