#pragma once

// Which vehicles have rotors. In GTA VI a rotor turns at its full speed times its engine's, and the plugin sets that for a
// helicopter on its flight (plugin/rotors.h; core/drive_plan.h DriveTrack::RotorSpeed). The engine being on is only
// the least it turns at.

#include <string>

namespace gta6d {

// Whether it has rotors to turn: it flies (core/vehicle_kinds.h VehicleMover::Air) and is no jet.
bool TurnsRotors(const std::string& path);

}  // namespace gta6d
