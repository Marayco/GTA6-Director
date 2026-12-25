#pragma once

// The film's LUT (core/cube_lut.h) on the graphics card: its table as a small 3D texture the grade's pass reads point by
// point (src/shaders/lut.hlsli). Made when a film's LUT is first drawn with and kept until another takes its place.

#include <windows.h>

#include <d3d12.h>

#include <cstdint>

#include "core/cube_lut.h"

namespace gta6d {

class LutTexture {
 public:
  // Whether `lut` is the one it has, or one that could not be made: that is not tried again every frame.
  bool Settled(const CubeLut& lut) const { return id_ == lut.id; }
  // Whether it can be drawn with.
  bool Shows(const CubeLut& lut) const { return table_ && id_ == lut.id; }
  // Puts `lut` in the place of the one before, which the card must be done with. `list` copies it before what draws with
  // it; `view` is its descriptor in the heap that is set then. False when it cannot be made: the view is then of nothing.
  bool Make(ID3D12Device* device, ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE view, const CubeLut& lut);
  // The commands that copied it were never given to the card.
  void Lost() { id_ = 0; }
  // A view of nothing, which the pass is given while there is no LUT.
  static void NoView(ID3D12Device* device, D3D12_CPU_DESCRIPTOR_HANDLE view);
  void Release();

 private:
  ID3D12Resource* table_ = nullptr;
  ID3D12Resource* upload_ = nullptr;   // what it is copied from
  uint64_t id_ = 0;
};

}  // namespace gta6d
