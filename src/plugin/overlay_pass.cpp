#include "plugin/overlay_pass.h"

#include <algorithm>
#include <cstring>

#include "core/over_rows.h"

#include "core/fence_wait.h"

namespace gta6d {
namespace {

// overlays.ps.hlsl O.
struct Numbers {
  float layers[kOverlaysAtOnce][32];
  float pixel[2];
  float aspect;
  float viewfinder;
  float count;
  float portrait;
  float zoom;
  float badge;
};
static_assert(sizeof(Numbers) == 34 * 4 * sizeof(float));
constexpr UINT kBlock = (sizeof(Numbers) + D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT - 1) & ~(D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT - 1u);

constexpr DXGI_FORMAT kDeep = DXGI_FORMAT_R16G16B16A16_UNORM;
constexpr UINT kDeepPixel = 4 * sizeof(uint16_t);
constexpr UINT kBandPixels = 1u << 20;   // 8 MB up and 8 MB down
constexpr UINT64 kMaxBatchBytes = 72ull << 20;   // fits 4K RGBA16 (~63.3 MB) in one submit
constexpr DWORD kBandMs = 20000;

template <typename T>
void LetGo(T*& what) {
  if (what) what->Release();
  what = nullptr;
}

void Turn(ID3D12GraphicsCommandList* list, ID3D12Resource* what, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
  if (from == to) return;
  D3D12_RESOURCE_BARRIER turn{};
  turn.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  turn.Transition = {what, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
  list->ResourceBarrier(1, &turn);
}

void Turn2(ID3D12GraphicsCommandList* list, ID3D12Resource* a, D3D12_RESOURCE_STATES a_from, D3D12_RESOURCE_STATES a_to,
           ID3D12Resource* b, D3D12_RESOURCE_STATES b_from, D3D12_RESOURCE_STATES b_to) {
  D3D12_RESOURCE_BARRIER turns[2] = {};
  UINT count = 0;
  if (a_from != a_to) {
    turns[count].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    turns[count].Transition = {a, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a_from, a_to};
    ++count;
  }
  if (b_from != b_to) {
    turns[count].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    turns[count].Transition = {b, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, b_from, b_to};
    ++count;
  }
  if (count) list->ResourceBarrier(count, turns);
}

ID3D12Resource* Buffer(ID3D12Device* device, D3D12_HEAP_TYPE type, UINT64 size) {
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = type;
  D3D12_RESOURCE_DESC room{};
  room.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  room.Width = size;
  room.Height = room.DepthOrArraySize = room.MipLevels = 1;
  room.SampleDesc.Count = 1;
  room.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  ID3D12Resource* made = nullptr;
  const auto state = type == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_GENERIC_READ;
  return SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &room, state, nullptr, IID_PPV_ARGS(&made))) ? made : nullptr;
}

ID3D12Resource* Texture(ID3D12Device* device, DXGI_FORMAT format, UINT width, UINT height, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC desc{};
  desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  desc.Width = width;
  desc.Height = height;
  desc.DepthOrArraySize = desc.MipLevels = 1;
  desc.Format = format;
  desc.SampleDesc.Count = 1;
  desc.Flags = flags;
  ID3D12Resource* made = nullptr;
  return SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&made))) ? made : nullptr;
}

}  // namespace

bool OverlayPass::MakeRoot(ID3D12Device* device) {
  D3D12_DESCRIPTOR_RANGE range{};
  range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
  range.NumDescriptors = 1;
  D3D12_ROOT_PARAMETER parameters[2] = {};
  parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
  parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  parameters[1].DescriptorTable = {1, &range};
  parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  D3D12_STATIC_SAMPLER_DESC sampler{};
  sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
  sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
  sampler.MaxLOD = D3D12_FLOAT32_MAX;
  sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  const D3D12_ROOT_SIGNATURE_DESC root{2, parameters, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
  ID3DBlob* blob = nullptr;
  const bool made = SUCCEEDED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr)) &&
                    SUCCEEDED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root_)));
  LetGo(blob);
  return made;
}

void OverlayPass::Ask(ID3D12Device* device, DXGI_FORMAT format) {
  if (format_ == format || !problem_.empty()) return;
  format_ = format;
  if (!root_ && !MakeRoot(device)) return Fail("Direct3D 12 gives no root signature for them");
  pipelines_.AskOverlays(device, root_, format);
}

const std::string& OverlayPass::problem() {
  if (problem_.empty() && format_ != DXGI_FORMAT_UNKNOWN && pipelines_.Made(format_) && !pipelines_.overlays) {
    Fail("Direct3D 12 gives no pipeline for them");
  }
  return problem_;
}

void OverlayPass::Fail(const std::string& why) {
  if (problem_.empty()) problem_ = why;
}

ID3D12Resource* OverlayPass::Source(ID3D12Device* device, UINT width, UINT height) {
  if (source_ && width_ == width && height_ == height) return source_;
  LetGo(source_);
  source_ = Texture(device, format_, width, height, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  if (!source_) return nullptr;
  width_ = width;
  height_ = height;
  if (!views_) {
    D3D12_DESCRIPTOR_HEAP_DESC views{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    D3D12_DESCRIPTOR_HEAP_DESC targets{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kSlots + 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    const D3D12_RANGE unread{0, 0};
    numbers_ = Buffer(device, D3D12_HEAP_TYPE_UPLOAD, static_cast<UINT64>(kBlock) * kSlots);
    if (!numbers_ || FAILED(numbers_->Map(0, &unread, reinterpret_cast<void**>(&written_))) ||
        FAILED(device->CreateDescriptorHeap(&targets, IID_PPV_ARGS(&targets_))) ||
        FAILED(device->CreateDescriptorHeap(&views, IID_PPV_ARGS(&views_)))) {
      LetGo(source_);
      LetGo(numbers_);
      LetGo(targets_);
      written_ = nullptr;
      return nullptr;
    }
    rtv_step_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  }
  device->CreateShaderResourceView(source_, nullptr, views_->GetCPUDescriptorHandleForHeapStart());
  auto source_rtv = targets_->GetCPUDescriptorHandleForHeapStart();
  source_rtv.ptr += static_cast<SIZE_T>(kSlots) * rtv_step_;
  device->CreateRenderTargetView(source_, nullptr, source_rtv);
  return source_;
}

ID3D12Resource* OverlayPass::SourceTarget(ID3D12Device* device, UINT width, UINT height, D3D12_CPU_DESCRIPTOR_HANDLE* rtv) {
  if (!Source(device, width, height)) return nullptr;
  if (rtv) {
    auto handle = targets_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(kSlots) * rtv_step_;
    *rtv = handle;
  }
  return source_;
}

void OverlayPass::Draw(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* target, UINT rows, UINT top, UINT slot,
                       const OverlayPicture& what) {
  Numbers numbers{};
  static_assert(sizeof(numbers.layers) == sizeof(what.layers.layer));
  std::memcpy(numbers.layers, what.layers.layer, sizeof(numbers.layers));
  numbers.pixel[0] = 1.0f / static_cast<float>(width_);
  numbers.pixel[1] = 1.0f / static_cast<float>(height_);
  numbers.aspect = static_cast<float>(width_) / static_cast<float>(height_);
  numbers.viewfinder = static_cast<float>(what.phone_seconds + 1);
  numbers.count = static_cast<float>(what.layers.count);
  numbers.portrait = what.portrait ? 1.0f : 0.0f;
  numbers.zoom = what.zoom;
  numbers.badge = what.badge;
  std::memcpy(written_ + slot * kBlock, &numbers, sizeof(numbers));
  auto at = targets_->GetCPUDescriptorHandleForHeapStart();
  at.ptr += static_cast<SIZE_T>(slot) * rtv_step_;
  if (rtv_cached_[slot] != target) {
    device->CreateRenderTargetView(target, nullptr, at);
    rtv_cached_[slot] = target;
  }
  const D3D12_VIEWPORT viewport{0, -static_cast<float>(top), static_cast<float>(width_), static_cast<float>(height_), 0, 1};
  const D3D12_RECT all{0, 0, static_cast<LONG>(width_), static_cast<LONG>(rows)};
  list->RSSetViewports(1, &viewport);
  list->RSSetScissorRects(1, &all);
  list->OMSetRenderTargets(1, &at, FALSE, nullptr);
  list->SetGraphicsRootSignature(root_);
  list->SetDescriptorHeaps(1, &views_);
  list->SetGraphicsRootConstantBufferView(0, numbers_->GetGPUVirtualAddress() + slot * kBlock);
  list->SetGraphicsRootDescriptorTable(1, views_->GetGPUDescriptorHandleForHeapStart());
  list->SetPipelineState(pipelines_.overlays);
  list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  list->DrawInstanced(3, 1, 0, 0);
}

bool OverlayPass::RecordOn(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* picture,
                           D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after, bool in_source, UINT slot,
                           const OverlayPicture& what) {
  if (slot >= kSlots || !Ready() || !list || !picture) return false;
  const D3D12_RESOURCE_DESC desc = picture->GetDesc();
  if (!Source(device, static_cast<UINT>(desc.Width), desc.Height)) {
    Fail("the graphics card has no room for them");
    return false;
  }
  if (!in_source) {
    Turn2(list, picture, before, D3D12_RESOURCE_STATE_COPY_SOURCE, source_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
          D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyResource(source_, picture);
    Turn2(list, source_, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, picture,
          D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
  } else {
    Turn(list, picture, before, D3D12_RESOURCE_STATE_RENDER_TARGET);
  }
  Draw(device, list, picture, desc.Height, 0, slot, what);
  Turn(list, picture, D3D12_RESOURCE_STATE_RENDER_TARGET, after);
  return true;
}

ID3D12CommandList* OverlayPass::Record(ID3D12Device* device, ID3D12Resource* picture, D3D12_RESOURCE_STATES rest, UINT slot,
                                       const OverlayPicture& what) {
  if (slot >= kSlots || !Ready() || !picture) return nullptr;
  const D3D12_RESOURCE_DESC desc = picture->GetDesc();
  if (!Source(device, static_cast<UINT>(desc.Width), desc.Height)) {
    Fail("the graphics card has no room for them");
    return nullptr;
  }
  ID3D12CommandAllocator*& allocator = allocators_[slot];
  if (!allocator && FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)))) {
    Fail("Direct3D 12 gives no command allocator for them");
    return nullptr;
  }
  if (FAILED(allocator->Reset())) return nullptr;
  if (!list_) {
    if (FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, nullptr, IID_PPV_ARGS(&list_)))) {
      Fail("Direct3D 12 gives no command list for them");
      return nullptr;
    }
  } else if (FAILED(list_->Reset(allocator, nullptr))) {
    Fail("their command list is not to be used again");
    return nullptr;
  }
  if (!RecordOn(device, list_, picture, rest, rest, false, slot, what) || FAILED(list_->Close())) {
    Fail("their commands are not taken");
    return nullptr;
  }
  return list_;
}

void OverlayPass::Release() {
  pipelines_.Release();
  LetGo(root_);
  LetGo(views_);
  LetGo(targets_);
  LetGo(numbers_);
  LetGo(source_);
  for (auto& allocator : allocators_) LetGo(allocator);
  LetGo(list_);
  *this = OverlayPass();
}

bool OverlaysOnPictures::Open(ID3D12Device* device, std::string* why) {
  Close();
  device_ = device;
  device_->AddRef();
  const D3D12_COMMAND_QUEUE_DESC queue{};
  event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (!event_ || FAILED(device_->CreateCommandQueue(&queue, IID_PPV_ARGS(&queue_))) ||
      FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_))) ||
      FAILED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_, nullptr, IID_PPV_ARGS(&list_))) ||
      FAILED(list_->Close()) || FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)))) {
    *why = "Direct3D 12 gives no command queue for them";
    Close();
    return false;
  }
  pass_.Ask(device_, kDeep);
  pass_.Finish();
  if (pass_.Ready()) return true;
  *why = pass_.problem();
  Close();
  return false;
}

// Gives the card the list and waits for it.
bool OverlaysOnPictures::Run(std::string* why) {
  if (FAILED(list_->Close())) {
    *why = "their commands are not taken";
    return false;
  }
  ID3D12CommandList* lists[] = {list_};
  queue_->ExecuteCommandLists(1, lists);
  if (FAILED(queue_->Signal(fence_, ++given_)) || !WaitForFenceValue(fence_, given_, event_, kBandMs)) {
    stands_ = SUCCEEDED(device_->GetDeviceRemovedReason());
    *why = "the graphics card did not draw them in time";
    return false;
  }
  if (FAILED(device_->GetDeviceRemovedReason())) {
    *why = "the graphics card was lost";
    return false;
  }
  if (SUCCEEDED(allocator_->Reset()) && SUCCEEDED(list_->Reset(allocator_, nullptr))) return true;
  *why = "their command list is not to be used again";
  return false;
}

bool OverlaysOnPictures::Lay(const OverlayPicture& what, uint16_t* rgb, UINT width, UINT height, std::string* why, bool* spoiled) {
  if (what.empty() && what.phone_seconds < 0) return true;
  if (!pass_.Ready() || stands_ || !width || !height) {
    *why = "they were not made ready";
    return false;
  }
  constexpr UINT kMost = D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION;
  if (width > kMost || height > kMost) {
    *why = "the picture is larger than the " + std::to_string(kMost) + " pixels across that they can be drawn on";
    return false;
  }
  const UINT pitch = (width * kDeepPixel + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u);
  if (!down_ || width_ != width || height_ != height) {
    LetGo(up_);
    LetGo(band_);
    LetGo(down_);
    width_ = width;
    height_ = height;
    // Size band_ up to batch_rows (full 4K frame in 1 pass when <= kMaxBatchBytes), falling back to banded only on OOM (OPT-11).
    UINT batch_rows = height;
    if (static_cast<UINT64>(pitch) * height > kMaxBatchBytes) {
      UINT cap = std::max(1u, static_cast<UINT>(kMaxBatchBytes / pitch));
      if (cap > 1 && cap < height && (cap & 1u) != 0) --cap;
      batch_rows = std::min(height, cap);
    }
    rows_ = batch_rows;
    band_ = Texture(device_, kDeep, width, rows_, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    if (!band_) {
      rows_ = std::clamp(kBandPixels / width, 1u, height);
      if (rows_ > 1 && rows_ < height && (rows_ & 1u) != 0) --rows_;
      if (batch_rows > rows_) batch_rows = (batch_rows / rows_) * rows_;
      band_ = Texture(device_, kDeep, width, rows_, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    }
    if (band_) {
      up_ = Buffer(device_, D3D12_HEAP_TYPE_UPLOAD, static_cast<UINT64>(pitch) * batch_rows);
      if (up_) down_ = Buffer(device_, D3D12_HEAP_TYPE_READBACK, static_cast<UINT64>(pitch) * batch_rows);
      if ((!up_ || !down_) && batch_rows > rows_) {
        LetGo(up_);
        LetGo(down_);
        up_ = Buffer(device_, D3D12_HEAP_TYPE_UPLOAD, static_cast<UINT64>(pitch) * rows_);
        if (up_) down_ = Buffer(device_, D3D12_HEAP_TYPE_READBACK, static_cast<UINT64>(pitch) * rows_);
      }
    }
  }
  ID3D12Resource* const source = down_ ? pass_.Source(device_, width, height) : nullptr;
  if (!source) {
    *why = "the graphics card has no room for them";
    return false;
  }
  if (FAILED(allocator_->Reset()) || FAILED(list_->Reset(allocator_, nullptr))) {
    *why = "their command list is not to be used again";
    return false;
  }
  const auto batch_cap = [&](ID3D12Resource* resource) {
    UINT cap = std::min(height, std::max(rows_, static_cast<UINT>(resource->GetDesc().Width / pitch)));
    if (cap < height && cap > rows_) cap = (cap / rows_) * rows_;
    return cap;
  };
  const UINT up_cap = batch_cap(up_);
  const UINT down_cap = batch_cap(down_);
  D3D12_TEXTURE_COPY_LOCATION whole{}, band{}, buffer{};
  whole.pResource = source;
  band.pResource = band_;
  whole.Type = band.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  buffer.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  // The whole picture to the card first: an overlay may bring any part of it anywhere.
  // The last upload chunk stays open in the command list so the first draw batch shares the same submit.
  for (UINT top = 0; top < height; top += up_cap) {
    const UINT rows = std::min(up_cap, height - top);
    const D3D12_RANGE unread{0, 0};
    uint8_t* at = nullptr;
    if (FAILED(up_->Map(0, &unread, reinterpret_cast<void**>(&at)))) {
      *why = "the picture could not be given to the graphics card";
      return false;
    }
    OverRows(rows, [&](uint32_t from, uint32_t end) {
      for (uint32_t y = from; y < end; ++y) {
        const uint16_t* from_p = rgb + static_cast<size_t>(top + y) * width * 3;
        uint16_t* to_p = reinterpret_cast<uint16_t*>(at + static_cast<size_t>(y) * pitch);
        for (UINT x = 0; x < width; ++x, from_p += 3, to_p += 4) {
          to_p[0] = from_p[0];
          to_p[1] = from_p[1];
          to_p[2] = from_p[2];
          to_p[3] = 65535;
        }
      }
    });
    up_->Unmap(0, nullptr);
    buffer.pResource = up_;
    buffer.PlacedFootprint.Offset = 0;
    buffer.PlacedFootprint.Footprint = {kDeep, width, rows, 1, pitch};
    Turn(list_, source, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    list_->CopyTextureRegion(&whole, 0, top, 0, &buffer, nullptr);
    Turn(list_, source, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    if (top + rows < height && !Run(why)) return false;
  }
  for (UINT batch_top = 0; batch_top < height; batch_top += down_cap) {
    const UINT batch_end = std::min(height, batch_top + down_cap);
    for (UINT top = batch_top; top < batch_end; top += rows_) {
      const UINT rows = std::min(rows_, batch_end - top);
      Turn(list_, band_, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
      pass_.Draw(device_, list_, band_, rows, top, 0, what);
      Turn(list_, band_, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
      buffer.pResource = down_;
      buffer.PlacedFootprint.Offset = static_cast<UINT64>(top - batch_top) * pitch;
      buffer.PlacedFootprint.Footprint = {kDeep, width, rows, 1, pitch};
      const D3D12_BOX box{0, 0, 0, width, rows, 1};
      list_->CopyTextureRegion(&buffer, 0, 0, 0, &band, &box);
    }
    if (!Run(why)) return false;
    const UINT batch_rows = batch_end - batch_top;
    const D3D12_RANGE read{0, static_cast<SIZE_T>(pitch) * batch_rows}, wrote{0, 0};
    uint8_t* at = nullptr;
    if (FAILED(down_->Map(0, &read, reinterpret_cast<void**>(&at)))) {
      *why = "the picture could not be read back";
      return false;
    }
    if (spoiled) *spoiled = true;   // until all of it is
    OverRows(batch_rows, [&](uint32_t from, uint32_t end) {
      for (uint32_t y = from; y < end; ++y) {
        const uint16_t* from_p = reinterpret_cast<const uint16_t*>(at + static_cast<size_t>(y) * pitch);
        uint16_t* to_p = rgb + static_cast<size_t>(batch_top + y) * width * 3;
        for (UINT x = 0; x < width; ++x, from_p += 4, to_p += 3) {
          to_p[0] = from_p[0];
          to_p[1] = from_p[1];
          to_p[2] = from_p[2];
        }
      }
    });
    down_->Unmap(0, &wrote);
  }
  if (spoiled) *spoiled = false;
  list_->Close();   // one that stays open is found out by the next picture's Reset
  return true;
}

void OverlaysOnPictures::Close() {
  if (stands_) pass_.Finish();   // the card may still use the rest: it stays where it is
  else {
    pass_.Release();
    LetGo(up_);
    LetGo(band_);
    LetGo(down_);
    LetGo(list_);
    LetGo(allocator_);
    LetGo(fence_);
    LetGo(queue_);
    LetGo(device_);
    if (event_) CloseHandle(event_);
  }
  *this = OverlaysOnPictures();
}

}  // namespace gta6d
