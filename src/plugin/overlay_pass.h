#pragma once

// The pass that lays a film's overlays (core/overlays.h) over its finished picture: after the grade, before the editor is
// drawn, and the same for what is watched, a still and a video.
//
// It has a command list, descriptors and a copy of the picture of its own, so that whatever fails in it leaves the grade
// and the editor as they were. None of it is made before the first overlay.

#include <windows.h>

#include <d3d12.h>

#include <cstdint>
#include <string>

#include "core/overlays.h"
#include "plugin/grade_pipelines.h"

namespace gta6d {

// What the pass draws on one picture.
struct OverlayPicture {
  OverlayLayers layers;
  bool portrait = false;    // only the upright phone's part of the picture is shown
  int phone_seconds = -1;   // the viewfinder's clock, which goes over the overlays; -1 without one
  float zoom = 1;           // the viewfinder's lens, and where its badge is (core/phone_zoom_ui.h)
  float badge = 0;

  bool empty() const { return layers.count <= 0; }
};

class OverlayPass {
 public:
  static constexpr UINT kSlots = 8;   // pictures the card may still be drawing, one after the other

  // Begins to make its pipeline for pictures of this format (plugin/grade_pipelines.h). Nothing when it has.
  void Ask(ID3D12Device* device, DXGI_FORMAT format);
  bool Coming() { return problem_.empty() && !pipelines_.Made(format_); }   // asked for, and not made yet
  bool Ready() { return problem_.empty() && pipelines_.Made(format_) && pipelines_.overlays; }
  // Why there are no overlays, though they were asked for.
  const std::string& problem();

  // Whether its copy is of pictures like this one. When not, the card has to be done with it before Record.
  bool Fits(const D3D12_RESOURCE_DESC& picture) const {
    return !source_ || (width_ == picture.Width && height_ == picture.Height);
  }
  // The commands that draw `what` on `picture`, which is in the state `rest` before and after. Null when it cannot be done.
  // The card is done with the slot's last ones.
  ID3D12CommandList* Record(ID3D12Device* device, ID3D12Resource* picture, D3D12_RESOURCE_STATES rest, UINT slot, const OverlayPicture& what);
  // Ensures the internal source texture exists at (width, height) in PIXEL_SHADER_RESOURCE state and returns it alongside
  // its RTV so an earlier pass (e.g. Grade) can render directly into it and skip the full-res CopyResource.
  ID3D12Resource* SourceTarget(ID3D12Device* device, UINT width, UINT height, D3D12_CPU_DESCRIPTOR_HANDLE* rtv);
  // Records the overlay pass onto an open command list `list`. `picture` enters in `before` and exits in `after`.
  // When `in_source` is true, `source_` already holds the picture in PIXEL_SHADER_RESOURCE state.
  bool RecordOn(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* picture,
                D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after, bool in_source, UINT slot,
                const OverlayPicture& what);
  // Its own picture, for one that is not the game's (OverlaysOnPictures): in the state PIXEL_SHADER_RESOURCE.
  ID3D12Resource* Source(ID3D12Device* device, UINT width, UINT height);
  // Draws `what` on the rows from `top` on of a picture as large as the source: `target`, in the state RENDER_TARGET, is
  // those rows.
  void Draw(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* target, UINT rows, UINT top, UINT slot,
            const OverlayPicture& what);

  // Leaves it be from now on.
  void Fail(const std::string& why);
  // The card is done with it.
  void Release();
  // Waits for the thread that makes the pipeline alone.
  void Finish() { pipelines_.Finish(); }

 private:
  bool MakeRoot(ID3D12Device* device);

  GradePipelines pipelines_;
  DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
  ID3D12RootSignature* root_ = nullptr;
  ID3D12DescriptorHeap* views_ = nullptr;
  ID3D12DescriptorHeap* targets_ = nullptr;
  UINT rtv_step_ = 0;
  ID3D12Resource* numbers_ = nullptr;   // the shader's constants, a block for each slot
  uint8_t* written_ = nullptr;
  ID3D12Resource* source_ = nullptr;
  UINT64 width_ = 0;
  UINT height_ = 0;
  ID3D12CommandAllocator* allocators_[kSlots] = {};
  ID3D12Resource* rtv_cached_[kSlots] = {};
  ID3D12GraphicsCommandList* list_ = nullptr;
  std::string problem_;
};

// The same on a picture that is not on the screen: a still or a video's frame that is the mean of several of the game's,
// 16 bits a channel. In bands, so that a large still takes little memory beside its own.
class OverlaysOnPictures {
 public:
  // False with the reason when there are none to be had. Waits for the pipeline.
  bool Open(ID3D12Device* device, std::string* why);
  // False with the reason: the picture is as it was then, unless it is `spoiled`, with some of its rows drawn on.
  bool Lay(const OverlayPicture& what, uint16_t* rgb, UINT width, UINT height, std::string* why, bool* spoiled = nullptr);
  void Close();

 private:
  bool Run(std::string* why);

  OverlayPass pass_;
  ID3D12Device* device_ = nullptr;
  ID3D12CommandQueue* queue_ = nullptr;
  ID3D12CommandAllocator* allocator_ = nullptr;
  ID3D12GraphicsCommandList* list_ = nullptr;
  ID3D12Fence* fence_ = nullptr;
  HANDLE event_ = nullptr;
  UINT64 given_ = 0;
  ID3D12Resource* up_ = nullptr;     // a band on its way to the card, drawn on, and on its way back
  ID3D12Resource* band_ = nullptr;
  ID3D12Resource* down_ = nullptr;
  UINT width_ = 0;
  UINT rows_ = 0;                    // of a band
  UINT height_ = 0;
  bool stands_ = false;              // the card did not finish: none of it is let go of
};

}  // namespace gta6d
