#include "core/portrait.h"

namespace gta6d {

bool PortraitCellOrigin(int cell, int* x, int* y) {
  if (cell < 0 || cell >= kPortraitCells) return false;
  *x = (cell % kPortraitColumns) * kPortraitWidth;
  *y = (cell / kPortraitColumns) * kPortraitHeight;
  return true;
}

bool PortraitCell(int cell, float uv0[2], float uv1[2]) {
  int x = 0, y = 0;
  if (!PortraitCellOrigin(cell, &x, &y)) return false;
  uv0[0] = static_cast<float>(x) / kPortraitSheetWidth;
  uv0[1] = static_cast<float>(y) / kPortraitSheetHeight;
  uv1[0] = static_cast<float>(x + kPortraitWidth) / kPortraitSheetWidth;
  uv1[1] = static_cast<float>(y + kPortraitHeight) / kPortraitSheetHeight;
  return true;
}

bool VehiclePreviewCellOrigin(int cell, int* x, int* y) {
  if (cell < 0 || cell >= kVehiclePreviewCells) return false;
  *x = (cell % kVehiclePreviewColumns) * kVehiclePreviewWidth;
  *y = (cell / kVehiclePreviewColumns) * kVehiclePreviewHeight;
  return true;
}

}  // namespace gta6d
