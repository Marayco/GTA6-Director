// Vodka uses enhanced barriers. Its main camera depth becomes readable on the
// direct list before post processing. Copy only plane zero, never the stencil.
namespace scene_depth {
std::mutex mutex;
std::atomic<bool> enabled{false}, requested{false};
std::atomic<ULONGLONG> rendered{0};
std::atomic<ULONGLONG> asked{0};        // when a lens that needs it came, 0 while there is none
EditorLens lens;
PoseHistory<EditorLens> lenses;         // with the game's frame each was given in
// The lens of the picture being presented. Under `mutex`.
EditorLens LensInPicture() { return GivenForPicture(lenses, fly::SeenFrame(), lens, lens.looks >= EditorLens::kFinest); }
std::atomic<uint64_t> last_copy{0};
// The graphics thread can record several lists ahead, or present twice
// between copies, and frame generation shows more of its own. Sampling does not consume a texture. Expire it on a gap.
bool Available() {
  const auto frame = last_copy.load();
  return frame && PresentCount() - frame <= 2 * static_cast<uint64_t>(game_clock::PicturesEachFrame());
}
ID3D12Resource* texture = nullptr;
ID3D12Resource* retired = nullptr;      // the copy before a change of size, let go when no frame can read it
uint64_t retired_at = 0;
uint32_t generation = 0;                // of `texture`: each has a descriptor of its own
constexpr uint64_t kDepthRest = 30;     // presents
DepthStats snapshot;
uint64_t recorded = 0, consumed = 0;
std::atomic<uint64_t> measure_after{0};
std::string reason = "No compatible scene depth. Wait for gameplay.";

// The last depth that was passed over for being too small, and when: two halves of 32 bits, and the present.
std::atomic<uint64_t> small_size{0}, small_at{0};
void NoteSmall(uint32_t width, uint32_t height) {
  small_size.store(static_cast<uint64_t>(width) << 32 | height);
  small_at.store(PresentCount());
}
// Why there is no depth. Under `mutex`.
std::string WhyNone() {
  constexpr uint64_t kLately = 60;   // presents
  const uint64_t size = small_size.load(), at = small_at.load(), copied = last_copy.load();
  if (!size || PresentCount() - at > kLately || (copied && at < copied + kLately)) return reason;
  char text[160];
  std::snprintf(text, sizeof(text), "The game draws at %u x %u and its depth is read from %u x %u on: use a larger window or a finer upscaling mode.",
                static_cast<uint32_t>(size >> 32), static_cast<uint32_t>(size), kLeastDepthWidth, kLeastDepthHeight);
  return text;
}

// The present the editor's marks were drawn at last (marks_overlay.inl): what stands in front of them is told by the
// depth, and it is copied for them no longer than some are in the picture.
std::atomic<uint64_t> marks_at{0};
bool MarksWant() {
  constexpr uint64_t kAfter = 8;   // presents
  const uint64_t at = marks_at.load();
  return at && PresentCount() - at <= kAfter;
}

bool MotionWants();   // scene_motion.inl: a smear asks what is in front
bool Wanted() {
  return enabled.load() && !g_broken.load() &&
         (((requested.load() || MarksWant() || MotionWants()) && (g_visible.load() || fly::Get().flying)) || (g_measure_wanted.load() && g_measure_depth.load()));
}

using BarriersFn = void (STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList7*, UINT, const D3D12_BARRIER_GROUP*);
kinhook::hooks::InlineHook barriers_hook;
BarriersFn barriers_fn = nullptr;
BarriersFn barriers_trampoline = nullptr;
std::atomic<BarriersFn> barriers_fast_skip{nullptr};

void UpdateBarriersFastSkip() {
  const bool needed = g_closing.load(std::memory_order_acquire) || Wanted() || interface_layer::NeedsBarriers();
  const BarriersFn want = (!needed && enabled.load(std::memory_order_acquire)) ? barriers_trampoline : nullptr;
  if (barriers_fast_skip.load(std::memory_order_relaxed) != want) {
    barriers_fast_skip.store(want, std::memory_order_release);
  }
}

void Capture(ID3D12GraphicsCommandList7* list, const D3D12_TEXTURE_BARRIER& b,
             const D3D12_RESOURCE_DESC& d, BarriersFn call) {
  std::lock_guard<std::mutex> lock(mutex);
  if (!Wanted()) return;
  if (retired && PresentCount() - retired_at > kDepthRest) {
    retired->Release();
    retired = nullptr;
  }
  if (texture && (snapshot.width != d.Width || snapshot.height != d.Height)) {
    // The game renders at another size now (its quality, its window), or shows two sizes in one frame, which must not
    // take turns: a new copy. The old one may still be read by the card.
    if (retired || !TakesOver(d.Width, snapshot.width, PresentCount() - last_copy.load())) return;
    retired = texture;
    retired_at = PresentCount();
    texture = nullptr;
    snapshot = {};
  }
  if (!texture) {
    ID3D12Device* device = nullptr;
    if (FAILED(list->GetDevice(IID_PPV_ARGS(&device)))) return;
    auto copy = d;
    copy.Alignment = 0;
    copy.Flags = D3D12_RESOURCE_FLAG_NONE;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &copy,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&texture));
    device->Release();
    if (FAILED(hr)) { reason = "Cannot allocate depth copy."; return; }
    ++generation;
  }

  // The original transition already put this plane in a copy-readable layout.
  // Limit the extra synchronization to the copy and leave its layout unchanged.
  D3D12_TEXTURE_BARRIER sync{};
  sync.pResource = b.pResource;
  sync.Subresources = {0, 1, 0, 1, 0, 1};
  sync.SyncBefore = D3D12_BARRIER_SYNC_DEPTH_STENCIL | D3D12_BARRIER_SYNC_PIXEL_SHADING;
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
  D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
  dst.pResource = texture;
  src.pResource = b.pResource;
  dst.Type = src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
  Transition(list, texture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  std::swap(sync.SyncBefore, sync.SyncAfter);
  std::swap(sync.AccessBefore, sync.AccessAfter);
  call(list, 1, &group);
  snapshot.width = static_cast<UINT>(d.Width);
  snapshot.height = d.Height;
  snapshot.resource_width = d.Width;
  snapshot.resource_height = d.Height;
  snapshot.format = static_cast<UINT>(d.Format);
  // Reversed Z on Series S 1.0.2.1. Advancing one metre toward a fixed
  // surface changed centre depth from .03089 to .03891 to .05254.
  // The far plane is an approximation for distant scenery.
  snapshot.near_plane = 0.15f;
  snapshot.far_plane = 10000.f;
  snapshot.inverted = 1;
  snapshot.frame = static_cast<UINT>(++recorded);
  last_copy.store(PresentCount());
}

// Where the copy is in the renderer's heap, described there when it is a new one. Under `mutex`, with a `texture`.
UINT View(Renderer& r) {
  const UINT index = 12 + generation % 2;   // the last one's may still be in use
  if (r.depth_bound != generation) {
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels = 1;
    auto cpu = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
    cpu.ptr += static_cast<SIZE_T>(index) * r.texture_size;
    r.device->CreateShaderResourceView(texture, &srv, cpu);
    r.depth_bound = generation;
  }
  return index;
}
}  // namespace scene_depth
