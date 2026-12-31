#pragma once

// Which way things go over each part of the picture while the window's shutter is open (shaders/open_shutter.hlsli): something that goes
// across is seen beside itself too, and a place there has to know of it. A small picture of the longest way within each of 64 by 36
// parts (motion_most.ps.hlsl), and one of the longest that comes over the part from anywhere (motion_spread.ps.hlsl).

#include <windows.h>

#include <d3d12.h>

namespace gta6d {

class MotionReach {
 public:
  static constexpr UINT kAcross = 64, kDown = 36;   // open_shutter.hlsli kParts
  static constexpr UINT kViews = 2;                 // t10 and t11
  struct Passes {
    ID3D12PipelineState* most = nullptr;
    ID3D12PipelineState* spread = nullptr;
  };
  static bool MakePasses(ID3D12Device* device, ID3D12RootSignature* root, Passes* passes);

  // `views`: the first of its two in the heap that is set when it is drawn. False when it cannot be made.
  bool Make(ID3D12Device* device, D3D12_CPU_DESCRIPTOR_HANDLE views, UINT view_size);
  // With the grade's root signature, heap, constants and tables set. The caller sets its own target, viewport and pipeline after.
  void Draw(ID3D12GraphicsCommandList* list, const Passes& passes);
  void Release();

 private:
  ID3D12Resource* parts_[2] = {};
  ID3D12DescriptorHeap* targets_ = nullptr;
  UINT target_size_ = 0;
};

}  // namespace gta6d
