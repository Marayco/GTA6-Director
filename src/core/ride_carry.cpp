#include "core/ride_carry.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <utility>

#include "core/drive_plan.h"
#include "core/vehicle_cue.h"

namespace gta6d {
namespace {

const Item* ItemOf(const Shot& shot, int id, ItemKind kind) {
  const auto at = std::find_if(shot.items.begin(), shot.items.end(), [&](const Item& item) { return item.id == id && item.kind == kind; });
  return at == shot.items.end() ? nullptr : &*at;
}

// A vehicle has one recorded drive: a recording takes the place of all it had. Null for none.
const Drive* RecordedOf(const std::vector<Drive>& drives) {
  const auto at = std::find_if(drives.begin(), drives.end(), [](const Drive& drive) { return !drive.take.empty(); });
  return at == drives.end() ? nullptr : &*at;
}

int EndOf(const Item& vehicle, const Drive& drive, int fps) {
  return drive.start + DriveTimes(vehicle, fps)[static_cast<size_t>(&drive - vehicle.drives.data())].frames;
}

}  // namespace

std::vector<VehicleCue> CarryRideCues(const Item& vehicle, const std::vector<Drive>& now, int fps) {
  const Drive *had = RecordedOf(vehicle.drives), *has = RecordedOf(now);
  std::vector<VehicleCue> cues;
  if (!had) return vehicle.cues;
  const int end = EndOf(vehicle, *had, fps);
  const int blown = had->blown < 0 ? -1 : had->start + static_cast<int>(std::lround(had->blown * static_cast<float>(fps)));
  for (VehicleCue cue : vehicle.cues) {
    const bool its = had->blown >= 0 && std::abs(cue.frame - blown) <= 1;
    if (!has && its) continue;
    if (has && (its || (cue.frame >= had->start && cue.frame <= end))) cue.frame += has->start - had->start;
    cues.push_back(cue);
  }
  SettleVehicleCues(&cues);
  return cues;
}

void CarryRideCues(Document* doc, int vehicle, const std::vector<Drive>& now, const char* label, const char* gesture) {
  const Item *was = ItemOf(doc->ShotBefore(gesture), vehicle, ItemKind::Vehicle), *is = ItemOf(doc->shot(), vehicle, ItemKind::Vehicle);
  if (!was || !is) return;
  std::vector<VehicleCue> cues = CarryRideCues(*was, now, std::max(1, doc->film().fps));
  if (!(cues == is->cues)) doc->EditItem(vehicle, label, gesture)->cues = std::move(cues);
}

}  // namespace gta6d
