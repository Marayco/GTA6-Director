#include "core/portrait.h"

#include <cmath>

#include "check.h"

#define CHECK_EQ(a, b) CHECK((a) == (b))
#define CHECK_NEAR(a, b, e) CHECK(std::fabs((a) - (b)) <= (e))

using namespace gta6d;

namespace {

void CellsLieInsideTheSheetAndApart() {
  CHECK(kPortraitColumns * kPortraitWidth <= kPortraitSheetWidth);
  CHECK(kPortraitRows * kPortraitHeight <= kPortraitSheetHeight);
  CHECK_EQ(kPortraitCells, kPortraitColumns * kPortraitRows);
  int x = -1, y = -1;
  CHECK(PortraitCellOrigin(0, &x, &y));
  CHECK_EQ(x, 0);
  CHECK_EQ(y, 0);
  CHECK(PortraitCellOrigin(kPortraitColumns, &x, &y));
  CHECK_EQ(x, 0);
  CHECK_EQ(y, kPortraitHeight);
  CHECK(PortraitCellOrigin(kPortraitCells - 1, &x, &y));
  CHECK_EQ(x, (kPortraitColumns - 1) * kPortraitWidth);
  CHECK_EQ(y, (kPortraitRows - 1) * kPortraitHeight);
  CHECK(!PortraitCellOrigin(-1, &x, &y));
  CHECK(!PortraitCellOrigin(kPortraitCells, &x, &y));

  float uv0[2], uv1[2];
  CHECK(PortraitCell(1, uv0, uv1));
  CHECK_NEAR(uv0[0], static_cast<float>(kPortraitWidth) / kPortraitSheetWidth, 1e-6f);
  CHECK_NEAR(uv0[1], 0.0f, 1e-6f);
  CHECK_NEAR(uv1[0], 2.0f * kPortraitWidth / kPortraitSheetWidth, 1e-6f);
  CHECK_NEAR(uv1[1], static_cast<float>(kPortraitHeight) / kPortraitSheetHeight, 1e-6f);
  CHECK(!PortraitCell(kPortraitCells, uv0, uv1));
}

}  // namespace

int main() {
  CellsLieInsideTheSheetAndApart();
  return test::Finish("portrait_tests");
}
