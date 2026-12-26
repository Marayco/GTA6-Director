// When the person is told to turn HDR off.

#include "check.h"
#include "core/hdr_picture.h"

using namespace gta6d;

int main() {
  constexpr uint32_t kEightBits = 28;   // DXGI_FORMAT_R8G8B8A8_UNORM, what every picture so far was
  for (const int screen : {-1, 0, 1}) CHECK(!IsHdrPicture(kEightBits, screen) && !IsHdrPicture(87, screen) && !IsHdrPicture(0, screen));
  CHECK(IsHdrPicture(kFormatTenBits, 1) && IsHdrPicture(kFormatTenBits, -1) && !IsHdrPicture(kFormatTenBits, 0));
  CHECK(IsHdrPicture(kFormatHalfFloats, 0) && IsHdrPicture(kFormatHalfFloats, 1));
  CHECK(HdrText("Vodka").find("in Vodka's settings") != std::string::npos);
  CHECK(HdrText("").find("in the launcher's settings") != std::string::npos);
  return test::Finish("hdr_picture_tests");
}
