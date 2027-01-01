#pragma once

// A vehicle's front wheels turned by the film: SET_VEHICLE_STEER_BIAS (0x1611B03C7B2551EE; ViceHook's table measures
// its arguments as the vehicle's two cells and a float) posts the vehicle's "steering" input (0x74D5E091, the key
// VISE's notes give for it). In build 1.0.2.1 the native finds the vehicle's control-input block from its ECS handle
// (the game's routine at 0x04EC2D10) and hands it on without asking whether there is one: a vehicle without the
// block faults inside the game (VISE saw that fault from the steering reader, at +0x1C of a null block). So the
// block is looked up here first, with the same routine, and a vehicle without one is not steered. Both routines'
// first bytes are checked once; a fault switches steering off until the plugin is loaded again.

#include <string>

#include "core/health.h"
#include "plugin/natives.h"

namespace gta6d::steering {

// On the script thread: posts the steering input, -1 (full right) to +1 (full left) as the game takes it. False
// when it was not posted, with the reason.
bool Set(const natives::Entity& vehicle, float steer, std::string* why = nullptr);

// On the script thread: the steering the game has the vehicle at (0x44C7D18B3358FD04, VISE's
// _GET_VEHICLE_STEERING_ANGLE, read from the same block: asked only when the block is there). False when unread.
bool Read(const natives::Entity& vehicle, float* steer);

// Renew the playback vehicle's short-lived pedal channels on the script tick.
bool Pedals(const natives::Entity& vehicle, float throttle, float brake);
bool SpinTires(const natives::Entity& vehicle, bool brake = true);

// How it stands, for plugin/health.h: from any thread, and nothing is tried by it.
health::Part Health();

}  // namespace gta6d::steering
