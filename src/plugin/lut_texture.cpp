#include "plugin/lut_texture.h"

#include <cstdint>
#include <cstring>

namespace gta6d {
namespace {

constexpr DXGI_FORMAT kCompactFormat = DXGI_FORMAT_R16G16B16A16_UNORM;
constexpr DXGI_FORMAT kWideFormat = DXGI_FORMAT_R32G32B32A32_FLOAT;

}  // namespace

void LutTexture::NoView(ID3D12Device* device, D3D12_CPU_DESCRIPTOR_HANDLE view) {
  D3D12_SHADER_RESOURCE_VIEW_DESC none{};
  none.Format = kCompactFormat;
  none.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
  none.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  none.Texture3D.MipLevels = 1;
  device->CreateShaderResourceView(nullptr, &none, view);
}

bool LutTexture::Make(ID3D12Device* device, ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE view, const CubeLut& lut) {
  Release();
  NoView(device, view);
  id_ = lut.id;
  const size_t side = static_cast<size_t>(lut.size > 0 ? lut.size : 0);
  const size_t count = side * side * side;
  if (lut.size < kLutLeast || lut.table.size() != count * 3) return false;

  // Use 16-bit UNORM (50% less VRAM & texture bandwidth with 7.6e-6 precision) whenever size >= 3 and all cube colours
  // lie in [0, 1]; pack the 6 exact IEEE-754 float32 domain parameters into .a halves with sentinel at (2, 2, 2).
  // Fall back to 32-bit float for size == 2 or out-of-range [0, 1] tables.
  bool compact = lut.size >= 3;
  if (compact) {
    for (const float v : lut.table) {
      if (!(v >= 0.0f && v <= 1.0f)) {
        compact = false;
        break;
      }
    }
  }
  const DXGI_FORMAT format = compact ? kCompactFormat : kWideFormat;
  const UINT point_bytes = compact ? static_cast<UINT>(4 * sizeof(uint16_t)) : static_cast<UINT>(4 * sizeof(float));
  const UINT size = static_cast<UINT>(lut.size), row = size * point_bytes;
  const UINT pitch = (row + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u) & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u);
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC desc{};
  desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
  desc.Width = size;
  desc.Height = size;
  desc.DepthOrArraySize = static_cast<UINT16>(size);
  desc.MipLevels = 1;
  desc.Format = format;
  desc.SampleDesc.Count = 1;
  D3D12_HEAP_PROPERTIES up{};
  up.Type = D3D12_HEAP_TYPE_UPLOAD;
  D3D12_RESOURCE_DESC room{};
  room.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  room.Width = static_cast<UINT64>(pitch) * size * size;
  room.Height = room.DepthOrArraySize = room.MipLevels = 1;
  room.SampleDesc.Count = 1;
  room.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  char* at = nullptr;
  const D3D12_RANGE unread{0, 0};
  if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&table_))) ||
      FAILED(device->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &room, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                             IID_PPV_ARGS(&upload_))) ||
      FAILED(upload_->Map(0, &unread, reinterpret_cast<void**>(&at)))) {
    Release();
    id_ = lut.id;
    return false;
  }
  const LutScale scale = ScaleOf(lut);
  const float* src = lut.table.data();
  if (compact) {
    for (size_t row_i = 0; row_i < side * side; ++row_i) {
      auto* dst = reinterpret_cast<uint16_t*>(at + row_i * pitch);
      for (size_t x = 0; x < side; ++x, src += 3, dst += 4) {
        dst[0] = static_cast<uint16_t>(src[0] * 65535.0f + 0.5f);
        dst[1] = static_cast<uint16_t>(src[1] * 65535.0f + 0.5f);
        dst[2] = static_cast<uint16_t>(src[2] * 65535.0f + 0.5f);
        dst[3] = 0;
      }
    }
    const auto put_a = [&](UINT r, UINT g, UINT b, uint16_t value) {
      const size_t row_i = static_cast<size_t>(b) * size + g;
      reinterpret_cast<uint16_t*>(at + row_i * pitch)[static_cast<size_t>(r) * 4 + 3] = value;
    };
    const float meta[6] = {scale.low[0], scale.low[1], scale.low[2], scale.per[0], scale.per[1], scale.per[2]};
    for (UINT m = 0; m < 6u; ++m) {
      uint32_t bits = 0;
      std::memcpy(&bits, &meta[m], sizeof(bits));
      put_a(m % 3u, m / 3u, 0u, static_cast<uint16_t>(bits & 0xFFFFu));
      put_a(m % 3u, m / 3u, 1u, static_cast<uint16_t>(bits >> 16));
    }
    put_a(2u, 2u, 2u, 65535u);
  } else {
    for (size_t row_i = 0; row_i < side * side; ++row_i) {
      auto* dst = reinterpret_cast<float*>(at + row_i * pitch);
      for (size_t x = 0; x < side; ++x, src += 3, dst += 4) {
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        dst[3] = 0.0f;
      }
    }
    const auto put_a = [&](UINT r, UINT g, UINT b, float value) {
      const size_t row_i = static_cast<size_t>(b) * size + g;
      reinterpret_cast<float*>(at + row_i * pitch)[static_cast<size_t>(r) * 4 + 3] = value;
    };
    put_a(0u, 0u, 0u, scale.low[0]);
    put_a(1u, 0u, 0u, scale.low[1]);
    put_a(0u, 1u, 0u, scale.low[2]);
    put_a(1u, 1u, 0u, scale.per[0]);
    put_a(0u, 0u, 1u, scale.per[1]);
    put_a(1u, 0u, 1u, scale.per[2]);
  }
  upload_->Unmap(0, nullptr);
  D3D12_TEXTURE_COPY_LOCATION into{}, source{};
  into.pResource = table_;
  into.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  source.pResource = upload_;
  source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  source.PlacedFootprint.Footprint = {format, size, size, size, pitch};
  list->CopyTextureRegion(&into, 0, 0, 0, &source, nullptr);
  // grade.vs.hlsl reads the domain metadata once per vertex; grade.ps.hlsl reads tetrahedral points per pixel.
  D3D12_RESOURCE_BARRIER turn{};
  turn.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  turn.Transition = {table_, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST,
                     D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE};
  list->ResourceBarrier(1, &turn);
  device->CreateShaderResourceView(table_, nullptr, view);
  return true;
}

void LutTexture::Release() {
  if (table_) table_->Release();
  if (upload_) upload_->Release();
  table_ = upload_ = nullptr;
  id_ = 0;
}

}  // namespace gta6d
