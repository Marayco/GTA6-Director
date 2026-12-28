#include "plugin/frame_burst.h"

#include <windows.h>

#include <d3d12.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <vector>

#include "plugin/fly.h"
#include "plugin/game_clock.h"
#include "plugin/overlay.h"

namespace gta6d::frame_burst {
namespace {

struct Shot {
  uint64_t present = 0, tick = 0;
  double ms = 0;
  uint32_t frame = 0, frame_at_tick = 0;   // the game's timers' count, now and at that tick
  double in_picture = 0;                   // the frame taken for the one in the picture, or between two
  int poses = 0;
  fly::GivenPose given[8];   // the camera's, the newest first
};

struct Burst {
  int count = 0, at[2] = {}, size[2] = {};
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  UINT pitch = 0;
  UINT64 each = 0;   // bytes from one picture to the next
  ID3D12Resource* read = nullptr;
  std::vector<ID3D12CommandAllocator*> allocators;
  ID3D12GraphicsCommandList* list = nullptr;
  ID3D12Fence* fence = nullptr;
  std::vector<Shot> shots;
  std::string error;
  bool made = false;
};

std::mutex g_mutex;   // g_burst, while pictures are taken and while it is taken apart
Burst g_burst;
std::atomic<bool> g_wanted{false};

template <typename T>
void Let(T*& one) {
  if (one) one->Release();
  one = nullptr;
}

void Clear(Burst* burst) {
  for (auto*& allocator : burst->allocators) Let(allocator);
  Let(burst->list);
  Let(burst->read);
  Let(burst->fence);
  *burst = Burst{};
}

bool Make(Burst* b, ID3D12Device* device, const D3D12_RESOURCE_DESC& desc) {
  b->format = desc.Format;
  const int width = static_cast<int>(desc.Width), height = static_cast<int>(desc.Height);
  b->at[0] = std::clamp(b->at[0], 0, width - 1);
  b->at[1] = std::clamp(b->at[1], 0, height - 1);
  b->size[0] = std::clamp(b->size[0], 1, width - b->at[0]);
  b->size[1] = std::clamp(b->size[1], 1, height - b->at[1]);
  const bool four = desc.Format == DXGI_FORMAT_R10G10B10A2_UNORM || desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM ||
                    desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM || desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
                    desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
  if (!four) return false;
  const auto up = [](UINT64 value, UINT64 to) { return (value + to - 1) / to * to; };
  b->pitch = static_cast<UINT>(up(static_cast<UINT64>(b->size[0]) * 4, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT));
  b->each = up(static_cast<UINT64>(b->pitch) * b->size[1], D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_READBACK;
  D3D12_RESOURCE_DESC bytes{};
  bytes.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  bytes.Width = b->each * b->count;
  bytes.Height = bytes.DepthOrArraySize = bytes.MipLevels = 1;
  bytes.SampleDesc.Count = 1;
  bytes.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bytes, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                             IID_PPV_ARGS(&b->read))) ||
      FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&b->fence)))) {
    return false;
  }
  b->allocators.assign(static_cast<size_t>(b->count), nullptr);
  for (auto*& allocator : b->allocators) {
    if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)))) return false;
  }
  if (FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, b->allocators[0], nullptr, IID_PPV_ARGS(&b->list)))) return false;
  return SUCCEEDED(b->list->Close());
}

void Turn(ID3D12GraphicsCommandList* list, ID3D12Resource* buffer, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
  D3D12_RESOURCE_BARRIER barrier{};
  barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  barrier.Transition.pResource = buffer;
  barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  barrier.Transition.StateBefore = before;
  barrier.Transition.StateAfter = after;
  list->ResourceBarrier(1, &barrier);
}

}  // namespace

bool Wanted() { return g_wanted.load(std::memory_order_acquire); }

void Take(ID3D12Device* device, ID3D12CommandQueue* queue, ID3D12Resource* buffer, uint64_t present) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_wanted.load()) return;
  Burst& b = g_burst;
  if (!b.made) {   // the picture this one is made in is late for it: the next is the first
    b.made = true;
    if (!Make(&b, device, buffer->GetDesc())) {
      b.error = "Direct3D 12 gives no memory for the pictures, or they are of a format that is not read";
      g_wanted.store(false, std::memory_order_release);
    }
    return;
  }
  ID3D12CommandAllocator* const allocator = b.allocators[b.shots.size()];
  if (FAILED(b.list->Reset(allocator, nullptr))) {
    b.error = "a picture could not be copied";
    g_wanted.store(false, std::memory_order_release);
    return;
  }
  Turn(b.list, buffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
  D3D12_TEXTURE_COPY_LOCATION to{}, from{};
  to.pResource = b.read;
  to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  to.PlacedFootprint.Offset = b.each * b.shots.size();
  to.PlacedFootprint.Footprint = {b.format, static_cast<UINT>(b.size[0]), static_cast<UINT>(b.size[1]), 1, b.pitch};
  from.pResource = buffer;
  from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  const D3D12_BOX box{static_cast<UINT>(b.at[0]), static_cast<UINT>(b.at[1]), 0, static_cast<UINT>(b.at[0] + b.size[0]),
                      static_cast<UINT>(b.at[1] + b.size[1]), 1};
  b.list->CopyTextureRegion(&to, 0, 0, 0, &from, &box);
  Turn(b.list, buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
  b.list->Close();
  ID3D12CommandList* lists[] = {b.list};
  queue->ExecuteCommandLists(1, lists);
  LARGE_INTEGER now, hz;
  QueryPerformanceCounter(&now);
  QueryPerformanceFrequency(&hz);
  b.shots.push_back({present, game_clock::Ticks(), static_cast<double>(now.QuadPart) * 1000.0 / static_cast<double>(hz.QuadPart),
                     game_clock::FramesNow(), game_clock::FramesAtTick(),
                     overlay::MomentInPicture()});
  b.shots.back().poses = fly::GivenLately(b.shots.back().given, 8);
  if (static_cast<int>(b.shots.size()) < b.count) return;
  queue->Signal(b.fence, 1);
  g_wanted.store(false, std::memory_order_release);
}

bool Run(int count, const int at[2], const int size[2], const std::string& path, std::string* error) {
  static std::mutex one_at_a_time;
  std::lock_guard<std::mutex> turn(one_at_a_time);
  if (count < 1 || count > kMost) {
    *error = "from 1 to 240 pictures";
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    Clear(&g_burst);
    g_burst.count = count;
    std::copy_n(at, 2, g_burst.at);
    std::copy_n(size, 2, g_burst.size);
    g_wanted.store(true, std::memory_order_release);
  }
  const ULONGLONG until = GetTickCount64() + 5000 + static_cast<ULONGLONG>(count) * 200;
  const auto copied = [] {
    std::lock_guard<std::mutex> lock(g_mutex);
    return !g_wanted.load() && (!g_burst.error.empty() || (g_burst.fence && g_burst.fence->GetCompletedValue() >= 1));
  };
  while (!copied() && GetTickCount64() < until) Sleep(10);
  std::lock_guard<std::mutex> lock(g_mutex);
  Burst& b = g_burst;
  const bool all = !g_wanted.exchange(false) && b.error.empty();
  if (!all) {
    *error = b.error.empty() ? "too few pictures were presented" : b.error;
    // The card may still be copying the last of them.
    Sleep(200);
    Clear(&b);
    return false;
  }
  bool ok = false;
  void* mapped = nullptr;
  FILE* file = nullptr;
  if (SUCCEEDED(b.read->Map(0, nullptr, &mapped)) && fopen_s(&file, path.c_str(), "wb") == 0 && file) {
    std::fprintf(file, "pictures %d format %d size %d %d\n", count, static_cast<int>(b.format), b.size[0], b.size[1]);
    for (const Shot& shot : b.shots) {
      std::fprintf(file, "%llu %.3f %llu %u %u %.*f", static_cast<unsigned long long>(shot.present), shot.ms,
                   static_cast<unsigned long long>(shot.tick), shot.frame, shot.frame_at_tick,
                   shot.in_picture == std::floor(shot.in_picture) ? 0 : 3, shot.in_picture);
      for (int i = 0; i < shot.poses; ++i) {
        std::fprintf(file, " %.5f,%.3f,%llu", shot.given[i].yaw, shot.given[i].ms, static_cast<unsigned long long>(shot.given[i].frame));
      }
      std::fputc('\n', file);
    }
    ok = true;
    for (int i = 0; i < count && ok; ++i) {
      for (int y = 0; y < b.size[1] && ok; ++y) {
        ok = std::fwrite(static_cast<const char*>(mapped) + b.each * i + static_cast<UINT64>(b.pitch) * y, 4, static_cast<size_t>(b.size[0]), file) ==
             static_cast<size_t>(b.size[0]);
      }
    }
  }
  if (file) std::fclose(file);
  if (mapped) {
    const D3D12_RANGE none{0, 0};
    b.read->Unmap(0, &none);
  }
  if (!ok) *error = "the pictures could not be written to " + path;
  Clear(&b);
  return ok;
}

}  // namespace gta6d::frame_burst
