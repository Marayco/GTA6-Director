#pragma once

// The actors' catalog, "Select your actor": the portraits live side by side in one sheet (a texture
// the editor draws its cards from).

namespace gta6d {

constexpr int kPortraitWidth = 160;        // one portrait, in pixels
constexpr int kPortraitHeight = 200;
constexpr int kPortraitColumns = 6;        // the sheet's cells
constexpr int kPortraitRows = 5;
constexpr int kPortraitCells = kPortraitColumns * kPortraitRows;
constexpr int kPortraitSheetWidth = 1024;
constexpr int kPortraitSheetHeight = 1024;

// Landscape studio previews for the vehicle picker (4 x 7 = 28 cells in a 1024x1024 sheet).
constexpr int kVehiclePreviewWidth = 240;
constexpr int kVehiclePreviewHeight = 135;
constexpr int kVehiclePreviewColumns = 4;
constexpr int kVehiclePreviewRows = 7;
constexpr int kVehiclePreviewCells = kVehiclePreviewColumns * kVehiclePreviewRows;
constexpr int kVehiclePreviewSheetWidth = 1024;
constexpr int kVehiclePreviewSheetHeight = 1024;

// Where cell `cell` begins in the sheet, in pixels. False when there is no such cell.
bool PortraitCellOrigin(int cell, int* x, int* y);
// The cell in the sheet's texture coordinates, top left and bottom right.
bool PortraitCell(int cell, float uv0[2], float uv1[2]);
bool VehiclePreviewCellOrigin(int cell, int* x, int* y);

}  // namespace gta6d
