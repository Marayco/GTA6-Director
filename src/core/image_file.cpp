#include "core/image_file.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <wincodec.h>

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

// COM on this thread for as long as the object lives, unless the thread has it its own way.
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

// A PNG of `width` x `height` in `wanted` (a WIC pixel format the PNG encoder takes as it is), each
// row of `row_bytes` handed over by `row(y, bytes)`. `numbers`: not a picture's shades.
template <typename Row>
bool WritePng(const std::wstring& path, uint32_t width, uint32_t height, const WICPixelFormatGUID& wanted, UINT row_bytes,
              Row row, std::string* error, bool numbers = false) {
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
    if (SUCCEEDED(hr)) hr = frame->Initialize(options);
    if (SUCCEEDED(hr)) hr = frame->SetSize(width, height);
    WICPixelFormatGUID format = wanted;
    if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&format);
    if (SUCCEEDED(hr) && !IsEqualGUID(format, wanted)) hr = E_FAIL;   // it would convert the pixels: not ours
    if (SUCCEEDED(hr) && numbers) hr = SayNoCurve(frame);
    std::vector<uint8_t> bytes(row_bytes);
    for (uint32_t y = 0; y < height && SUCCEEDED(hr); ++y) {
      row(y, bytes.data());
      hr = frame->WritePixels(1, row_bytes, row_bytes, bytes.data());
    }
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
  // WIC takes blue, green, red: a row at a time, turned around.
  return WritePng(
      path, width, height, GUID_WICPixelFormat24bppBGR, width * 3,
      [&](uint32_t y, uint8_t* row) {
        const uint8_t* from = rgb + static_cast<size_t>(y) * stride * 3;
        for (uint32_t x = 0; x < width; ++x) {
          row[x * 3] = from[x * 3 + 2];
          row[x * 3 + 1] = from[x * 3 + 1];
          row[x * 3 + 2] = from[x * 3];
        }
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
      path, width, height, GUID_WICPixelFormat48bppRGB, width * 6,
      [&](uint32_t y, uint8_t* row) {
        std::memcpy(row, rgb + static_cast<size_t>(y) * stride * 3, static_cast<size_t>(width) * 6);
      },
      error);
}

bool WriteCutPng16File(const std::wstring& path, const uint16_t* rgba, uint32_t width, uint32_t height, uint32_t stride,
                       std::string* error) {
  if (!rgba || !width || !height || stride < width) {
    *error = "no picture to write";
    return false;
  }
  return WritePng(
      path, width, height, GUID_WICPixelFormat64bppRGBA, width * 8,
      [&](uint32_t y, uint8_t* row) {
        std::memcpy(row, rgba + static_cast<size_t>(y) * stride * 4, static_cast<size_t>(width) * 8);
      },
      error);
}

bool WriteGrey16PngFile(const std::wstring& path, const uint16_t* grey, uint32_t width, uint32_t height, uint32_t stride,
                        std::string* error) {
  if (!grey || !width || !height || stride < width) {
    *error = "no picture to write";
    return false;
  }
  return WritePng(
      path, width, height, GUID_WICPixelFormat16bppGray, width * 2,
      [&](uint32_t y, uint8_t* row) {
        std::memcpy(row, grey + static_cast<size_t>(y) * stride, static_cast<size_t>(width) * 2);
      },
      error, true);
}

}  // namespace gta6d
