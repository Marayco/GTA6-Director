#pragma once

// BC1 (DXT1) pictures (core layer: zero game, D3D12, or ImGui dependencies).

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace gta6d {

inline constexpr size_t kDefaultRamPreviewBudgetBytes = 384ull * 1024ull * 1024ull;  // 384 MiB (~1,475 BC1 frames at 540p)

// DXGI_FORMAT values supported by EncodeBc1FromSurface without pulling <dxgiformat.h> into core/.
inline constexpr uint32_t kDxgiFormatR10G10B10A2Unorm = 24;
inline constexpr uint32_t kDxgiFormatR8G8B8A8Unorm = 28;
inline constexpr uint32_t kDxgiFormatR8G8B8A8UnormSrgb = 29;
inline constexpr uint32_t kDxgiFormatB8G8R8A8Unorm = 87;
inline constexpr uint32_t kDxgiFormatB8G8R8A8UnormSrgb = 91;

struct FrameRange {
  int first = 0;
  int last = 0;
};

struct RamPreviewSnapshot {
  uint64_t doc_serial = 0;
  uint64_t doc_revision = 0;
  int camera_id = 0;
  int cached_frames = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  size_t bytes_used = 0;
  size_t budget_bytes = kDefaultRamPreviewBudgetBytes;
  uint64_t generation = 0;
  std::vector<FrameRange> ranges;

  bool has_frames() const { return cached_frames > 0; }
};

// Exact BC1 (DXT1) byte size for a width x height image (both must be non-zero multiples of 4).
size_t Bc1ByteSize(uint32_t width, uint32_t height);

// Fast real-time inset bounding-box BC1 (DXT1) encoder from a 32-bpp surface (R8G8B8A8, B8G8R8A8,
// or R10G10B10A2). Output is laid out tightly in DXGI_FORMAT_BC1_UNORM row-major block order.
bool EncodeBc1FromSurface(const uint8_t* src, size_t src_row_pitch, uint32_t width, uint32_t height,
                          uint32_t dxgi_format, std::vector<uint8_t>* out_bc1);

// Decodes a DXGI_FORMAT_BC1_UNORM buffer to tightly packed RGBA8 (used by unit tests and diagnostics).
bool DecodeBc1ToRgba(const uint8_t* bc1, size_t bc1_bytes, uint32_t width, uint32_t height,
                     std::vector<uint8_t>* out_rgba);

}  // namespace gta6d
