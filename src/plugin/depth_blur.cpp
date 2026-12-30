#include "plugin/depth_blur.h"

#include <algorithm>

#include "shaders/blur_fill_ps.h"
#include "shaders/blur_gather_ps.h"
#include "shaders/blur_light_ps.h"
#include "shaders/blur_vs.h"

namespace gta6d {

namespace {

template <class T>
void Drop(T*& what) {
  if (what) what->Release();
  what = nullptr;
}

void Turn(ID3D12GraphicsCommandList* list, ID3D12Resource* const* layers, int count, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
  D3D12_RESOURCE_BARRIER barriers[2] = {};
  for (int i = 0; i < count; ++i) {
    barriers[i].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barriers[i].Transition = {layers[i], D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
  }
  list->ResourceBarrier(static_cast<UINT>(count), barriers);
}

constexpr DXGI_FORMAT kLayerFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

}  // namespace

bool DepthBlur::MakePasses(ID3D12Device* device, ID3D12RootSignature* root, Passes* passes) {
  const D3D12_SHADER_BYTECODE own[kPasses] = {{kBlurLightPs, sizeof(kBlurLightPs)},
                                              {kBlurGatherPs, sizeof(kBlurGatherPs)},
                                              {kBlurFillPs, sizeof(kBlurFillPs)}};
  for (int i = 0; i < kPasses; ++i) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root;
    desc.VS = {kBlurVs, sizeof(kBlurVs)};
    desc.PS = own[i];
    desc.SampleMask = UINT_MAX;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = i == 0 ? 1 : 2;
    for (UINT target = 0; target < desc.NumRenderTargets; ++target) {
      desc.RTVFormats[target] = kLayerFormat;
      desc.BlendState.RenderTarget[target].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    }
    desc.SampleDesc.Count = 1;
    if (FAILED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&passes->of[i])))) {
      for (auto& pass : passes->of) Drop(pass);
      return false;
    }
  }
  return true;
}

bool DepthBlur::Make(ID3D12Device* device, UINT width, UINT height, D3D12_CPU_DESCRIPTOR_HANDLE views, UINT view_size, std::string* why) {
  for (auto& layer : layers_) Drop(layer);
  width_ = height_ = 0;
  if (!targets_) {
    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heap.NumDescriptors = kLayers;
    if (FAILED(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&targets_)))) {
      if (why) *why = "no descriptor heap";
      return false;
    }
    target_size_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  }
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC texture{};
  texture.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  texture.Width = std::max(1u, (width + 1) / 2);
  texture.Height = std::max(1u, (height + 1) / 2);
  texture.DepthOrArraySize = 1;
  texture.MipLevels = 1;
  texture.Format = kLayerFormat;
  texture.SampleDesc.Count = 1;
  texture.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
  auto target = targets_->GetCPUDescriptorHandleForHeapStart();
  for (auto& layer : layers_) {
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                                               IID_PPV_ARGS(&layer)))) {
      for (auto& made : layers_) Drop(made);
      if (why) *why = "no memory for its layers";
      return false;
    }
    device->CreateRenderTargetView(layer, nullptr, target);
    target.ptr += target_size_;
  }
  // The gather reads the light, the fill what it found; the picture and the second table the filled ones.
  for (const int layer : {0, 1, 2, 0, 3, 4}) {
    device->CreateShaderResourceView(layers_[layer], nullptr, views);
    views.ptr += view_size;
  }
  width_ = width;
  height_ = height;
  return true;
}

void DepthBlur::Draw(ID3D12GraphicsCommandList* list, const Passes& passes, UINT table, D3D12_GPU_DESCRIPTOR_HANDLE views, UINT view_size) {
  if (!layers_[0]) return;
  const auto target = [&](int layer) {
    auto handle = targets_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(layer) * target_size_;
    return handle;
  };
  const auto desc = layers_[0]->GetDesc();
  const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(desc.Width), static_cast<float>(desc.Height), 0, 1};
  const D3D12_RECT all{0, 0, static_cast<LONG>(desc.Width), static_cast<LONG>(desc.Height)};
  list->RSSetViewports(1, &viewport);
  list->RSSetScissorRects(1, &all);
  list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  // One table for the three: the first reads none of it, and each of the others the layers made before it.
  list->SetGraphicsRootDescriptorTable(table, views);
  constexpr int kFirst[kPasses] = {0, 1, 3}, kCount[kPasses] = {1, 2, 2};
  for (int i = 0; i < kPasses; ++i) {
    Turn(list, layers_ + kFirst[i], kCount[i], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const D3D12_CPU_DESCRIPTOR_HANDLE into[2] = {target(kFirst[i]), target(kFirst[i] + kCount[i] - 1)};
    list->OMSetRenderTargets(static_cast<UINT>(kCount[i]), into, FALSE, nullptr);
    list->SetPipelineState(passes.of[i]);
    list->DrawInstanced(3, 1, 0, 0);
    Turn(list, layers_ + kFirst[i], kCount[i], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  }
  views.ptr += 3ull * view_size;
  list->SetGraphicsRootDescriptorTable(table, views);
}

void DepthBlur::Release() {
  for (auto& layer : layers_) Drop(layer);
  Drop(targets_);
  width_ = height_ = 0;
}

}  // namespace gta6d
