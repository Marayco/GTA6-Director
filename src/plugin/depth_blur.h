#pragma once

// The editor's depth of field, drawn within the grade's pass (plugin/overlay.cpp GradeFrame; core/lens.h says how large
// each place's disc is).
//
// It is made in two ways. For a still or a video each pixel of the picture looks at up to 256 places around it (depthBlur),
// wherever a picture's frames have enough of them for its largest discs (core/lens.h TooFewLooks). That took the card 4 ms
// of every frame while the person worked and played (1920 x 1080, long lens, measured on its own on 2026-12-22), an eighth
// of a frame at 30 a second, and a small light's disc still showed its looks as a pattern. So all else is made in four
// small passes (DepthBlur, 0.9 ms with everything out of focus): the picture and its discs at half its size; the gather, in
// which the sixteen pixels of a cell each take other places of one pattern; a fill, which puts together what a cell found;
// and the picture, joined from those by the disc of each of its own pixels (joinedBlur), so that what is in focus stays as
// sharp as it was.
//
// The shaders are src/shaders: depth_of_field.hlsli what the grade's and the passes' share, blur_*.hlsl the passes.

#include <windows.h>

#include <d3d12.h>

#include <string>

namespace gta6d {

class DepthBlur {
 public:
  static constexpr UINT kViews = 6;   // descriptors in the caller's heap: three for each of two tables at t4

  // The passes' pipelines, the caller's own (plugin/grade_pipelines.h). `root` is the grade's: constants at b0, the
  // picture at t0, the depth at t3, and a table of three from t4. All of them, or false and none.
  struct Passes {
    ID3D12PipelineState* of[3] = {};
  };
  static bool MakePasses(ID3D12Device* device, ID3D12RootSignature* root, Passes* passes);

  // Makes the layers for a picture this large. `views`: the first of kViews descriptors, `view_size` apart, in the heap
  // that is set when they are drawn. The caller sees to it that the card is done with the ones before. False and why on
  // a failure.
  bool Make(ID3D12Device* device, UINT width, UINT height, D3D12_CPU_DESCRIPTOR_HANDLE views, UINT view_size, std::string* why);
  bool Fits(UINT width, UINT height) const { return width_ == width && height_ == height; }
  // Draws them. The root signature, the heap, the constants, the picture and the depth are set; `table` is the layers'
  // root parameter, which is left with what joinedBlur reads. The caller sets its target, viewport and pipeline after.
  void Draw(ID3D12GraphicsCommandList* list, const Passes& passes, UINT table, D3D12_GPU_DESCRIPTOR_HANDLE views, UINT view_size);
  void Release();

 private:
  // 0 the light and the discs, 1 and 2 the gather's surface and what lies over it, 3 and 4 those filled.
  static constexpr int kLayers = 5, kPasses = 3;
  ID3D12Resource* layers_[kLayers] = {};
  ID3D12DescriptorHeap* targets_ = nullptr;
  UINT target_size_ = 0, width_ = 0, height_ = 0;
};

}  // namespace gta6d
