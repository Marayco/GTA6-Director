#include "plugin/flare_lights.h"

namespace gta6d {

bool FlareLights::Make(ID3D12Device* device, D3D12_CPU_DESCRIPTOR_HANDLE view) {
  if (cells_) return true;
  D3D12_DESCRIPTOR_HEAP_DESC room{};
  room.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
  room.NumDescriptors = 1;
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC texture{};
  texture.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  texture.Width = kAcross;
  texture.Height = kDown;
  texture.DepthOrArraySize = texture.MipLevels = 1;
  texture.Format = kFormat;
  texture.SampleDesc.Count = 1;
  texture.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
  if (FAILED(device->CreateDescriptorHeap(&room, IID_PPV_ARGS(&target_))) ||
      FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, nullptr,
                                             IID_PPV_ARGS(&cells_)))) {
    Release();
    return false;
  }
  device->CreateRenderTargetView(cells_, nullptr, target_->GetCPUDescriptorHandleForHeapStart());
  device->CreateShaderResourceView(cells_, nullptr, view);
  return true;
}

void FlareLights::Draw(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline) {
  D3D12_RESOURCE_BARRIER turn{};
  turn.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  turn.Transition = {cells_, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE,
                     D3D12_RESOURCE_STATE_RENDER_TARGET};
  list->ResourceBarrier(1, &turn);
  const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(kAcross), static_cast<float>(kDown), 0, 1};
  const D3D12_RECT all{0, 0, static_cast<LONG>(kAcross), static_cast<LONG>(kDown)};
  list->RSSetViewports(1, &viewport);
  list->RSSetScissorRects(1, &all);
  const auto into = target_->GetCPUDescriptorHandleForHeapStart();
  list->OMSetRenderTargets(1, &into, FALSE, nullptr);
  list->SetPipelineState(pipeline);
  list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  list->DrawInstanced(3, 1, 0, 0);
  turn.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
  turn.Transition.StateAfter = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
  list->ResourceBarrier(1, &turn);
}

void FlareLights::Release() {
  if (cells_) cells_->Release();
  if (target_) target_->Release();
  cells_ = nullptr;
  target_ = nullptr;
}

}  // namespace gta6d
