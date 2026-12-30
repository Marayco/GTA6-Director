#include "core/png_writer.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace gta6d {
namespace {

inline void WriteBe32(uint8_t* dst, uint32_t value) {
  dst[0] = static_cast<uint8_t>(value >> 24);
  dst[1] = static_cast<uint8_t>(value >> 16);
  dst[2] = static_cast<uint8_t>(value >> 8);
  dst[3] = static_cast<uint8_t>(value);
}

// Deferred-modulo Adler-32: 5,552 is the largest run guaranteed not to overflow uint32_t before reducing mod 65521.
void Adler32Update(uint32_t* a_io, uint32_t* b_io, const uint8_t* data, size_t size) {
  uint32_t a = *a_io;
  uint32_t b = *b_io;
  size_t i = 0;
  while (i < size) {
    const size_t end = std::min(size, i + size_t{5552});
    for (; i < end; ++i) {
      a += data[i];
      b += a;
    }
    a %= 65521u;
    b %= 65521u;
  }
  *a_io = a;
  *b_io = b;
}

}  // namespace

uint32_t Crc32(const uint8_t* data, size_t size, uint32_t before) {
  if (!data || size == 0) return before;
  // Slicing-by-8 tables, made once on first use safely from any thread.
  static const std::array<std::array<uint32_t, 256>, 8> tables = [] {
    std::array<std::array<uint32_t, 256>, 8> made{};
    for (uint32_t n = 0; n < 256; ++n) {
      uint32_t c = n;
      for (int k = 0; k < 8; ++k) c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      made[0][n] = c;
    }
    for (size_t t = 1; t < 8; ++t) {
      for (uint32_t n = 0; n < 256; ++n) {
        const uint32_t prev = made[t - 1][n];
        made[t][n] = (prev >> 8) ^ made[0][prev & 0xFFu];
      }
    }
    return made;
  }();

  uint32_t crc = before ^ 0xFFFFFFFFu;
  while (size >= 8) {
    uint32_t lo = 0, hi = 0;
    std::memcpy(&lo, data, 4);
    std::memcpy(&hi, data + 4, 4);
    lo ^= crc;
    crc = tables[7][lo & 0xFFu] ^ tables[6][(lo >> 8) & 0xFFu] ^
          tables[5][(lo >> 16) & 0xFFu] ^ tables[4][lo >> 24] ^
          tables[3][hi & 0xFFu] ^ tables[2][(hi >> 8) & 0xFFu] ^
          tables[1][(hi >> 16) & 0xFFu] ^ tables[0][hi >> 24];
    data += 8;
    size -= 8;
  }
  while (size > 0) {
    crc = tables[0][(crc ^ *data++) & 0xFFu] ^ (crc >> 8);
    --size;
  }
  return crc ^ 0xFFFFFFFFu;
}

std::vector<uint8_t> EncodePng(uint32_t width, uint32_t height, const std::vector<uint8_t>& rgb) {
  const size_t row = static_cast<size_t>(width) * 3;
  if (width == 0 || height == 0 || rgb.size() != row * height) return {};

  // Exact final PNG byte count: stream filtered rows directly into stored deflate blocks in one allocation.
  const size_t raw_size = (row + 1) * height;
  const size_t blocks = (raw_size + 65534) / 65535;
  const size_t z_size = 2 + blocks * 5 + raw_size + 4;
  if (z_size > 0xFFFFFFFFull) return {};

  const size_t total_size = 8 + (12 + 13) + (12 + z_size) + 12;
  std::vector<uint8_t> png(total_size);
  uint8_t* p = png.data();

  // Signature (8 bytes).
  static constexpr uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  std::memcpy(p, kSignature, 8);
  p += 8;

  // IHDR chunk (4 length + 4 type + 13 data + 4 CRC = 25 bytes).
  WriteBe32(p, 13u);
  p += 4;
  uint8_t* const ihdr_start = p;
  std::memcpy(p, "IHDR", 4);
  WriteBe32(p + 4, width);
  WriteBe32(p + 8, height);
  p[12] = 8;   // bits per channel
  p[13] = 2;   // truecolour: red, green, blue
  p[14] = 0;   // deflate
  p[15] = 0;   // adaptive filtering, rows filtered with "none"
  p[16] = 0;   // not interlaced
  p += 17;
  WriteBe32(p, Crc32(ihdr_start, 17));
  p += 4;

  // IDAT chunk: header + zlib header + stored deflate blocks + Adler-32 + CRC.
  WriteBe32(p, static_cast<uint32_t>(z_size));
  p += 4;
  uint8_t* const idat_head = p;
  std::memcpy(p, "IDAT", 4);
  p[4] = 0x78;
  p[5] = 0x01;
  uint32_t idat_crc = Crc32(idat_head, 6);
  p += 6;

  uint32_t adler_a = 1;
  uint32_t adler_b = 0;
  size_t raw_left = raw_size;
  uint32_t y = 0;
  size_t col = 0;   // 0 = row filter byte (0), 1..row = pixel bytes in row y
  const uint8_t* const rgb_data = rgb.data();

  while (raw_left > 0) {
    const size_t block_len = std::min<size_t>(65535, raw_left);
    raw_left -= block_len;
    const uint16_t len16 = static_cast<uint16_t>(block_len);
    const uint16_t nlen16 = static_cast<uint16_t>(~len16);
    uint8_t* const block_head = p;
    p[0] = raw_left == 0 ? 1u : 0u;
    p[1] = static_cast<uint8_t>(len16);
    p[2] = static_cast<uint8_t>(len16 >> 8);
    p[3] = static_cast<uint8_t>(nlen16);
    p[4] = static_cast<uint8_t>(nlen16 >> 8);
    p += 5;

    uint8_t* const block_data = p;
    size_t fill = block_len;
    while (fill > 0) {
      if (col == 0) {
        *p++ = 0;
        col = 1;
        --fill;
        continue;
      }
      const size_t row_rem = row - (col - 1);
      const size_t chunk = std::min(fill, row_rem);
      std::memcpy(p, rgb_data + static_cast<size_t>(y) * row + (col - 1), chunk);
      p += chunk;
      col += chunk;
      fill -= chunk;
      if (col > row) {
        col = 0;
        ++y;
      }
    }

    Adler32Update(&adler_a, &adler_b, block_data, block_len);
    idat_crc = Crc32(block_head, 5 + block_len, idat_crc);
  }

  WriteBe32(p, (adler_b << 16) | adler_a);
  idat_crc = Crc32(p, 4, idat_crc);
  p += 4;
  WriteBe32(p, idat_crc);
  p += 4;

  // IEND chunk (12 bytes, fixed CRC 0xAE426082).
  static constexpr uint8_t kIend[12] = {0, 0, 0, 0, 'I', 'E', 'N', 'D', 0xAE, 0x42, 0x60, 0x82};
  std::memcpy(p, kIend, 12);
  return png;
}

}  // namespace gta6d
