#pragma once

// How the free camera flies for this person: how fast, how the mouse and a controller turn it. Kept in settings.json as
// "flight".

#include "core/gamepad.h"
#include "core/json.h"

namespace gta6d {

struct FlightSettings {
  float speed = 6.0f;          // metres a second, as minus and plus leave it
  float mouse = 1.0f;          // times the mouse's usual way
  bool invert_mouse = false;   // pushing the mouse away looks down
  bool gentle = false;         // the camera starts and stops softly (core/fly_camera.h GlideMotion)
  PadSettings pad;

  bool operator==(const FlightSettings& o) const {
    return speed == o.speed && mouse == o.mouse && invert_mouse == o.invert_mouse && gentle == o.gentle && pad == o.pad;
  }
  bool operator!=(const FlightSettings& o) const { return !(*this == o); }
};
inline constexpr float kFlySpeedLeast = 0.1f, kFlySpeedMost = 400.0f;
inline constexpr float kMouseLeast = 0.1f, kMouseMost = 5.0f;

json::Value FlightSettingsValue(const FlightSettings& settings);
// What the value does not say, or says in a way that cannot be read, stays as it is; numbers are brought into range.
void ReadFlightSettings(const json::Value& value, FlightSettings* settings);

}  // namespace gta6d
