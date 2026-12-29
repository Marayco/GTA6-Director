#pragma once

// Which vehicles have rotors. In GTA VI a rotor turns at its full speed times its engine's, and the plugin sets that for a
// helicopter on its flight (plugin/rotors.h; core/drive_plan.h DriveTrack::RotorSpeed). The engine being on is only
// the least it turns at.

#include <string>

namespace gta6d {

struct Item;

// Whether it has rotors to turn: it flies (core/vehicle_kinds.h VehicleMover::Air) and is no jet.
bool TurnsRotors(const std::string& path);

// Whether the engine of one that is out of the scene at `frame` (core/recorded_scene.h InScene) runs all the same. It would be
// heard from where nobody sees it, before it comes and after it has gone, so it does not: but for one with rotors in the last
// kRotorsStartBefore seconds before a drive brings it in, for blades that stood bent up come down slowly (plugin/rotors.h).
inline constexpr float kRotorsStartBefore = 10.0f;   // half a radian, at 0.05 a second
bool StartsBeforeItComes(const Item& item, double frame, int fps);

}  // namespace gta6d
