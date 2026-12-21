#pragma once
#include "core/wheel_sample.h"
#include "plugin/natives.h"
namespace gta6d::wheel_feed {
void Init();
bool Stop();
WheelSample Read(const natives::Entity& car);
void Play(const natives::Entity& car, const WheelSample& sample);
}
