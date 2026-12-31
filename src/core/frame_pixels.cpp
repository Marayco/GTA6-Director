#include "core/frame_pixels.h"

#include <array>
#include <cstring>
#include <mutex>

#include "core/export_settings.h"
#include "core/over_rows.h"

namespace gta6d {
namespace {

uint32_t Word(const uint8_t* row, uint32_t x) {
  uint32_t v = 0;
  std::memcpy(&v, row + static_cast<size_t>(x) * 4, 4);
  return v;
}

// Each of the 1024 shades of a 10-bit channel, as `made` has it.
template <typename T, typename Made>
std::array<T, 1024> Shades(Made made) {
  std::array<T, 1024> table{};
  for (uint32_t v = 0; v < 1024; ++v) table[v] = made(v);
  return table;
}

// `to(row, first value of the row out)` for every row, shared out.
template <typename T, typename Row>
void EachRow(const FrameBytes& frame, T* out, Row to) {
  OverRows(frame.height, [&](uint32_t first, uint32_t last) {
    for (uint32_t y = first; y < last; ++y) to(frame.data + static_cast<size_t>(y) * frame.row_pitch, out + static_cast<size_t>(y) * frame.width * 3);
  });
}

}  // namespace

void Rgb8Of(const FrameBytes& frame, uint8_t* out) {
  if (frame.coding == FrameCoding::kRgb10) {
    static const std::array<uint8_t, 1024> shade = Shades<uint8_t>([](uint32_t v) { return static_cast<uint8_t>(v / 1023.0 * 255.0 + 0.5); });
    EachRow(frame, out, [&](const uint8_t* row, uint8_t* to) {
      for (uint32_t x = 0; x < frame.width; ++x, to += 3) {
        const uint32_t v = Word(row, x);
        to[0] = shade[v & 1023];
        to[1] = shade[(v >> 10) & 1023];
        to[2] = shade[(v >> 20) & 1023];
      }
    });
    return;
  }
  const int red = frame.coding == FrameCoding::kBgra8 ? 2 : 0;
  EachRow(frame, out, [&](const uint8_t* row, uint8_t* to) {
    for (uint32_t x = 0; x < frame.width; ++x, to += 3, row += 4) {
      to[0] = row[red];
      to[1] = row[1];
      to[2] = row[2 - red];
    }
  });
}

void Rgb16Of(const FrameBytes& frame, uint16_t* out) {
  if (frame.coding == FrameCoding::kRgb10) {
    static const std::array<uint16_t, 1024> shade = Shades<uint16_t>([](uint32_t v) { return Widen10(v); });
    EachRow(frame, out, [&](const uint8_t* row, uint16_t* to) {
      for (uint32_t x = 0; x < frame.width; ++x, to += 3) {
        const uint32_t v = Word(row, x);
        to[0] = shade[v & 1023];
        to[1] = shade[(v >> 10) & 1023];
        to[2] = shade[(v >> 20) & 1023];
      }
    });
    return;
  }
  const int red = frame.coding == FrameCoding::kBgra8 ? 2 : 0;
  EachRow(frame, out, [&](const uint8_t* row, uint16_t* to) {
    for (uint32_t x = 0; x < frame.width; ++x, to += 3, row += 4) {
      to[0] = Widen8(row[red]);
      to[1] = Widen8(row[1]);
      to[2] = Widen8(row[2 - red]);
    }
  });
}

uint64_t MeanOf(const FrameBytes& frame, float mean[3]) {
  // Whole shades are added up, so the threads' parts give the same sum in any order.
  uint64_t sum[3] = {};
  uint64_t count = 0;
  std::mutex mutex;
  const int red = frame.coding == FrameCoding::kBgra8 ? 2 : 0;
  OverRows((frame.height + 1) / 2, [&](uint32_t first, uint32_t last) {
    uint64_t mine[3] = {}, n = 0;
    for (uint32_t half = first; half < last; ++half) {
      const uint8_t* row = frame.data + static_cast<size_t>(half) * 2 * frame.row_pitch;
      for (uint32_t x = 0; x + 1 < frame.width; x += 2, ++n) {
        if (frame.coding == FrameCoding::kRgb10) {
          const uint32_t v = Word(row, x);
          mine[0] += v & 1023;
          mine[1] += (v >> 10) & 1023;
          mine[2] += (v >> 20) & 1023;
        } else {
          const uint8_t* p = row + static_cast<size_t>(x) * 4;
          mine[0] += p[red];
          mine[1] += p[1];
          mine[2] += p[2 - red];
        }
      }
    }
    std::lock_guard<std::mutex> lock(mutex);
    for (int i = 0; i < 3; ++i) sum[i] += mine[i];
    count += n;
  });
  const double whole = (frame.coding == FrameCoding::kRgb10 ? 1023.0 : 255.0) * static_cast<double>(count);
  for (int i = 0; i < 3; ++i) mean[i] = count ? static_cast<float>(static_cast<double>(sum[i]) / whole) : 0.0f;
  return count;
}

}  // namespace gta6d
