#include "core/vehicle_engine.h"

#include "core/vehicle_kinds.h"

namespace gta6d {

bool TurnsRotors(const std::string& path) {
  VehicleKind kind;
  if (!ParseVehicleKind(path, &kind)) return false;
  return MoverOf(kind) == VehicleMover::Air && kind.group != VehicleGroup::Jets && kind.group != VehicleGroup::Planes;
}

}  // namespace gta6d
