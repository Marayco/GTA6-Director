// The game's frame made into the pictures the editor saves (core/frame_pixels.h): every shade the same as worked out one by
// one, whatever the format, the row's padding and the threads.

#include <cmath>
#include <cstring>
#include <vector>

#include "check.h"
#include "core/export_settings.h"
#include "core/frame_pixels.h"

using namespace gta6d;

namespace {

uint32_t g_seed = 12345;
uint32_t Random() {
  g_seed = g_seed * 1664525u + 1013904223u;
  return g_seed >> 3 ^ g_seed << 7;
}

struct Made {
  std::vector<uint8_t> bytes;
  FrameBytes frame;
};
Made FrameOf(FrameCoding coding, uint32_t width, uint32_t height) {
  Made made;
  const size_t pitch = (static_cast<size_t>(width) * 4 + 255) / 256 * 256 + 256;
  made.bytes.resize(pitch * height);
  for (uint8_t& b : made.bytes) b = static_cast<uint8_t>(Random());
  made.frame = {made.bytes.data(), pitch, width, height, coding};
  return made;
}

// One pixel as the format has it: its three channels and how many shades one has.
void Channels(const FrameBytes& f, uint32_t x, uint32_t y, uint32_t c[3], double* most) {
  const uint8_t* p = f.data + y * f.row_pitch + static_cast<size_t>(x) * 4;
  if (f.coding == FrameCoding::kRgb10) {
    uint32_t v = 0;
    std::memcpy(&v, p, 4);
    c[0] = v & 1023;
    c[1] = (v >> 10) & 1023;
    c[2] = (v >> 20) & 1023;
    *most = 1023.0;
    return;
  }
  const bool blue_first = f.coding == FrameCoding::kBgra8;
  c[0] = p[blue_first ? 2 : 0];
  c[1] = p[1];
  c[2] = p[blue_first ? 0 : 2];
  *most = 255.0;
}

void TestShades(FrameCoding coding, uint32_t width, uint32_t height) {
  const Made made = FrameOf(coding, width, height);
  std::vector<uint8_t> narrow(static_cast<size_t>(width) * height * 3 + 1, 77);
  std::vector<uint16_t> deep(static_cast<size_t>(width) * height * 3 + 1, 7777);
  Rgb8Of(made.frame, narrow.data());
  Rgb16Of(made.frame, deep.data());
  bool same8 = true, same16 = true;
  double sum[3] = {};
  uint64_t count = 0;
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      uint32_t c[3];
      double most = 0;
      Channels(made.frame, x, y, c, &most);
      const size_t at = (static_cast<size_t>(y) * width + x) * 3;
      for (int i = 0; i < 3; ++i) {
        same8 &= narrow[at + i] == static_cast<uint8_t>(c[i] / most * 255.0 + 0.5);
        same16 &= deep[at + i] == (coding == FrameCoding::kRgb10 ? Widen10(c[i]) : Widen8(static_cast<uint8_t>(c[i])));
      }
      if (y % 2 == 0 && x % 2 == 0 && x + 1 < width) {
        for (int i = 0; i < 3; ++i) sum[i] += c[i] / most;
        ++count;
      }
    }
  }
  CHECK(same8);
  CHECK(same16);
  CHECK(narrow.back() == 77 && deep.back() == 7777);   // nothing past the picture
  float mean[3] = {};
  CHECK(MeanOf(made.frame, mean) == count);
  for (int i = 0; i < 3; ++i) CHECK(count == 0 ? mean[i] == 0 : std::fabs(mean[i] - sum[i] / static_cast<double>(count)) < 1e-6);
}

}  // namespace

int main() {
  for (const FrameCoding coding : {FrameCoding::kRgb10, FrameCoding::kRgba8, FrameCoding::kBgra8}) {
    TestShades(coding, 640, 360);
    TestShades(coding, 333, 257);   // an odd size, its last row and column without a partner
    TestShades(coding, 1, 1);
  }
  return test::Finish("frame_pixels_tests");
}
