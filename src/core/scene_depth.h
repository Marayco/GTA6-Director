#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gta6d {

// Whether the camera's depth is looked for behind a picture of that size: from 16:10, to a few pixels, to 4:1, which is a
// 32:9 screen less a title bar and a taskbar. Narrower ones are as square as a shadow map.
inline bool PictureShapeTaken(uint64_t width, uint32_t height) {
  const int64_t w = static_cast<int64_t>(width), h = static_cast<int64_t>(height);
  return (w + 16) * 10 >= h * 16 && w <= h * 4;
}

// Whether a target of that size is the camera's behind a picture of the other: both sides at one share of the picture's,
// each rounded up to the sixteen pixels the game renders in (two thirds of 2560 x 1440 are 1712 x 960). One with a power
// of two either way is a shadow map, which has the shape of a picture twice as wide as high: the camera's only if the
// picture itself is of that size.
inline bool RenderedFor(uint64_t width, uint32_t height, uint64_t picture_width, uint32_t picture_height) {
  if (!width || !height || width > picture_width || height > picture_height) return false;
  if (width == picture_width && height == picture_height) return true;
  if (!(width & (width - 1)) && !(height & (height - 1))) return false;
  const int64_t off = static_cast<int64_t>(width) * picture_height - static_cast<int64_t>(picture_width) * height;
  return off > -16 * static_cast<int64_t>(picture_width) && off < 16 * static_cast<int64_t>(picture_height);
}

// A depth of a size that is taken: up to an 8K picture's own. Not below 800 x 450: a half-size copy of the depth has its
// shape too, and at 1920 x 1080 two thirds drawn it would be 640 x 360.
inline constexpr uint32_t kLeastDepthWidth = 800, kLeastDepthHeight = 450;
inline constexpr uint32_t kMostDepthWidth = 7680, kMostDepthHeight = 4320;
inline bool DepthTooSmall(uint64_t width, uint32_t height) { return width < kLeastDepthWidth || height < kLeastDepthHeight; }
inline bool DepthSizeTaken(uint64_t width, uint32_t height) {
  return !DepthTooSmall(width, height) && width <= kMostDepthWidth && height <= kMostDepthHeight;
}

// Whether a depth of another size takes the place of the one in use, whose size last came so many presents ago. A wider
// one does at once, so of two sizes in one frame the finer is kept. A narrower one waits until the other stays away.
inline bool TakesOver(uint64_t width, uint64_t width_in_use, uint64_t presents_ago) {
  return width > width_in_use || presents_ago > 30;
}

// Whether a depth that was asked for at `asked` (0: none is) should have come by now. The first copy comes a few frames
// later. `rendered`: when the picture last had one, 0 for never. All in milliseconds.
inline constexpr uint64_t kDepthComesMs = 1500;
inline bool DepthIsLate(uint64_t now, uint64_t asked, uint64_t rendered) {
  return asked != 0 && now > std::max(asked, rendered) + kDepthComesMs;
}

struct DepthRange {
  float near_plane = 0, far_plane = 0;
  int inverted = 2;

  bool Valid() const {
    return near_plane > 0 && far_plane > near_plane && std::isfinite(far_plane) && (inverted == 0 || inverted == 1);
  }

  // Perspective hardware depth, measured along the view axis in metres.
  float Metres(float raw) const {
    if (!Valid() || !(raw >= 0 && raw <= 1)) return -1;
    const float near_weight = inverted ? raw : 1 - raw;
    return 1 / (near_weight / near_plane + (1 - near_weight) / far_plane);
  }
  uint8_t Preview(float raw) const {
    const float distance = Metres(raw);
    if (distance < 0 || raw == (inverted ? 0 : 1)) return 0;
    return static_cast<uint8_t>(std::clamp(255.0f / (1 + distance * 0.08f), 0.f, 255.f));
  }
};

}  // namespace gta6d
