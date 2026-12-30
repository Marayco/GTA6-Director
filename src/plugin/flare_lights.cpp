#include "plugin/flare_lights.h"

#include "shaders/flare_reduce_cs.h"

namespace gta6d {
namespace {

constexpr UINT kCellRowPitch = FlareLights::kAcross * 16;
static_assert(kCellRowPitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT == 0);
constexpr UINT kLightRowPitch = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;   // 256 bytes = 16 float4s per row
constexpr UINT64 kCellsBufBytes = static_cast<UINT64>(kCellRowPitch) * FlareLights::kDown;
constexpr UINT64 kLightsBufBytes = static_cast<UINT64>(kLightRowPitch) * 2;

template <typename T>
void ReleaseFlare(T*& what) {
  if (what) what->Release();
  what = nullptr;
}

D3D12_RESOURCE_BARRIER FlareBarrier(ID3D12Resource* what, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
  D3D12_RESOURCE_BARRIER barrier{};
  barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  barrier.Transition = {what, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
  return barrier;
}

}  // namespace

bool FlareLights::Make(ID3D12Device* device, D3D12_CPU_DESCRIPTOR_HANDLE view) {
  if (cells_) return true;
  D3D12_DESCRIPTOR_HEAP_DESC room{};
  room.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
  room.NumDescriptors = 1;
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC cells_desc{};
  cells_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  cells_desc.Width = kAcross;
  cells_desc.Height = kDown;
  cells_desc.DepthOrArraySize = cells_desc.MipLevels = 1;
  cells_desc.Format = kFormat;
  cells_desc.SampleDesc.Count = 1;
  cells_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

  D3D12_RESOURCE_DESC cells_buf_desc{};
  cells_buf_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  cells_buf_desc.Width = kCellsBufBytes;
  cells_buf_desc.Height = cells_buf_desc.DepthOrArraySize = cells_buf_desc.MipLevels = 1;
  cells_buf_desc.SampleDesc.Count = 1;
  cells_buf_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

  D3D12_RESOURCE_DESC lights_buf_desc = cells_buf_desc;
  lights_buf_desc.Width = kLightsBufBytes;
  lights_buf_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

  D3D12_RESOURCE_DESC lights_desc = cells_desc;
  lights_desc.Width = kLights;
  lights_desc.Height = 2;
  lights_desc.Flags = D3D12_RESOURCE_FLAG_NONE;

  // Two root descriptors (SRV t0, UAV u0): dispatching flare_reduce touches neither the caller's descriptor heap nor its
  // graphics root signature.
  D3D12_ROOT_PARAMETER params[2] = {};
  params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
  params[0].Descriptor = {0, 0};
  params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
  params[1].Descriptor = {0, 0};
  params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  const D3D12_ROOT_SIGNATURE_DESC root_desc{2, params, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
  ID3DBlob* blob = nullptr;
  const bool root_ok = SUCCEEDED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr)) &&
                       SUCCEEDED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                                             IID_PPV_ARGS(&reduce_root_)));
  ReleaseFlare(blob);

  D3D12_COMPUTE_PIPELINE_STATE_DESC cs_desc{};
  cs_desc.pRootSignature = reduce_root_;
  cs_desc.CS = {kFlareReduceCs, sizeof(kFlareReduceCs)};

  if (!root_ok || FAILED(device->CreateComputePipelineState(&cs_desc, IID_PPV_ARGS(&reduce_pso_))) ||
      FAILED(device->CreateDescriptorHeap(&room, IID_PPV_ARGS(&target_))) ||
      FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &cells_desc, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                             nullptr, IID_PPV_ARGS(&cells_))) ||
      FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &cells_buf_desc,
                                             D3D12_RESOURCE_STATE_COMMON, nullptr,
                                             IID_PPV_ARGS(&cells_buf_))) ||
      FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &lights_buf_desc, D3D12_RESOURCE_STATE_COMMON,
                                             nullptr, IID_PPV_ARGS(&lights_buf_))) ||
      FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &lights_desc,
                                             D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&lights_)))) {
    Release();
    return false;
  }
  device->CreateRenderTargetView(cells_, nullptr, target_->GetCPUDescriptorHandleForHeapStart());
  device->CreateShaderResourceView(lights_, nullptr, view);
  return true;
}

void FlareLights::Draw(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline) {
  if (!cells_ || !reduce_pso_) return;
  const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(kAcross), static_cast<float>(kDown), 0, 1};
  const D3D12_RECT all{0, 0, static_cast<LONG>(kAcross), static_cast<LONG>(kDown)};
  list->RSSetViewports(1, &viewport);
  list->RSSetScissorRects(1, &all);
  const auto into = target_->GetCPUDescriptorHandleForHeapStart();
  list->OMSetRenderTargets(1, &into, FALSE, nullptr);
  list->SetPipelineState(pipeline);
  list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  list->DrawInstanced(3, 1, 0, 0);

  const D3D12_RESOURCE_BARRIER to_copy[2] = {
      FlareBarrier(cells_, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE),
      FlareBarrier(cells_buf_, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST)};
  list->ResourceBarrier(2, to_copy);

  D3D12_TEXTURE_COPY_LOCATION cells_tex{}, cells_buf{};
  cells_tex.pResource = cells_;
  cells_tex.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  cells_buf.pResource = cells_buf_;
  cells_buf.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  cells_buf.PlacedFootprint.Footprint = {kFormat, kAcross, kDown, 1, kCellRowPitch};
  list->CopyTextureRegion(&cells_buf, 0, 0, 0, &cells_tex, nullptr);

  const D3D12_RESOURCE_BARRIER to_reduce[3] = {
      FlareBarrier(cells_, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET),
      FlareBarrier(cells_buf_, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
      FlareBarrier(lights_buf_, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)};
  list->ResourceBarrier(3, to_reduce);

  list->SetComputeRootSignature(reduce_root_);
  list->SetPipelineState(reduce_pso_);
  list->SetComputeRootShaderResourceView(0, cells_buf_->GetGPUVirtualAddress());
  list->SetComputeRootUnorderedAccessView(1, lights_buf_->GetGPUVirtualAddress());
  list->Dispatch(1, 1, 1);

  const D3D12_RESOURCE_BARRIER to_lights[3] = {
      FlareBarrier(cells_buf_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON),
      FlareBarrier(lights_buf_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE),
      FlareBarrier(lights_, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST)};
  list->ResourceBarrier(3, to_lights);

  D3D12_TEXTURE_COPY_LOCATION lights_tex{}, lights_buf{};
  lights_tex.pResource = lights_;
  lights_tex.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  lights_buf.pResource = lights_buf_;
  lights_buf.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  lights_buf.PlacedFootprint.Footprint = {kFormat, kLights, 2, 1, kLightRowPitch};
  list->CopyTextureRegion(&lights_tex, 0, 0, 0, &lights_buf, nullptr);

  const D3D12_RESOURCE_BARRIER ready[2] = {
      FlareBarrier(lights_buf_, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON),
      FlareBarrier(lights_, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE)};
  list->ResourceBarrier(2, ready);
}

void FlareLights::Release() {
  ReleaseFlare(cells_);
  ReleaseFlare(cells_buf_);
  ReleaseFlare(lights_buf_);
  ReleaseFlare(lights_);
  ReleaseFlare(target_);
  ReleaseFlare(reduce_root_);
  ReleaseFlare(reduce_pso_);
}

}  // namespace gta6d
