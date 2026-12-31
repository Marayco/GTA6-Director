#include "plugin/motion_reach.h"

#include <utility>

#include "shaders/motion_most_ps.h"
#include "shaders/motion_most_vs.h"
#include "shaders/motion_spread_ps.h"

namespace gta6d {
namespace {

constexpr DXGI_FORMAT kWays = DXGI_FORMAT_R16G16_FLOAT;

template <class T>
void FreeOne(T*& what) {
  if (what) what->Release();
  what = nullptr;
}

}  // namespace

bool MotionReach::MakePasses(ID3D12Device* device, ID3D12RootSignature* root, Passes* passes) {
  D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
  desc.pRootSignature = root;
  desc.VS = {kMotionMostVs, sizeof(kMotionMostVs)};
  desc.SampleMask = UINT_MAX;
  desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
  desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
  desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
  desc.NumRenderTargets = 1;
  desc.RTVFormats[0] = kWays;
  desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
  desc.SampleDesc.Count = 1;
  desc.PS = {kMotionMostPs, sizeof(kMotionMostPs)};
  if (FAILED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&passes->most)))) return false;
  desc.PS = {kMotionSpreadPs, sizeof(kMotionSpreadPs)};
  if (SUCCEEDED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&passes->spread)))) return true;
  FreeOne(passes->most);
  return false;
}

bool MotionReach::Make(ID3D12Device* device, D3D12_CPU_DESCRIPTOR_HANDLE views, UINT view_size) {
  if (parts_[1]) return true;
  Release();
  D3D12_DESCRIPTOR_HEAP_DESC room{};
  room.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
  room.NumDescriptors = 2;
  if (FAILED(device->CreateDescriptorHeap(&room, IID_PPV_ARGS(&targets_)))) return false;
  target_size_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC desc{};
  desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  desc.Width = kAcross;
  desc.Height = kDown;
  desc.DepthOrArraySize = desc.MipLevels = 1;
  desc.Format = kWays;
  desc.SampleDesc.Count = 1;
  desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
  auto target = targets_->GetCPUDescriptorHandleForHeapStart();
  for (ID3D12Resource*& one : parts_) {
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                                               IID_PPV_ARGS(&one)))) {
      Release();
      return false;
    }
    device->CreateRenderTargetView(one, nullptr, target);
    device->CreateShaderResourceView(one, nullptr, views);
    target.ptr += target_size_;
    views.ptr += view_size;
  }
  return true;
}

void MotionReach::Draw(ID3D12GraphicsCommandList* list, const Passes& passes) {
  if (!parts_[1] || !passes.spread) return;
  const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(kAcross), static_cast<float>(kDown), 0, 1};
  const D3D12_RECT all{0, 0, static_cast<LONG>(kAcross), static_cast<LONG>(kDown)};
  list->RSSetViewports(1, &viewport);
  list->RSSetScissorRects(1, &all);
  list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  auto target = targets_->GetCPUDescriptorHandleForHeapStart();
  for (int i = 0; i < 2; ++i) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {parts_[i], D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                          D3D12_RESOURCE_STATE_RENDER_TARGET};
    list->ResourceBarrier(1, &barrier);
    list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    list->SetPipelineState(i ? passes.spread : passes.most);
    list->DrawInstanced(3, 1, 0, 0);
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    list->ResourceBarrier(1, &barrier);
    target.ptr += target_size_;
  }
}

void MotionReach::Release() {
  for (ID3D12Resource*& one : parts_) FreeOne(one);
  FreeOne(targets_);
}

}  // namespace gta6d
