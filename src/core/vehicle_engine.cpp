#include "core/vehicle_engine.h"

#include <algorithm>

#include "core/film.h"
#include "core/vehicle_kinds.h"

namespace gta6d {

bool TurnsRotors(const std::string& path) {
  VehicleKind kind;
  if (!ParseVehicleKind(path, &kind)) return false;
  const VehicleGroup goes_as = GoesAs(kind);
  return MoverOf(kind) == VehicleMover::Air && goes_as != VehicleGroup::Jets && goes_as != VehicleGroup::Planes;
}

bool StartsBeforeItComes(const Item& item, double frame, int fps) {
  if (!TurnsRotors(item.kit)) return false;
  const double before = static_cast<double>(kRotorsStartBefore) * std::max(1, fps);
  return std::any_of(item.drives.begin(), item.drives.end(),
                     [&](const Drive& drive) { return drive.start > frame && drive.start - frame <= before; });
}

}  // namespace gta6d
