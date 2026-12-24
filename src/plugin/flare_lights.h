#pragma once

// The lights a lens flare comes from: a small picture of what is bright in the game's frame, a cell for each 24 pixels of a
// 1080-line one (src/shaders/flare_find.ps.hlsl), drawn before the grade's own pass, whose vertices gather the strongest lights
// from it (grade.vs.hlsl). All of a flare comes from the frame it is on: the same frame has the same flare in a still, in a video
// and while it is watched.

#include <windows.h>

#include <d3d12.h>

namespace gta6d {

class FlareLights {
 public:
  static constexpr UINT kAcross = 80, kDown = 45;   // flare.hlsli kFlareCells
  static constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R32G32B32A32_FLOAT;

  // `view`: its descriptor in the heap that is set when it is drawn. False when it cannot be made.
  bool Make(ID3D12Device* device, D3D12_CPU_DESCRIPTOR_HANDLE view);
  // Draws it with the grade's root signature, heap, constants and picture set. The caller sets its own target, viewport and
  // pipeline after.
  void Draw(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline);
  void Release();

 private:
  ID3D12Resource* cells_ = nullptr;
  ID3D12DescriptorHeap* target_ = nullptr;
};

}  // namespace gta6d
