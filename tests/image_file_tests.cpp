#include "core/image_file.h"

#include <windows.h>

#include <wincodec.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "check.h"

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

using namespace gta6d;

namespace {

template <typename T>
void Release(T* object) {
  if (object) object->Release();
}

// Any picture Windows can read, converted to `wanted`, `channel` bytes a channel, three channels.
bool ReadImage(const std::wstring& path, const WICPixelFormatGUID& wanted, UINT channel, uint32_t* width, uint32_t* height,
               std::vector<uint8_t>* bytes) {
  const bool started = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
  IWICImagingFactory* factory = nullptr;
  IWICBitmapDecoder* decoder = nullptr;
  IWICBitmapFrameDecode* frame = nullptr;
  IWICFormatConverter* converter = nullptr;
  HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
  if (SUCCEEDED(hr)) {
    hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
  }
  if (SUCCEEDED(hr)) hr = decoder->GetFrame(0, &frame);
  if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(&converter);
  if (SUCCEEDED(hr)) {
    hr = converter->Initialize(frame, wanted, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom);
  }
  UINT w = 0, h = 0;
  if (SUCCEEDED(hr)) hr = converter->GetSize(&w, &h);
  if (SUCCEEDED(hr)) {
    bytes->resize(static_cast<size_t>(w) * h * 3 * channel);
    hr = converter->CopyPixels(nullptr, w * 3 * channel, static_cast<UINT>(bytes->size()), bytes->data());
  }
  if (SUCCEEDED(hr)) {
    *width = w;
    *height = h;
  }
  Release(converter);
  Release(frame);
  Release(decoder);
  Release(factory);
  if (started) CoUninitialize();
  return SUCCEEDED(hr);
}

// A picture as red, green, blue, 8 bits each.
bool ReadImageFile(const std::wstring& path, uint32_t* width, uint32_t* height, std::vector<uint8_t>* rgb) {
  if (!ReadImage(path, GUID_WICPixelFormat24bppBGR, 1, width, height, rgb)) return false;
  for (size_t i = 0; i + 2 < rgb->size(); i += 3) std::swap((*rgb)[i], (*rgb)[i + 2]);
  return true;
}

// And at 16 bits each: an 8-bit picture comes as 257 times its values.
bool ReadImageFile16(const std::wstring& path, uint32_t* width, uint32_t* height, std::vector<uint16_t>* rgb) {
  std::vector<uint8_t> bytes;
  if (!ReadImage(path, GUID_WICPixelFormat48bppRGB, 2, width, height, &bytes)) return false;
  rgb->resize(bytes.size() / 2);
  std::memcpy(rgb->data(), bytes.data(), rgb->size() * 2);
  return true;
}

std::wstring TempFile(const wchar_t* name) {
  wchar_t folder[MAX_PATH];
  GetTempPathW(MAX_PATH, folder);
  return std::wstring(folder) + name;
}

uint64_t SizeOf(const std::wstring& path) {
  WIN32_FILE_ATTRIBUTE_DATA data{};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
  return (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
}

// A frame of an export as a PNG: it reads back exactly as it went in (no loss), smaller than the
// picture is, and a row longer than the picture (the read frame's own) is read as wide as it.
void AFrameReadsBackExactly() {
  const uint32_t width = 37, height = 23, stride = 40;
  std::vector<uint8_t> rgb(static_cast<size_t>(stride) * height * 3, 0);
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < stride; ++x) {
      uint8_t* p = rgb.data() + (static_cast<size_t>(y) * stride + x) * 3;
      p[0] = static_cast<uint8_t>(x * 6);
      p[1] = static_cast<uint8_t>(y * 11);
      p[2] = static_cast<uint8_t>((x * 7 + y * 13) % 256);
      if (x >= width) p[0] = p[1] = p[2] = 255;   // past the picture: never written
    }
  }
  const std::wstring path = TempFile(L"gta6d-image-file-test.png");
  std::string error;
  const bool wrote = WritePngFile(path, rgb.data(), width, height, stride, &error);
  CHECK(wrote);
  if (!wrote) std::printf("  %s\n", error.c_str());
  uint32_t w = 0, h = 0;
  std::vector<uint8_t> back;
  const bool read = ReadImageFile(path, &w, &h, &back);
  CHECK(read);
  CHECK(w == width && h == height);
  bool same = read && back.size() == static_cast<size_t>(width) * height * 3;
  for (uint32_t y = 0; same && y < height; ++y) {
    for (uint32_t x = 0; same && x < width * 3; ++x) {
      same = back[static_cast<size_t>(y) * width * 3 + x] == rgb[static_cast<size_t>(y) * stride * 3 + x];
    }
  }
  CHECK(same);
  DeleteFileW(path.c_str());

  // A smooth picture is compressed: far below its 3 bytes a pixel.
  const uint32_t big = 256;
  std::vector<uint8_t> smooth(static_cast<size_t>(big) * big * 3);
  for (uint32_t y = 0; y < big; ++y) {
    for (uint32_t x = 0; x < big; ++x) {
      uint8_t* p = smooth.data() + (static_cast<size_t>(y) * big + x) * 3;
      p[0] = static_cast<uint8_t>(x);
      p[1] = static_cast<uint8_t>(y);
      p[2] = 90;
    }
  }
  CHECK(WritePngFile(path, smooth.data(), big, big, big, &error));
  const uint64_t size = SizeOf(path);
  CHECK(size > 0 && size < static_cast<uint64_t>(big) * big * 3 / 4);
  DeleteFileW(path.c_str());
}

// The bit depth a PNG says it holds (IHDR: signature 8 bytes, length 4, "IHDR" 4, width 4, height 4).
int BitDepthOf(const std::wstring& path) {
  FILE* file = nullptr;
  if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) return -1;
  uint8_t head[25] = {};
  const size_t read = std::fread(head, 1, sizeof(head), file);
  std::fclose(file);
  return read == sizeof(head) ? head[24] : -1;
}

// A still at 16 bits a channel:
// the file is a 16-bit PNG, and every value of every channel reads back exactly, the low bits too.
void ADeepPictureReadsBackExactly() {
  const uint32_t width = 29, height = 17, stride = 31;
  std::vector<uint16_t> rgb(static_cast<size_t>(stride) * height * 3, 0);
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < stride; ++x) {
      uint16_t* p = rgb.data() + (static_cast<size_t>(y) * stride + x) * 3;
      p[0] = static_cast<uint16_t>(x * 2251 + y * 7);
      p[1] = static_cast<uint16_t>(y * 3853 + 1);
      p[2] = static_cast<uint16_t>((x * 977 + y * 1361) ^ 0x5A5A);
      if (x >= width) p[0] = p[1] = p[2] = 65535;   // past the picture: never written
    }
  }
  const std::wstring path = TempFile(L"gta6d-image-file-deep.png");
  std::string error;
  const bool wrote = WritePng16File(path, rgb.data(), width, height, stride, &error);
  CHECK(wrote);
  if (!wrote) std::printf("  %s\n", error.c_str());
  CHECK(BitDepthOf(path) == 16);
  uint32_t w = 0, h = 0;
  std::vector<uint16_t> back;
  const bool read = ReadImageFile16(path, &w, &h, &back);
  CHECK(read);
  CHECK(w == width && h == height);
  bool same = read && back.size() == static_cast<size_t>(width) * height * 3;
  for (uint32_t y = 0; same && y < height; ++y) {
    for (uint32_t x = 0; same && x < width * 3; ++x) {
      same = back[static_cast<size_t>(y) * width * 3 + x] == rgb[static_cast<size_t>(y) * stride * 3 + x];
    }
  }
  CHECK(same);
  DeleteFileW(path.c_str());

  // An 8-bit picture read at 16 bits: each value 257 times itself.
  const uint8_t few[6] = {0, 1, 128, 200, 254, 255};
  CHECK(WritePngFile(path, few, 2, 1, 2, &error));
  CHECK(BitDepthOf(path) == 8);
  CHECK(ReadImageFile16(path, &w, &h, &back) && back.size() == 6);
  bool widened = back.size() == 6;
  for (size_t i = 0; widened && i < 6; ++i) widened = back[i] == few[i] * 257;
  CHECK(widened);
  DeleteFileW(path.c_str());
  CHECK(!WritePng16File(path, nullptr, 1, 1, 1, &error));
}

// The four bytes at `at`, the most significant first, as a PNG has them.
uint32_t BigEndian(const std::vector<uint8_t>& bytes, size_t at) {
  uint32_t value = 0;
  for (size_t i = 0; i < 4; ++i) value = value << 8 | bytes[at + i];
  return value;
}

// What the PNG has in its chunk `name` ("gAMA"); false when it has none.
bool ChunkOf(const std::wstring& path, const char* name, std::vector<uint8_t>* out) {
  std::ifstream file(path, std::ios::binary);
  const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  for (size_t at = 8; at + 12 <= bytes.size();) {   // past the signature: length, name, content, checksum
    const size_t length = BigEndian(bytes, at);
    if (length > bytes.size() - at - 12) return false;
    if (std::memcmp(bytes.data() + at + 4, name, 4) == 0) {
      const auto from = bytes.begin() + static_cast<ptrdiff_t>(at + 8);
      out->assign(from, from + static_cast<ptrdiff_t>(length));
      return true;
    }
    at += 12 + length;
  }
  return false;
}

// A layer's numbers: one grey channel of 16 bits, each value read back as it went in, and a file that says so: a gamma of
// 1 and not a picture's sRGB, which would have a program take 25 m for 10.7 m.
void AGreyPictureReadsBackExactly() {
  const uint32_t width = 23, height = 11, stride = 26;
  std::vector<uint16_t> grey(static_cast<size_t>(stride) * height);
  for (size_t i = 0; i < grey.size(); ++i) grey[i] = static_cast<uint16_t>(i * 227 + 1);
  const std::wstring path = TempFile(L"gta6d-image-file-grey.png");
  std::string error;
  CHECK(WriteGrey16PngFile(path, grey.data(), width, height, stride, &error));
  CHECK(BitDepthOf(path) == 16);
  std::vector<uint8_t> said;
  CHECK(ChunkOf(path, "gAMA", &said) && said.size() == 4 && BigEndian(said, 0) == 100000);
  CHECK(!ChunkOf(path, "sRGB", &said));
  uint32_t w = 0, h = 0;
  std::vector<uint8_t> bytes;
  // Read as grey: a third of the bytes that a picture of three channels has.
  CHECK(ReadImage(path, GUID_WICPixelFormat16bppGray, 2, &w, &h, &bytes) && w == width && h == height);
  bool same = bytes.size() >= static_cast<size_t>(width) * height * 2;
  for (uint32_t y = 0; same && y < height; ++y) {
    // ReadImage's rows are as long as three channels'.
    same = std::memcmp(bytes.data() + static_cast<size_t>(y) * width * 6, grey.data() + static_cast<size_t>(y) * stride, width * 2) == 0;
  }
  CHECK(same);
  DeleteFileW(path.c_str());
  CHECK(!WriteGrey16PngFile(path, nullptr, 1, 1, 1, &error));
  CHECK(!WriteGrey16PngFile(path, grey.data(), 5, 1, 4, &error));
}

// With how much each pixel covers: every value as it was, not one times the other.
void ACutPictureReadsBackExactly() {
  const uint32_t width = 9, height = 5, stride = 12;
  std::vector<uint16_t> rgba(static_cast<size_t>(stride) * height * 4);
  for (size_t i = 0; i < rgba.size(); ++i) rgba[i] = static_cast<uint16_t>(i * 269 + 3);
  const std::wstring path = TempFile(L"gta6d-image-file-cut.png");
  std::string error;
  CHECK(WriteCutPng16File(path, rgba.data(), width, height, stride, &error));
  CHECK(BitDepthOf(path) == 16);
  uint32_t w = 0, h = 0;
  std::vector<uint8_t> bytes;
  // A pixel has eight bytes: as four channels of two they need more than ReadImage's three.
  CHECK(ReadImage(path, GUID_WICPixelFormat64bppRGBA, 3, &w, &h, &bytes) && w == width && h == height);
  bool same = bytes.size() >= static_cast<size_t>(width) * height * 9;
  for (uint32_t y = 0; same && y < height; ++y) {
    same = std::memcmp(bytes.data() + static_cast<size_t>(y) * width * 9, rgba.data() + static_cast<size_t>(y) * stride * 4, width * 8) == 0;
  }
  CHECK(same);
  DeleteFileW(path.c_str());
  CHECK(!WriteCutPng16File(path, nullptr, 1, 1, 1, &error) && !WriteCutPng16File(path, rgba.data(), 5, 1, 4, &error));
}

void BadRequestsAreRefused() {
  std::string error;
  const uint8_t pixel[3] = {1, 2, 3};
  CHECK(!WritePngFile(TempFile(L"gta6d-image-none.png"), nullptr, 1, 1, 1, &error));
  CHECK(!WritePngFile(TempFile(L"gta6d-image-none.png"), pixel, 2, 1, 1, &error));
  CHECK(!WritePngFile(L"Z:\\there\\is\\no\\such\\folder\\a.png", pixel, 1, 1, 1, &error) && !error.empty());
  uint32_t w = 0, h = 0;
  std::vector<uint8_t> rgb;
  CHECK(!ReadImageFile(TempFile(L"gta6d-image-there-is-no-such-file.png"), &w, &h, &rgb));
}

}  // namespace

int main() {
  AFrameReadsBackExactly();
  ADeepPictureReadsBackExactly();
  AGreyPictureReadsBackExactly();
  ACutPictureReadsBackExactly();
  BadRequestsAreRefused();
  return test::Finish("image_file_tests");
}
