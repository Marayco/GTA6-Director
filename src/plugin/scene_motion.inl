// How far each pixel went since the frame before, in pixels, which the game works out for its upscaler (whose MV.Scale it gives as 1): a
// texture of two halves at the size it renders in, the same as its depth (scene_depth.inl). It is copied as that is, on the game's own list, when it becomes readable.
namespace scene_motion {
std::atomic<float> open_seconds{0};     // a video's shutter, for the window; 0: none is wanted
std::atomic<int> preview_taps{20};      // max shader taps for real-time viewport preview (6/12/20/32)
std::atomic<uint64_t> last_copy{0};
ID3D12Resource* texture = nullptr;
UINT64 wide = 0;                        // of it
UINT high = 0;
ID3D12Resource* retired = nullptr;      // as scene_depth's. All under its mutex
uint64_t retired_at = 0;
uint32_t generation = 0;

bool Wanted() {
  return open_seconds.load(std::memory_order_acquire) > 0 && scene_depth::enabled.load() &&
         (g_visible.load() || fly::Get().flying) && !g_broken.load();
}
bool Available() {
  const auto frame = last_copy.load();
  return frame && PresentCount() - frame <= 2 * static_cast<uint64_t>(game_clock::PicturesEachFrame());
}

// Whether a texture of that kind may be it.
bool Fits(const D3D12_RESOURCE_DESC& d) {
  return d.Format == DXGI_FORMAT_R16G16_FLOAT && d.MipLevels == 1 && d.DepthOrArraySize == 1 && d.SampleDesc.Count == 1 &&
         d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && DepthSizeTaken(d.Width, d.Height) &&
         RenderedFor(d.Width, d.Height, g_width.load(), g_height.load());
}

void Capture(ID3D12GraphicsCommandList7* list, const D3D12_TEXTURE_BARRIER& b, const D3D12_RESOURCE_DESC& d, scene_depth::BarriersFn call) {
  // Drawn, then changed by a program, it is read after each: the last copy of a frame is the whole of it.
  if ((b.LayoutAfter != D3D12_BARRIER_LAYOUT_GENERIC_READ && b.LayoutAfter != D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ) ||
      (b.LayoutBefore != D3D12_BARRIER_LAYOUT_RENDER_TARGET && b.LayoutBefore != D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS) ||
      b.SyncAfter == D3D12_BARRIER_SYNC_SPLIT || b.Flags || list->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) return;
  std::lock_guard<std::mutex> lock(scene_depth::mutex);
  if (retired && PresentCount() - retired_at > scene_depth::kDepthRest) {
    retired->Release();
    retired = nullptr;
  }
  if (texture) {
    if (wide != d.Width || high != d.Height) {
      if (retired || !TakesOver(d.Width, wide, PresentCount() - last_copy.load())) return;
      retired = texture;
      retired_at = PresentCount();
      texture = nullptr;
    }
  }
  if (!texture) {
    ID3D12Device* device = nullptr;
    if (FAILED(list->GetDevice(IID_PPV_ARGS(&device)))) return;
    auto copy = d;
    copy.Alignment = 0;
    copy.Flags = D3D12_RESOURCE_FLAG_NONE;
    copy.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &copy, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                                                       IID_PPV_ARGS(&texture));
    device->Release();
    if (FAILED(hr)) return;
    wide = d.Width;
    high = d.Height;
    ++generation;
    log::Line("motion blur: the window has the ways of %llu x %u pixels", static_cast<unsigned long long>(wide), high);
  }
  D3D12_TEXTURE_BARRIER sync{};
  sync.pResource = b.pResource;
  sync.Subresources = {0, 1, 0, 1, 0, 1};
  sync.SyncBefore = b.SyncAfter;
  sync.SyncAfter = D3D12_BARRIER_SYNC_COPY;
  sync.AccessBefore = b.AccessAfter;
  sync.AccessAfter = D3D12_BARRIER_ACCESS_COPY_SOURCE;
  sync.LayoutBefore = sync.LayoutAfter = b.LayoutAfter;
  D3D12_BARRIER_GROUP group{};
  group.Type = D3D12_BARRIER_TYPE_TEXTURE;
  group.NumBarriers = 1;
  group.pTextureBarriers = &sync;
  call(list, 1, &group);
  Transition(list, texture, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
  list->CopyResource(texture, b.pResource);
  Transition(list, texture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  std::swap(sync.SyncBefore, sync.SyncAfter);
  std::swap(sync.AccessBefore, sync.AccessAfter);
  call(list, 1, &group);
  last_copy.store(PresentCount());
}

// As scene_depth::View. Under its mutex, with a `texture`.
UINT View(Renderer& r) {
  const UINT index = kMotionSlot + 1 + generation % 2;
  if (r.motion_bound != generation) {
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = DXGI_FORMAT_R16G16_FLOAT;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels = 1;
    auto cpu = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
    cpu.ptr += static_cast<SIZE_T>(index) * r.texture_size;
    r.device->CreateShaderResourceView(texture, &srv, cpu);
    r.motion_bound = generation;
  }
  return index;
}
}  // namespace scene_motion
bool scene_depth::MotionWants() { return scene_motion::open_seconds.load(std::memory_order_acquire) > 0; }
