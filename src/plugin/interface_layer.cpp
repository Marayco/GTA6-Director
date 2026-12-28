#include "plugin/interface_layer.h"

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_4.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <iterator>
#include <mutex>

#include "core/interface_layer.h"
#include "kinhook/core/target.hpp"
#include "kinhook/hooks/hook_engine.hpp"
#include "kinhook/hooks/vtable_hook.hpp"
#include "core/health.h"
#include "plugin/game_clock.h"
#include "plugin/keys.h"
#include "plugin/log.h"
#include "plugin/overlay.h"
#include "plugin/reshade.h"
#include "plugin/script_tick.h"

namespace gta6d::interface_layer {
namespace {

// Where the calls are in the table of a graphics command list (d3d12.h).
constexpr size_t kClose = 9;
constexpr size_t kReset = 10;
constexpr size_t kDrawInstanced = 12;
constexpr size_t kCopyTextureRegion = 16;
constexpr size_t kCopyResource = 17;
constexpr size_t kSetPipelineState = 25;
constexpr size_t kSetGraphicsRootSignature = 30;
constexpr size_t kSetGraphicsRoot32BitConstant = 34;
constexpr size_t kSetGraphicsRoot32BitConstants = 36;
// The whole table with room to spare: calls newer than d3d12.h knows go through the copy too.
constexpr size_t kTableCalls = 256;

constexpr size_t kMostPictures = 8;
constexpr size_t kMostLists = 4;
constexpr ULONGLONG kProveMs = 2500;       // it may be drawn otherwise since it was known: learned again in this time
constexpr uint64_t kUnderWay = 4;          // the game's frames drawn already as something is switched, at most
constexpr ULONGLONG kProveAgainMs = 4000;  // ProveForView: the scene was too dark, or no frame came
constexpr ULONGLONG kProveAtLeastMs = 64000;
constexpr uint32_t kDrainMs = 1000;
constexpr int kMostFaults = 3;
constexpr uint64_t kSaidAfter = 600;       // presents without a frame seen: it is said once

using BarrierFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_RESOURCE_BARRIER*);

// One command list between the transition that makes a picture its target and the one that ends that.
struct Followed {
  std::atomic<ID3D12GraphicsCommandList*> list{nullptr};
  kinhook::hooks::ShadowVTableHook table;
  uint64_t pipeline = 0;
  int numbers = -1;
  bool copies = false;   // followed for what is copied into the window's picture, not for what is drawn
};

std::atomic<bool> g_running{false};
std::atomic<bool> g_watching{false};       // the transitions are looked at
std::atomic<bool> g_hiding{false};         // the interface's draw is left out
std::atomic<bool> g_known{false};
std::atomic<bool> g_refused{false};        // without it the picture was gone: not again in this session
std::atomic<bool> g_proven{false};
std::atomic<bool> g_in_view{true};         // out of the editor's picture (HideInView)
std::atomic<bool> g_asked{false};          // by the person or a command in this session: they see what it does
std::atomic<bool> g_view_open{false};      // and there is a view to leave it out of
std::atomic<int> g_exports{0};
std::atomic<int> g_kept_in{0};             // exports that want it in their picture
std::atomic<int> g_faults{0};
std::atomic<int> g_inside{0};
std::atomic<uint64_t> g_presents{0};
std::atomic<uint64_t> g_seen_frames{0}, g_left_out{0}, g_more{0};
std::atomic<const ID3D12Resource*> g_pictures[kMostPictures]{};   // compared, never used
Followed g_followed[kMostLists];
std::atomic<int> g_follows{0};
std::atomic<void**> g_table{nullptr};      // the runtime's own table, as the last list followed had it
std::mutex g_mutex;                        // the finder, the pictures behind, and which of g_followed are taken
LayerFinder g_finder;
PicturesBehind g_behind;
std::atomic<const void*> g_behind_now[PicturesBehind::kMost]{};   // g_behind's, for the barrier calls to compare
std::atomic<bool> g_behind_found{false};
std::atomic<bool> g_behind_looks{true};
// The last draw over the scene that is not counted, for the log and the commands.
std::atomic<uint64_t> g_other_draws{0};
std::atomic<uint32_t> g_other_vertices{0};
std::atomic<int> g_other_numbers{0};
bool g_said_nothing = false;
ScriptsStand g_scripts;                    // the presenting thread's

kinhook::hooks::InlineHook g_barrier_hook;
uintptr_t g_barrier_target = 0;

struct Inside {
  Inside() { g_inside.fetch_add(1, std::memory_order_acq_rel); }
  ~Inside() { g_inside.fetch_sub(1, std::memory_order_acq_rel); }
};

Followed* Of(ID3D12GraphicsCommandList* list) {
  for (Followed& one : g_followed) {
    if (one.list.load(std::memory_order_acquire) == list) return &one;
  }
  return nullptr;
}

// The runtime's own call behind one of ours. A list that is no longer followed can come only through a copy somebody else
// made of our table meanwhile: its calls go on all the same.
template <typename Fn>
Fn Own(const Followed* one, size_t call) {
  void** const table = one ? one->table.original_vtable() : g_table.load(std::memory_order_acquire);
  return reinterpret_cast<Fn>(table[call]);
}

void LetGo(Followed* one) {
  one->table.Detach();
  one->list.store(nullptr, std::memory_order_release);
  g_follows.fetch_sub(1, std::memory_order_acq_rel);
}

HRESULT STDMETHODCALLTYPE OnClose(ID3D12GraphicsCommandList* list) {
  Inside inside;
  Followed* one = Of(list);
  const auto own = Own<HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*)>(one, kClose);
  if (one) LetGo(one);
  return own(list);
}

HRESULT STDMETHODCALLTYPE OnReset(ID3D12GraphicsCommandList* list, ID3D12CommandAllocator* allocator,
                                  ID3D12PipelineState* pipeline) {
  Inside inside;
  Followed* one = Of(list);
  const auto own = Own<HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12CommandAllocator*, ID3D12PipelineState*)>(one, kReset);
  if (one) LetGo(one);
  return own(list, allocator, pipeline);
}

void STDMETHODCALLTYPE OnPipeline(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline) {
  Inside inside;
  Followed* one = Of(list);
  if (one) one->pipeline = reinterpret_cast<uint64_t>(pipeline);
  Own<void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12PipelineState*)>(one, kSetPipelineState)(list, pipeline);
}

void STDMETHODCALLTYPE OnRootSignature(ID3D12GraphicsCommandList* list, ID3D12RootSignature* signature) {
  Inside inside;
  Followed* one = Of(list);
  if (one) one->numbers = -1;
  Own<void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12RootSignature*)>(one, kSetGraphicsRootSignature)(list, signature);
}

void STDMETHODCALLTYPE OnNumber(ID3D12GraphicsCommandList* list, UINT parameter, UINT value, UINT offset) {
  Inside inside;
  Followed* one = Of(list);
  if (one) one->numbers = std::max(one->numbers, static_cast<int>(offset) + 1);
  Own<void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT)>(one, kSetGraphicsRoot32BitConstant)(
      list, parameter, value, offset);
}

void STDMETHODCALLTYPE OnNumbers(ID3D12GraphicsCommandList* list, UINT parameter, UINT count, const void* values, UINT offset) {
  Inside inside;
  Followed* one = Of(list);
  if (one) one->numbers = static_cast<int>(offset + count);
  Own<void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, const void*, UINT)>(one, kSetGraphicsRoot32BitConstants)(
      list, parameter, count, values, offset);
}

void STDMETHODCALLTYPE OnDraw(ID3D12GraphicsCommandList* list, UINT vertices, UINT instances, UINT first, UINT first_instance) {
  Inside inside;
  Followed* one = Of(list);
  if (one && !one->copies) {
    if (vertices != 3 || instances != 1 || one->numbers > LayerFinder::kMostNumbers) {
      g_other_draws.fetch_add(1, std::memory_order_relaxed);
      g_other_vertices.store(vertices, std::memory_order_relaxed);
      g_other_numbers.store(one->numbers, std::memory_order_relaxed);
    }
    if (vertices == 3 && instances == 1) {
      std::lock_guard<std::mutex> lock(g_mutex);
      if (g_finder.Draw(one->pipeline, one->numbers, g_hiding.load(std::memory_order_acquire))) return;
    }
  }
  Own<void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, UINT)>(one, kDrawInstanced)(
      list, vertices, instances, first, first_instance);
}

bool IsWindows(const ID3D12Resource* resource) {
  if (!resource) return false;
  for (const std::atomic<const ID3D12Resource*>& one : g_pictures) {
    if (one.load(std::memory_order_relaxed) == resource) return true;
  }
  return false;
}

bool IsBehind(const ID3D12Resource* resource) {
  if (!resource) return false;
  for (const std::atomic<const void*>& one : g_behind_now) {
    if (one.load(std::memory_order_relaxed) == resource) return true;
  }
  return false;
}

// Under g_mutex, after g_behind has changed.
void TellBehind() {
  int at = 0;
  g_behind.Each([&](const void* one) { g_behind_now[at++].store(one, std::memory_order_relaxed); });
  g_behind_looks.store(g_behind.looks(), std::memory_order_release);
  if (g_behind_found.exchange(g_behind.found()) != g_behind.found() && g_behind.found()) {
    log::Line("interface layer: the frames are put together in pictures behind the window's");
  }
}

void NoteCopy(const Followed* one, const ID3D12Resource* to, const ID3D12Resource* from) {
  if (!one || !one->copies || !IsWindows(to)) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  g_behind.CopiedToWindow(from);
  TellBehind();
}

void STDMETHODCALLTYPE OnCopyTextureRegion(ID3D12GraphicsCommandList* list, const D3D12_TEXTURE_COPY_LOCATION* to, UINT x, UINT y,
                                           UINT z, const D3D12_TEXTURE_COPY_LOCATION* from, const D3D12_BOX* box) {
  Inside inside;
  Followed* one = Of(list);
  if (to && from) NoteCopy(one, to->pResource, from->pResource);
  Own<void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, const D3D12_TEXTURE_COPY_LOCATION*, UINT, UINT, UINT,
                               const D3D12_TEXTURE_COPY_LOCATION*, const D3D12_BOX*)>(one, kCopyTextureRegion)(list, to, x, y, z, from, box);
}

void STDMETHODCALLTYPE OnCopyResource(ID3D12GraphicsCommandList* list, ID3D12Resource* to, ID3D12Resource* from) {
  Inside inside;
  Followed* one = Of(list);
  NoteCopy(one, to, from);
  Own<void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*)>(one, kCopyResource)(list, to, from);
}

void Follow(ID3D12GraphicsCommandList* list, bool copies) {
  if (Of(list) || list->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) return;
  Followed* free = nullptr;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Followed& one : g_followed) {
    if (!one.list.load(std::memory_order_acquire)) free = &one;
  }
  if (!free) return;
  const kinhook::Status attached = free->table.Attach(list, kTableCalls, 1, "command list");
  if (!attached) {
    if (g_faults.fetch_add(1) + 1 == kMostFaults) {
      log::Off(health::part::kInterface, "a command list's calls cannot be followed (" + attached.detail + "): the interface stays");
    }
    return;
  }
  free->pipeline = 0;
  free->numbers = -1;
  free->copies = copies;
  g_table.store(free->table.original_vtable(), std::memory_order_release);
  const auto hook = [&](size_t call, auto* detour) { free->table.HookSlot(call, reinterpret_cast<void*>(detour), nullptr); };
  hook(kClose, &OnClose);
  hook(kReset, &OnReset);
  if (copies) {
    hook(kCopyTextureRegion, &OnCopyTextureRegion);
    hook(kCopyResource, &OnCopyResource);
  } else {
    hook(kDrawInstanced, &OnDraw);
    hook(kSetPipelineState, &OnPipeline);
    hook(kSetGraphicsRootSignature, &OnRootSignature);
    hook(kSetGraphicsRoot32BitConstant, &OnNumber);
    hook(kSetGraphicsRoot32BitConstants, &OnNumbers);
  }
  g_follows.fetch_add(1, std::memory_order_acq_rel);
  free->list.store(list, std::memory_order_release);
}

// Written: by a pass of the computing kind, which puts the scene there as a copy does.
enum class Becomes { Target, Copied, Written, Presented, Other };

// One transition of a picture, on the list that has it: one of the window's, or one behind them.
void Turn(ID3D12GraphicsCommandList* list, const ID3D12Resource* picture, Becomes to) {
  const bool windows = IsWindows(picture);
  if (!windows && to == Becomes::Presented) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_behind.HandedOver(picture);
    TellBehind();
  }
  const bool found = g_behind_found.load(std::memory_order_acquire);
  // Once the frames are known to be put together behind the window's pictures, those only show what was copied.
  const bool counts_here = windows != found;
  if (to == Becomes::Target) {
    if (counts_here && g_watching.load(std::memory_order_acquire)) Follow(list, false);
    return;
  }
  if (Followed* one = Of(list)) LetGo(one);
  if (windows && to == Becomes::Copied && g_watching.load(std::memory_order_acquire)) {
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      g_behind.WindowFilled();
      TellBehind();
    }
    if (g_behind_looks.load(std::memory_order_acquire)) Follow(list, true);
  }
  if (to == Becomes::Other || !counts_here) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (to == Becomes::Copied || to == Becomes::Written) {
    g_finder.Copied();
    return;
  }
  // The layer in between hands a picture over again after it has copied it.
  if (!windows && !g_finder.begun()) return;
  const bool knew = g_finder.knows();
  g_finder.FrameDone();
  const LayerFinder::Counts& counts = g_finder.counts();
  g_seen_frames.store(counts.frames, std::memory_order_release);
  g_left_out.store(counts.left_out, std::memory_order_release);
  g_more.store(counts.more, std::memory_order_release);
  if (g_finder.knows() == knew) return;
  g_known.store(g_finder.knows(), std::memory_order_release);
  if (g_finder.knows()) {
    if (!g_refused.load()) log::Off(health::part::kInterface, "");
    log::Line("interface layer: known after %llu frames (the scene is %s; %llu frames with one draw over it, %llu with none, "
              "%llu with more)",
              static_cast<unsigned long long>(counts.frames), counts.copied ? "copied" : "drawn",
              static_cast<unsigned long long>(counts.one), static_cast<unsigned long long>(counts.none),
              static_cast<unsigned long long>(counts.more));
  } else {
    log::Line("interface layer: its draw came twice in a frame: looked for again");
  }
}

// The transitions of the runner's own lists only: what is drawn within a present call is the editor's or an overlay's.
bool Looks() {
  return (g_watching.load(std::memory_order_relaxed) || g_follows.load(std::memory_order_relaxed) > 0) && !overlay::InPresent() &&
         !reshade::Drawing();
}

void STDMETHODCALLTYPE OnResourceBarriers(ID3D12GraphicsCommandList* list, UINT count, const D3D12_RESOURCE_BARRIER* barriers) {
  Inside inside;
  const auto admitted = g_barrier_hook.Rundown().TryEnter();
  if (!admitted) {
    // It is being taken out: its own bytes are back in a moment.
    for (int i = 0; i < 2000 && g_barrier_hook.installed(); ++i) Sleep(1);
    reinterpret_cast<BarrierFn>(g_barrier_target)(list, count, barriers);
    return;
  }
  g_barrier_hook.Original<BarrierFn>()(list, count, barriers);
  if (!barriers || !Looks()) return;
  for (UINT i = 0; i < count; ++i) {
    const D3D12_RESOURCE_BARRIER& one = barriers[i];
    if (one.Type != D3D12_RESOURCE_BARRIER_TYPE_TRANSITION || (one.Flags & D3D12_RESOURCE_BARRIER_FLAG_BEGIN_ONLY) ||
        !(IsWindows(one.Transition.pResource) || IsBehind(one.Transition.pResource))) {
      continue;
    }
    const D3D12_RESOURCE_STATES after = one.Transition.StateAfter;
    Turn(list, one.Transition.pResource,
         after == D3D12_RESOURCE_STATE_RENDER_TARGET      ? Becomes::Target
         : after == D3D12_RESOURCE_STATE_COPY_DEST        ? Becomes::Copied
         : after == D3D12_RESOURCE_STATE_UNORDERED_ACCESS ? Becomes::Written
         : after == D3D12_RESOURCE_STATE_PRESENT          ? Becomes::Presented
                                                          : Becomes::Other);
  }
}

// What is wanted now, looked at once a frame.
void Decide(bool editor_shown, bool camera_on) {
  // What ReShade draws into the window's picture looks like the game's own interface: only while it tells when it draws.
  const bool usable = g_running.load() && g_faults.load() < kMostFaults && (!reshade::Loaded() || reshade::Tells());
  const bool can = usable && g_known.load() && !g_refused.load();
  // The pause menu and the game's notices are in the same layer: while the scripts stand it is shown.
  const bool open = g_in_view.load() && editor_shown && camera_on && g_kept_in.load() == 0;
  g_view_open.store(open, std::memory_order_release);
  const bool wanted = g_exports.load() > 0 || (open && (g_proven.load() || g_asked.load()));
  bool hide = can && wanted;
  if (hide) {
    const script_tick::State scripts = script_tick::Get();
    hide = !g_scripts.Frame(scripts.ticks, scripts.age_ms);
  }
  g_hiding.store(hide, std::memory_order_release);
  g_watching.store(usable && !g_refused.load() && (hide || wanted || (editor_shown && !g_known.load())), std::memory_order_release);
}

// The window's pictures, asked for anew when they are others.
void NotePictures(IDXGISwapChain* swap) {
  IDXGISwapChain3* swap3 = nullptr;
  DXGI_SWAP_CHAIN_DESC1 desc{};
  if (FAILED(swap->QueryInterface(IID_PPV_ARGS(&swap3)))) return;
  ID3D12Resource* now = nullptr;
  if (SUCCEEDED(swap3->GetBuffer(swap3->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&now)))) {
    const bool noted = IsWindows(now);
    now->Release();
    if (!noted && SUCCEEDED(swap3->GetDesc1(&desc))) {
      for (UINT i = 0; i < kMostPictures; ++i) {
        ID3D12Resource* one = nullptr;
        if (i < desc.BufferCount && SUCCEEDED(swap3->GetBuffer(i, IID_PPV_ARGS(&one)))) one->Release();
        g_pictures[i].store(one, std::memory_order_relaxed);
      }
      std::lock_guard<std::mutex> lock(g_mutex);
      g_behind.Forget();
      TellBehind();
    }
  }
  swap3->Release();
}

// Waits until the interface has been left out of `frames` more frames of the runner's.
bool WaitForLeftOut(uint64_t from, uint64_t frames, ULONGLONG most_ms) {
  const ULONGLONG until = GetTickCount64() + most_ms;
  while (g_left_out.load(std::memory_order_acquire) < from + frames) {
    if (GetTickCount64() > until || !g_running.load()) return false;
    Sleep(5);
  }
  return true;
}

// Until the pictures of `frames` more of the game's frames are shown, or a second is over.
void WaitForPictures(uint64_t frames) {
  const uint64_t until = overlay::PresentCount() + frames * static_cast<uint64_t>(game_clock::PicturesEachFrame());
  for (int i = 0; i < 100 && overlay::PresentCount() < until; ++i) Sleep(10);
}

float Brightness(const overlay::Stats& stats) { return 0.21f * stats.mean[0] + 0.72f * stats.mean[1] + 0.07f * stats.mean[2]; }

}  // namespace

bool Known() { return g_known.load(std::memory_order_acquire) && !g_refused.load() && g_running.load(); }

void HideInView(bool hide) {
  g_asked.store(true);
  if (g_in_view.exchange(hide) != hide) log::Line("interface layer: %s in the picture", hide ? "hidden" : "shown");
}

// Not while it only waits to be found out (ProveForView): it is in the picture then, and the switch has to say so.
bool HiddenInView() { return g_in_view.load() && (g_proven.load() || g_asked.load()); }

void ProveForView() {
  static ULONGLONG next = 0, wait = kProveAgainMs;
  if (g_proven.load() || g_asked.load() || !g_view_open.load(std::memory_order_acquire) || g_exports.load() > 0 || !Known()) return;
  if (GetTickCount64() < next) return;
  overlay::Stats now;
  std::string why;
  // In a dark scene the small bright interface is much of the picture: that says nothing.
  if (overlay::Measure(&now, &why, nullptr, false, true) && ClearlyBright(Brightness(now))) {
    { const LeftOut proof(true); }   // it compares
  }
  // Too dark, or none of it was drawn: seldom, for each try is a hitch and one picture without the film's look.
  if (!g_proven.load()) wait = std::min(wait * 2, kProveAtLeastMs);
  next = GetTickCount64() + wait;
}

std::string State() {
  LayerFinder::Counts counts;
  uint64_t pipeline = 0;
  int behind = 0;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    counts = g_finder.counts();
    pipeline = g_finder.pipeline();
    behind = g_behind.count();
  }
  char text[800];
  std::snprintf(text, sizeof text,
                "{\"ok\":true,\"known\":%s,\"refused\":%s,\"proven\":%s,\"hiding\":%s,\"in_view\":%s,\"exports\":%d,\"watching\":%s,"
                "\"faults\":%d,\"older_barriers\":%s,\"presents\":%llu,\"frames\":%llu,\"with_one\":%llu,\"with_none\":%llu,"
                "\"with_more\":%llu,\"left_out\":%llu,\"forgot\":%llu,\"in_a_row\":%d,\"scene\":\"%s\",\"pipeline\":\"0x%llX\",\"behind\":%d,\"in_those\":%s,\"other_draws\":%llu,"
                "\"other_vertices\":%u,\"other_numbers\":%d}",
                Known() ? "true" : "false", g_refused.load() ? "true" : "false", g_proven.load() ? "true" : "false",
                g_hiding.load() ? "true" : "false", g_in_view.load() ? "true" : "false", g_exports.load(),
                g_watching.load() ? "true" : "false", g_faults.load(), g_barrier_hook.installed() ? "true" : "false",
                static_cast<unsigned long long>(g_presents.load()), static_cast<unsigned long long>(counts.frames),
                static_cast<unsigned long long>(counts.one), static_cast<unsigned long long>(counts.none),
                static_cast<unsigned long long>(counts.more), static_cast<unsigned long long>(counts.left_out),
                static_cast<unsigned long long>(counts.forgot), counts.in_a_row, counts.copied ? "copied" : "drawn",
                static_cast<unsigned long long>(pipeline), behind, g_behind_found.load() ? "true" : "false",
                static_cast<unsigned long long>(g_other_draws.load()), g_other_vertices.load(), g_other_numbers.load());
  return text;
}

LeftOut::LeftOut(bool wanted) {
  if (!wanted) {
    kept_ = true;
    g_kept_in.fetch_add(1);
    if (!g_hiding.load()) return;
    WaitForPictures(kUnderWay);   // it is hidden in the view: those are without it
    return;
  }
  if (!Known()) {
    log::Line("interface layer: not left out: %s", g_refused.load() ? "without it the picture was gone" : "it was not recognised");
    return;
  }
  overlay::Stats with, without;
  std::string why;
  const bool prove = !g_proven.load() && !g_hiding.load();   // hidden in the view: there is nothing to compare
  if (prove && !overlay::Measure(&with, &why, nullptr, false, true)) {
    log::Line("interface layer: not left out: the picture could not be read (%s)", why.c_str());
    return;
  }
  frames_ = g_seen_frames.load();
  left_out_ = g_left_out.load();
  more_ = g_more.load();
  on_ = true;
  g_exports.fetch_add(1);
  if (!WaitForLeftOut(left_out_, kUnderWay + 1, kProveMs)) {
    // Nothing of it is in the picture just now, or its draw is another: that is learned again meanwhile.
    log::Line("interface layer: no draw of it to leave out");
    return;
  }
  if (!prove) return;
  if (!overlay::Measure(&without, &why, nullptr, false, true)) {
    log::Line("interface layer: the picture without it could not be read (%s)", why.c_str());
    return;
  }
  const float before = Brightness(with), after = Brightness(without);
  const bool whole = StillThePicture(before, after);
  if (!whole) {
    // The scene may have gone dark by itself meanwhile: with the interface back it is dark still then, and nothing is learned.
    g_exports.fetch_sub(1);
    WaitForPictures(kUnderWay);
    overlay::Stats again;
    const bool dark = overlay::Measure(&again, &why, nullptr, false, true) && !StillThePicture(before, Brightness(again));
    g_exports.fetch_add(1);
    if (dark) {
      log::Line("interface layer: the scene went dark as it was compared: the next one compares again");
      return;
    }
  }
  log::Line("interface layer: the picture's brightness %.3f with it, %.3f without it%s", static_cast<double>(before),
            static_cast<double>(after), whole ? "" : ": it is the picture itself, and stays");
  if (whole) {
    g_proven.store(BrightEnough(before));   // in the dark nothing is shown: the next one compares again
    return;
  }
  g_refused.store(true);
  log::Off(health::part::kInterface, "without it the picture was gone, so it stays");
  g_hiding.store(false);
  const uint64_t shown = overlay::PresentCount();
  for (int i = 0; i < 100 && overlay::PresentCount() < shown + 3; ++i) Sleep(10);
}

LeftOut::~LeftOut() {
  if (kept_) g_kept_in.fetch_sub(1);
  if (!on_) return;
  g_exports.fetch_sub(1);
  log::Line("interface layer: left out of %llu of %llu frames of the game (%llu had more than one draw over the scene)",
            static_cast<unsigned long long>(g_left_out.load() - left_out_), static_cast<unsigned long long>(g_seen_frames.load() - frames_),
            static_cast<unsigned long long>(g_more.load() - more_));
}

void Start(uintptr_t resource_barrier) {
  if (g_running.exchange(true)) return;
  if (!g_asked.load()) g_in_view.store(keys::Get().hide_hud);
  g_barrier_target = resource_barrier;
  if (!resource_barrier) return;
  if (reshade::Inside(resource_barrier)) {
    log::Line("interface layer: ResourceBarrier is ReShade's: not followed");
    return;
  }
  // Only the graphics runtime's own code is patched.
  kinhook::target::ModuleInfo module;
  if (!kinhook::target::QueryModuleByAddress(resource_barrier, &module) ||
      (_stricmp(module.name.c_str(), "D3D12Core.dll") != 0 && _stricmp(module.name.c_str(), "d3d12.dll") != 0)) {
    log::Line("interface layer: ResourceBarrier is not the graphics runtime's (%s): not followed", module.name.c_str());
    return;
  }
  kinhook::hooks::InlineHookConfig config;
  config.name = "ID3D12GraphicsCommandList::ResourceBarrier";
  config.target = resource_barrier;
  config.detour = reinterpret_cast<uintptr_t>(&OnResourceBarriers);
  config.foreign_policy = kinhook::ForeignHookPolicy::ChainOver;
  if (const kinhook::Status status = g_barrier_hook.Install(config); !status) {
    log::Line("interface layer: ResourceBarrier cannot be followed: %s", status.detail.c_str());
  }
}

void Barriers(ID3D12GraphicsCommandList7* list, uint32_t count, const D3D12_BARRIER_GROUP* groups) {
  if (!groups || !Looks()) return;
  Inside inside;
  for (uint32_t i = 0; i < count; ++i) {
    if (groups[i].Type != D3D12_BARRIER_TYPE_TEXTURE) continue;
    for (UINT j = 0; j < groups[i].NumBarriers; ++j) {
      const D3D12_TEXTURE_BARRIER& one = groups[i].pTextureBarriers[j];
      if (one.SyncAfter == D3D12_BARRIER_SYNC_SPLIT || !(IsWindows(one.pResource) || IsBehind(one.pResource))) continue;
      switch (one.LayoutAfter) {
        case D3D12_BARRIER_LAYOUT_RENDER_TARGET: Turn(list, one.pResource, Becomes::Target); break;
        case D3D12_BARRIER_LAYOUT_COPY_DEST:
        case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_DEST: Turn(list, one.pResource, Becomes::Copied); break;
        case D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS:
        case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS: Turn(list, one.pResource, Becomes::Written); break;
        case D3D12_BARRIER_LAYOUT_PRESENT: Turn(list, one.pResource, Becomes::Presented); break;   // COMMON is the same number
        default: Turn(list, one.pResource, Becomes::Other); break;
      }
    }
  }
}

void Presents(IDXGISwapChain* swap, bool editor_shown, bool camera_on) {
  if (!g_running.load(std::memory_order_acquire)) return;
  Decide(editor_shown, camera_on);
  if (!g_watching.load(std::memory_order_relaxed)) return;
  NotePictures(swap);
  const uint64_t presents = g_presents.fetch_add(1) + 1;
  if (presents == kSaidAfter && g_seen_frames.load() == 0 && !g_said_nothing) {
    g_said_nothing = true;
    log::Off(health::part::kInterface, "none of " + std::to_string(presents) + " frames was seen being put into the window's picture: the interface stays");
  }
}

bool Stop() {
  g_running.store(false);
  g_hiding.store(false);
  g_watching.store(false);
  // A list that is followed is let go of when its picture goes to the window: a frame at most.
  const ULONGLONG until = GetTickCount64() + kDrainMs;
  const auto busy = [] {
    if (g_inside.load(std::memory_order_acquire)) return true;
    return std::any_of(std::begin(g_followed), std::end(g_followed), [](const Followed& one) { return one.list.load() != nullptr; });
  };
  while (busy() && GetTickCount64() < until) Sleep(2);
  bool clean = !busy();
  if (!clean) log::Line("interface layer: a command list is still followed");
  if (g_barrier_hook.installed()) {
    const kinhook::Status removed = g_barrier_hook.VerifyIntegrity() ? g_barrier_hook.Remove(kDrainMs) : g_barrier_hook.VerifyIntegrity();
    if (!removed) {
      log::Line("interface layer: ResourceBarrier could not be given back: %s", removed.detail.c_str());
      if (g_barrier_hook.installed()) g_barrier_hook.Rundown().Reset();
      clean = false;
    }
  }
  return clean;
}

}  // namespace gta6d::interface_layer
