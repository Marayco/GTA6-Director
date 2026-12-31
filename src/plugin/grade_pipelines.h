#pragma once

// The pipelines of the grade's pass, of the tire smoke under it and of its depth of field (plugin/overlay.cpp
// GradeFrame), made on a thread of their own. So is the one of the overlays (plugin/overlay_pass.h).
//
// The graphics driver makes a shader it has not seen before into the card's own code within the call that makes the
// pipeline. For these it takes 2 to 5 seconds (measured on 2026-12-22; 10 to 100 ms once the driver has them in its
// cache, until it or the plugin is updated), and the thread that asks is the one that presents the game's frames: the
// first look put on a film stopped the game for as long (with hardly any memory free, 14 seconds). So they are asked
// for here as soon as the device is known, and until they come the picture goes out without its look. No frame is read
// meanwhile, for a still or a video: who asks for one waits (plugin/overlay.cpp, g_without_look).

#include <windows.h>

#include <d3d12.h>

#include "plugin/depth_blur.h"
#include "plugin/motion_reach.h"

namespace gta6d {

class GradePipelines {
 public:
  // Null where the driver gave none, and until Made.
  ID3D12PipelineState* grade = nullptr;
  ID3D12PipelineState* smoke = nullptr;
  ID3D12PipelineState* flare = nullptr;   // plugin/flare_lights.h
  DepthBlur::Passes blur;
  MotionReach::Passes reach;
  ID3D12PipelineState* overlays = nullptr;   // AskOverlays

  // Begins to make them for pictures of this format. Does nothing when they are made, or being made, for it.
  void Ask(ID3D12Device* device, ID3D12RootSignature* root, DXGI_FORMAT format);
  // The same for the overlays' alone: only a film that has any asks for it.
  void AskOverlays(ID3D12Device* device, ID3D12RootSignature* root, DXGI_FORMAT format);
  bool For(DXGI_FORMAT format) const { return format_ == format; }
  // Whether they are done being made for this format. False when they were not asked for.
  bool Made(DXGI_FORMAT format);
  bool Coming() const { return work_ != nullptr; }   // asked for, and not found made yet
  // Waits for the thread and lets go of them. The card is done with them.
  void Release();
  // Waits for the thread alone.
  void Finish() {
    if (work_) Take();
  }

 private:
  struct Work;
  void Begin(ID3D12Device* device, ID3D12RootSignature* root, DXGI_FORMAT format,
             void (*make)(Work* work, ID3D12Device* device, ID3D12RootSignature* root, DXGI_FORMAT format));
  void Take();
  Work* work_ = nullptr;   // never freed by a destructor: at the process's end its thread is gone already
  DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
};

}  // namespace gta6d
