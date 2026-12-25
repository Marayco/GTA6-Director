#pragma once

// The flight's controls handed to a light of the film while the camera stands still (core/light_flight.h). The editor asks
// for them every frame; the flight's step asks here whose they are. "light-flight" in switched-off.txt keeps them the
// camera's.

#include "core/flight_settings.h"
#include "core/light_flight.h"

namespace gta6d::light_hands {

bool Allowed();
// The editor's: what the light was moved by since the last time, and the controls back to the camera.
LightMove Take();
void Let();
// The controls are the light's: nothing of them steers the camera.
bool On();
// The flight's step, on the game's thread: true when the controls are the light's, and then nothing is left of them.
bool Step(FlyInput* input, PadFlight* pad, float* wheel, float seconds, const FlyPose& camera, float fov, float speed,
          const FlightSettings& settings);

}  // namespace gta6d::light_hands
