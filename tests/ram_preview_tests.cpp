#include "core/ram_preview.h"

#include <cmath>
#include <cstdlib>

#include "check.h"

namespace {

using namespace gta6d;

void Bc1Sizing() {
  CHECK(Bc1ByteSize(960, 540) == 259200u);  // 8x smaller than 960*540*4 RGBA8

  CHECK(Bc1ByteSize(1008, 540) == 272160u);

  // Invalid inputs rejected cleanly.
  CHECK(Bc1ByteSize(100, 102) == 0);
  CHECK(Bc1ByteSize(0, 540) == 0);
}

void EncodeDecodeRoundTripFormats() {
  constexpr uint32_t W = 12, H = 8;
  // Padded row pitch (> W*4) verifies stride handling.
  constexpr size_t Pitch = W * 4 + 32;

  auto test_format = [&](uint32_t fmt) {
    std::vector<uint8_t> surf(Pitch * H, 0xCC);
    std::vector<uint8_t> expected(W * H * 3, 0);
    for (uint32_t y = 0; y < H; ++y) {
      for (uint32_t x = 0; x < W; ++x) {
        uint8_t r = 0, g = 0, b = 0;
        if (x < 4) {
          // Block col 0: uniform solid color (tests fast path & exact R/G/B channel order).
          r = 212;
          g = 108;
          b = 36;
        } else if (x < 8) {
          // Block col 1: anti-correlated orange-fireball -> cool-sky gradient (tests PCA + least-squares).
          const float t = static_cast<float>((x - 4) + y) / 10.0f;
          r = static_cast<uint8_t>(240.0f * (1.0f - t) + 24.0f * t);
          g = static_cast<uint8_t>(140.0f * (1.0f - t) + 88.0f * t);
          b = static_cast<uint8_t>(20.0f * (1.0f - t) + 228.0f * t);
        } else {
          // Block col 2: sharp two-tone edge (crimson vs teal).
          const bool left = (x - 8) < 2;
          r = left ? 228 : 24;
          g = left ? 36 : 196;
          b = left ? 44 : 208;
        }
        expected[(y * W + x) * 3 + 0] = r;
        expected[(y * W + x) * 3 + 1] = g;
        expected[(y * W + x) * 3 + 2] = b;

        uint8_t* p = surf.data() + static_cast<size_t>(y) * Pitch + static_cast<size_t>(x) * 4u;
        if (fmt == kDxgiFormatR8G8B8A8Unorm) {
          p[0] = r;
          p[1] = g;
          p[2] = b;
          p[3] = 255;
        } else if (fmt == kDxgiFormatB8G8R8A8Unorm) {
          p[0] = b;
          p[1] = g;
          p[2] = r;
          p[3] = 255;
        } else if (fmt == kDxgiFormatR10G10B10A2Unorm) {
          const uint32_t r10 = static_cast<uint32_t>(r) << 2;
          const uint32_t g10 = static_cast<uint32_t>(g) << 2;
          const uint32_t b10 = static_cast<uint32_t>(b) << 2;
          const uint32_t v = r10 | (g10 << 10) | (b10 << 20) | (3u << 30);
          p[0] = static_cast<uint8_t>(v & 0xFFu);
          p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
          p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
          p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
        }
      }
    }

    std::vector<uint8_t> bc1;
    CHECK(EncodeBc1FromSurface(surf.data(), Pitch, W, H, fmt, &bc1));
    CHECK(bc1.size() == Bc1ByteSize(W, H));

    std::vector<uint8_t> rgba;
    CHECK(DecodeBc1ToRgba(bc1.data(), bc1.size(), W, H, &rgba));
    CHECK(rgba.size() == W * H * 4);

    double err_sum = 0.0;
    for (uint32_t i = 0; i < W * H; ++i) {
      CHECK(rgba[i * 4 + 3] == 255);
      err_sum += std::abs(static_cast<int>(rgba[i * 4 + 0]) - static_cast<int>(expected[i * 3 + 0]));
      err_sum += std::abs(static_cast<int>(rgba[i * 4 + 1]) - static_cast<int>(expected[i * 3 + 1]));
      err_sum += std::abs(static_cast<int>(rgba[i * 4 + 2]) - static_cast<int>(expected[i * 3 + 2]));
    }
    const double mae = err_sum / static_cast<double>(W * H * 3);
    CHECK(mae < 4.5);
  };

  test_format(kDxgiFormatR8G8B8A8Unorm);
  test_format(kDxgiFormatB8G8R8A8Unorm);
  test_format(kDxgiFormatR10G10B10A2Unorm);

  // Unsupported format (e.g. DXGI_FORMAT_R16G16B16A16_FLOAT = 10) fails cleanly.
  std::vector<uint8_t> dummy(Pitch * H, 0);
  std::vector<uint8_t> bc1;
  CHECK(!EncodeBc1FromSurface(dummy.data(), Pitch, W, H, 10, &bc1));
}

}  // namespace

int main() {
  Bc1Sizing();
  EncodeDecodeRoundTripFormats();
  return test::Finish("ram_preview_tests");
}
