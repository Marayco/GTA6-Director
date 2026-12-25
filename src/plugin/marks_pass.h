#pragma once

// The marks on the ground, drawn over the game's picture by the card (src/shaders/marks.ps.hlsl): pixel by pixel, and
// hidden by what the game drew in front of them. Their pipeline is made on a thread of its own, as the grade's is
// (plugin/grade_pipelines.h); until it is there, or where the driver gives none, the editor draws them itself
// (core/ground_marks.h MarkMesh).

#include <windows.h>

#include <d3d12.h>

#include "core/ground_marks.h"

namespace gta6d {

class MarksPass {
 public:
  // Whether it can draw on pictures of this format. The first time it is asked it begins to be made.
  bool Ready(ID3D12Device* device, DXGI_FORMAT format);
  // Draws the frame's marks on the target that is set, whose size is `width` x `height`, within `clip`. The frame's
  // picture lies on it as `picture` says (left, top, width, height), whether that has the picture's shape or not.
  // `depth`: the game's depth in the heap that is set, as wide and high as `size`, whose distance is
  // 1 / (value * near_less_far + far_share); with no width there is none.
  struct Depth {
    D3D12_GPU_DESCRIPTOR_HANDLE view{};
    UINT width = 0, height = 0;
    float near_less_far = 0, far_share = 0;
  };
  // Returns how many were drawn.
  int Draw(ID3D12GraphicsCommandList* list, const MarksFrame& frame, const float picture[4], const Depth& depth, float width,
           float height, const D3D12_RECT& clip) const;
  // Waits for the thread and lets go of everything. The card is done with it.
  void Release();
  // Waits for the thread alone.
  void Finish() {
    if (work_) Take();
  }

 private:
  struct Work;
  void Take();
  Work* work_ = nullptr;   // never freed by a destructor: at the process's end its thread is gone already
  DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
  ID3D12RootSignature* root_ = nullptr;
  ID3D12PipelineState* pipeline_ = nullptr;
};

}  // namespace gta6d
