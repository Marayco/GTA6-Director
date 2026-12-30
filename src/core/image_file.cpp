#include "core/image_file.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <wincodec.h>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstring>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace gta6d {
namespace {

template <typename T>
void Release(T*& object) {
  if (object) {
    object->Release();
    object = nullptr;
  }
}

std::string Failure(const char* what, HRESULT code) {
  char text[160];
  std::snprintf(text, sizeof(text), "%s (0x%08lX)", what, static_cast<unsigned long>(code));
  return text;
}

// COM on this thread for as long as the object lives, unless the thread has it its own way (e.g. RPC_E_CHANGED_MODE).
class Com {
 public:
  Com() : started_(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {}
  ~Com() {
    if (started_) CoUninitialize();
  }

 private:
  bool started_;
};

IWICImagingFactory* Factory(std::string* error) {
  IWICImagingFactory* factory = nullptr;
  const HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
  if (FAILED(hr)) {
    *error = Failure("Windows' imaging did not start", hr);
    return nullptr;
  }
  return factory;
}

// The encoder calls every PNG sRGB that is not given a gamma. One of plain numbers is given a gamma of 1, no curve, so
// that a program which goes by the file's own words reads the numbers that are in it.
HRESULT SayNoCurve(IWICBitmapFrameEncode* frame) {
  IWICMetadataQueryWriter* words = nullptr;
  HRESULT hr = frame->GetMetadataQueryWriter(&words);
  if (SUCCEEDED(hr)) {
    PROPVARIANT value;
    PropVariantInit(&value);
    value.vt = VT_UI4;
    value.ulVal = 100000;   // the file has it in 100000ths
    hr = words->SetMetadataByName(L"/gAMA/ImageGamma", &value);
  }
  Release(words);
  return hr;
}

// Writes already-formatted pixel data directly to the WIC frame in a single bulk WritePixels call (or 256 MB chunks for
// huge images), avoiding per-row COM call overhead and intermediate copies.
HRESULT WriteDirect(IWICBitmapFrameEncode* frame, const void* pixels, uint32_t height, uint32_t stride,
                    uint32_t pixel_bytes) {
  const uint64_t stride_bytes = static_cast<uint64_t>(stride) * pixel_bytes;
  if (stride_bytes == 0 || stride_bytes > UINT_MAX) return E_INVALIDARG;
  const uint32_t chunk_cap = std::max<uint32_t>(
      1u, static_cast<uint32_t>(std::min<uint64_t>(height, (256ull << 20) / stride_bytes)));
  const auto* base = static_cast<const BYTE*>(pixels);
  HRESULT hr = S_OK;
  for (uint32_t y = 0; y < height && SUCCEEDED(hr); y += chunk_cap) {
    const uint32_t rows = std::min(chunk_cap, height - y);
    const uint64_t buf_bytes = static_cast<uint64_t>(rows) * stride_bytes;
    hr = frame->WritePixels(rows, static_cast<UINT>(stride_bytes), static_cast<UINT>(buf_bytes),
                            const_cast<BYTE*>(base + static_cast<uint64_t>(y) * stride_bytes));
  }
  return hr;
}

// A PNG of `width` x `height` in `wanted` (a WIC pixel format the PNG encoder takes as it is), with pixel data written
// by `write_pixels(frame)`. `numbers`: not a picture's shades.
template <typename WritePixels>
bool WritePng(const std::wstring& path, uint32_t width, uint32_t height, const WICPixelFormatGUID& wanted,
              WritePixels write_pixels, std::string* error, bool numbers = false) {
  Com com;
  IWICImagingFactory* factory = Factory(error);
  if (!factory) return false;
  IWICStream* stream = nullptr;
  IWICBitmapEncoder* encoder = nullptr;
  IWICBitmapFrameEncode* frame = nullptr;
  IPropertyBag2* options = nullptr;
  HRESULT hr = factory->CreateStream(&stream);
  if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
  if (FAILED(hr)) {
    *error = Failure("the file could not be made", hr);
  } else {
    hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (SUCCEEDED(hr)) hr = encoder->Initialize(stream, WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(&frame, &options);
    if (SUCCEEDED(hr) && options) {
      // Sub filter avoids per-scanline 5-way Adaptive/Paeth search while preserving lossless compression.
      PROPBAG2 option{};
      option.pstrName = const_cast<LPOLESTR>(L"FilterOption");
      VARIANT value{};
      value.vt = VT_UI1;
      value.bVal = static_cast<BYTE>(WICPngFilterSub);
      options->Write(1, &option, &value);
    }
    if (SUCCEEDED(hr)) hr = frame->Initialize(options);
    if (SUCCEEDED(hr)) hr = frame->SetSize(width, height);
    WICPixelFormatGUID format = wanted;
    if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&format);
    if (SUCCEEDED(hr) && !IsEqualGUID(format, wanted)) hr = E_FAIL;   // it would convert the pixels: not ours
    if (SUCCEEDED(hr) && numbers) hr = SayNoCurve(frame);
    if (SUCCEEDED(hr)) hr = write_pixels(frame);
    if (SUCCEEDED(hr)) hr = frame->Commit();
    if (SUCCEEDED(hr)) hr = encoder->Commit();
    if (FAILED(hr)) *error = Failure("the picture could not be written", hr);
  }
  Release(options);
  Release(frame);
  Release(encoder);
  Release(stream);
  Release(factory);
  if (FAILED(hr)) DeleteFileW(path.c_str());
  return SUCCEEDED(hr);
}

}  // namespace

bool WritePngFile(const std::wstring& path, const uint8_t* rgb, uint32_t width, uint32_t height, uint32_t stride,
                  std::string* error) {
  if (!rgb || !width || !height || stride < width) {
    *error = "no picture to write";
    return false;
  }
  const uint64_t row_bytes = static_cast<uint64_t>(width) * 3;
  if (row_bytes > UINT_MAX) {
    *error = "the picture is too wide";
    return false;
  }
  // WIC takes blue, green, red: swizzle in cache-friendly strips to amortize WritePixels COM calls.
  return WritePng(
      path, width, height, GUID_WICPixelFormat24bppBGR,
      [&](IWICBitmapFrameEncode* frame) -> HRESULT {
        const uint32_t strip_rows = std::max<uint32_t>(
            1u, static_cast<uint32_t>(std::min<uint64_t>(std::min(height, 64u), (16ull << 20) / row_bytes)));
        std::vector<uint8_t> strip(static_cast<size_t>(strip_rows) * static_cast<size_t>(row_bytes));
        HRESULT hr = S_OK;
        for (uint32_t y = 0; y < height && SUCCEEDED(hr); y += strip_rows) {
          const uint32_t count = std::min(strip_rows, height - y);
          for (uint32_t r = 0; r < count; ++r) {
            const uint8_t* from = rgb + static_cast<size_t>(y + r) * stride * 3;
            uint8_t* to = strip.data() + static_cast<size_t>(r) * static_cast<size_t>(row_bytes);
            for (uint32_t x = 0; x < width; ++x, from += 3, to += 3) {
              to[0] = from[2];
              to[1] = from[1];
              to[2] = from[0];
            }
          }
          hr = frame->WritePixels(count, static_cast<UINT>(row_bytes),
                                  static_cast<UINT>(static_cast<uint64_t>(count) * row_bytes), strip.data());
        }
        return hr;
      },
      error);
}

bool WritePng16File(const std::wstring& path, const uint16_t* rgb, uint32_t width, uint32_t height, uint32_t stride,
                    std::string* error) {
  if (!rgb || !width || !height || stride < width) {
    *error = "no picture to write";
    return false;
  }
  // 48bppRGB: red, green, blue, 16 bits each in the processor's order; the encoder writes them the
  // PNG's way (most significant byte first).
  return WritePng(
      path, width, height, GUID_WICPixelFormat48bppRGB,
      [&](IWICBitmapFrameEncode* frame) { return WriteDirect(frame, rgb, height, stride, 6u); }, error);
}

bool WriteCutPng16File(const std::wstring& path, const uint16_t* rgba, uint32_t width, uint32_t height, uint32_t stride,
                       std::string* error) {
  if (!rgba || !width || !height || stride < width) {
    *error = "no picture to write";
    return false;
  }
  return WritePng(
      path, width, height, GUID_WICPixelFormat64bppRGBA,
      [&](IWICBitmapFrameEncode* frame) { return WriteDirect(frame, rgba, height, stride, 8u); }, error);
}

bool WriteGrey16PngFile(const std::wstring& path, const uint16_t* grey, uint32_t width, uint32_t height, uint32_t stride,
                        std::string* error) {
  if (!grey || !width || !height || stride < width) {
    *error = "no picture to write";
    return false;
  }
  return WritePng(
      path, width, height, GUID_WICPixelFormat16bppGray,
      [&](IWICBitmapFrameEncode* frame) { return WriteDirect(frame, grey, height, stride, 2u); }, error, true);
}

}  // namespace gta6d
