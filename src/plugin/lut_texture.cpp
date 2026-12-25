#include "plugin/lut_texture.h"

#include <cstring>
#include <vector>

namespace gta6d {
namespace {

constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R32G32B32A32_FLOAT;
constexpr UINT kPoint = 4 * sizeof(float);

}  // namespace

void LutTexture::NoView(ID3D12Device* device, D3D12_CPU_DESCRIPTOR_HANDLE view) {
  D3D12_SHADER_RESOURCE_VIEW_DESC none{};
  none.Format = kFormat;
  none.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
  none.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  none.Texture3D.MipLevels = 1;
  device->CreateShaderResourceView(nullptr, &none, view);
}

bool LutTexture::Make(ID3D12Device* device, ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE view, const CubeLut& lut) {
  Release();
  NoView(device, view);
  id_ = lut.id;
  const std::vector<float> points = LutPoints(lut);
  if (points.empty()) return false;
  const UINT size = static_cast<UINT>(lut.size), row = size * kPoint;
  const UINT pitch = (row + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u);
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC desc{};
  desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
  desc.Width = size;
  desc.Height = size;
  desc.DepthOrArraySize = static_cast<UINT16>(size);
  desc.MipLevels = 1;
  desc.Format = kFormat;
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
  const char* from = reinterpret_cast<const char*>(points.data());
  for (size_t i = 0; i < static_cast<size_t>(size) * size; ++i) std::memcpy(at + i * pitch, from + i * row, row);
  upload_->Unmap(0, nullptr);
  D3D12_TEXTURE_COPY_LOCATION into{}, source{};
  into.pResource = table_;
  into.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  source.pResource = upload_;
  source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  source.PlacedFootprint.Footprint = {kFormat, size, size, size, pitch};
  list->CopyTextureRegion(&into, 0, 0, 0, &source, nullptr);
  D3D12_RESOURCE_BARRIER turn{};
  turn.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  turn.Transition = {table_, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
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
