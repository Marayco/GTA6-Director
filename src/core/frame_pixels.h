#pragma once

// The game's frame as it is copied back from the card, made into the pictures the editor saves: 8 or 16 bits a channel, red,
// green, blue, rows without the padding. An export asks for one for every picture on the thread the game presents on, 25 MB of
// it in 4K, so the format is looked at once and not for every pixel, a shade is looked up and not worked out, and the rows are
// shared out (core/over_rows.h).

#include <cstddef>
#include <cstdint>

namespace gta6d {

enum class FrameCoding { kRgb10, kRgba8, kBgra8 };   // R10G10B10A2, R8G8B8A8, B8G8R8A8

struct FrameBytes {
  const uint8_t* data = nullptr;
  size_t row_pitch = 0;   // bytes from one row to the next
  uint32_t width = 0, height = 0;
  FrameCoding coding = FrameCoding::kRgba8;
};

// `out`: width x height x 3 values. The picture's own shades: no colour space is converted.
void Rgb8Of(const FrameBytes& frame, uint8_t* out);
// The same with nothing rounded away (core/export_settings.h Widen10, Widen8).
void Rgb16Of(const FrameBytes& frame, uint16_t* out);

// Red, green and blue, 0 to 1, over every other pixel of every other row; their number.
uint64_t MeanOf(const FrameBytes& frame, float mean[3]);

}  // namespace gta6d
