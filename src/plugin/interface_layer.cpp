#include "plugin/interface_layer.h"

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_4.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <iterator>
#include <mutex>
#include <utility>
#include <vector>

#include "core/guarded_work.h"
#include "core/interface_layer.h"
#include "core/tequila_screen.h"
#include "plugin/game_image.h"
#include "kinhook/core/target.hpp"
#include "kinhook/hooks/hook_engine.hpp"
#include "kinhook/hooks/vtable_hook.hpp"
#include "core/health.h"
#include "plugin/game_clock.h"
#include "plugin/interface_draw.h"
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
// The game's own draw of its interface left out where no layer of it is known (plugin/interface_draw.h),
// such as under NVIDIA DLSS Frame Generation where the HUD is composited directly into the scene pass.
constexpr bool kHideAtTheDraw = true;

using BarrierFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_RESOURCE_BARRIER*);

// One command list between the transition that makes a picture its target and the one that ends that.
struct Followed {
  std::atomic<ID3D12GraphicsCommandList*> list{nullptr};
  kinhook::hooks::ShadowVTableHook table;
  uint64_t pipeline = 0;
  int numbers = -1;
  uint32_t screen_flags = 0;
  bool copies = false;   // followed for what is copied into the window's picture, not for what is drawn
};

std::atomic<bool> g_running{false};
std::atomic<bool> g_watching{false};       // the transitions are looked at
std::atomic<bool> g_hiding{false};         // the interface's draw is left out
std::atomic<bool> g_known{false};
std::atomic<bool> g_refused{false};        // without it the picture was gone: not again in this session
std::atomic<bool> g_proven{false};
std::atomic<bool> g_drawing{kHideAtTheDraw};   // the second way may be used
std::atomic<bool> g_drawing_proven{false};     // the interface was seen to go with it, and it alone
std::atomic<int> g_went{-1};                   // so many small parts of the picture, as it was compared last; -1: it could not be told
std::atomic<HideWay> g_way{HideWay::None};     // chosen once a frame (Decide)
std::atomic<uint64_t> g_in_vain{0};            // presents in a row the layer was looked for and is not known
std::atomic<bool> g_let_in{false};             // in the picture for a moment, which is compared
std::atomic<bool> g_in_view{true};         // out of the editor's picture (HideInView)
std::atomic<bool> g_asked{false};          // by the person or a command in this session: they see what it does
std::atomic<bool> g_view_open{false};      // and there is a view to leave it out of
std::atomic<int> g_exports{0};
std::atomic<int> g_kept_in{0};             // exports that want it in their picture
std::atomic<int> g_faults{0};
std::atomic<int> g_inside{0};
std::atomic<uint64_t> g_presents{0};
std::atomic<uint64_t> g_seen_frames{0}, g_left_out{0}, g_more{0};
std::atomic<uint64_t> g_drawn_frames{0}, g_not_drawn{0};   // those the game came to lay its interface over, and did not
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
std::atomic<uint64_t> g_notices{0};        // those with more numbers than a layer has: the runner's own overlays
bool g_said_nothing = false;
bool g_said_unknown = false;
ScriptsStand g_scripts;                    // the presenting thread's

kinhook::hooks::InlineHook g_barrier_hook;
uintptr_t g_barrier_target = 0;
BarrierFn g_barrier_trampoline = nullptr;
std::atomic<bool> g_stopping{false};
std::atomic<BarrierFn> g_barrier_fast_skip{nullptr};

void UpdateBarrierFastSkip() {
  const bool needed = g_stopping.load(std::memory_order_acquire) ||
                      g_watching.load(std::memory_order_acquire) ||
                      g_follows.load(std::memory_order_acquire) > 0;
  const BarrierFn want = !needed ? g_barrier_trampoline : nullptr;
  if (g_barrier_fast_skip.load(std::memory_order_relaxed) != want) {
    g_barrier_fast_skip.store(want, std::memory_order_release);
  }
}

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
  UpdateBarrierFastSkip();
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
  if (one) { one->numbers = -1; one->screen_flags = 0; }
  Own<void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12RootSignature*)>(one, kSetGraphicsRootSignature)(list, signature);
}

void STDMETHODCALLTYPE OnNumber(ID3D12GraphicsCommandList* list, UINT parameter, UINT value, UINT offset) {
  Inside inside;
  Followed* one = Of(list);
  if (one) one->screen_flags = 0;
  if (one) one->numbers = std::max(one->numbers, static_cast<int>(offset) + 1);
  Own<void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT)>(one, kSetGraphicsRoot32BitConstant)(
      list, parameter, value, offset);
}

void STDMETHODCALLTYPE OnNumbers(ID3D12GraphicsCommandList* list, UINT parameter, UINT count, const void* values, UINT offset) {
  Inside inside;
  Followed* one = Of(list);
  if (one) {
    one->numbers = static_cast<int>(offset + count);
    one->screen_flags = game_image::Layout() == HostLayout::TequilaNative
                            ? TequilaScreenFlags(values, count, parameter, offset) : 0;
  }
  Own<void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, const void*, UINT)>(one, kSetGraphicsRoot32BitConstants)(
      list, parameter, count, values, offset);
}

void STDMETHODCALLTYPE OnDraw(ID3D12GraphicsCommandList* list, UINT vertices, UINT instances, UINT first, UINT first_instance) {
  Inside inside;
  Followed* one = Of(list);
  if (one && !one->copies) {
    if (game_image::Layout() == HostLayout::TequilaNative) {
      // Never suppress Native's full-screen triangle. Reuse the existing
      // stability and brightness checks for the optional overlay within it.
      const uint32_t flags = std::exchange(one->screen_flags, 0u);
      bool hide = false;
      if (flags && one->pipeline && vertices == 3 && instances == 1 && !first && !first_instance) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_finder.Copied();
        hide = g_finder.Draw(one->pipeline, 1, g_hiding.load(std::memory_order_acquire));
      }
      const auto set = Own<void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT)>(
          one, kSetGraphicsRoot32BitConstant);
      if (hide) set(list, 0, flags & ~1u, 2);
      Own<void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, UINT)>(one, kDrawInstanced)(
          list, vertices, instances, first, first_instance);
      if (hide) set(list, 0, flags, 2);
      return;
    }
    if (vertices != 3 || instances != 1 || one->numbers > LayerFinder::kMostNumbers) {
      g_other_draws.fetch_add(1, std::memory_order_relaxed);
      g_other_vertices.store(vertices, std::memory_order_relaxed);
      g_other_numbers.store(one->numbers, std::memory_order_relaxed);
      if (one->numbers > LayerFinder::kMostNumbers) g_notices.fetch_add(1, std::memory_order_relaxed);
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
  // Some D3D12 command list vtables (e.g. wrapped or compact implementations near a page end)
  // have fewer than 256 readable slots; we only hook up to slot 36 (kSetGraphicsRoot32BitConstants).
  kinhook::Status attached = kinhook::Status::Error(kinhook::StatusCode::PreimageMismatch, "not tried");
  for (const size_t calls : {kTableCalls, size_t{128}, size_t{96}, size_t{64}}) {
    attached = free->table.Attach(list, calls, 1, "command list");
    if (attached) break;
  }
  if (!attached) {
    if (g_faults.fetch_add(1) + 1 == kMostFaults) {
      log::Off(health::part::kInterface, "a command list's calls cannot be followed (" + attached.detail + "): the interface stays");
    }
    return;
  }
  free->pipeline = 0;
  free->numbers = -1;
  free->screen_flags = 0;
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
  UpdateBarrierFastSkip();
  free->list.store(list, std::memory_order_release);
}

// Written: by a pass of the computing kind, which puts the scene there as a copy does.
enum class Becomes { Target, Copied, Written, Presented, Other };

// Under g_mutex, once per composed frame.
void FinishLayerFrame() {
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

// One transition of a picture, on the list that has it: one of the window's, or one behind them.
void Turn(ID3D12GraphicsCommandList* list, const ID3D12Resource* picture, Becomes to) {
  if (game_image::Layout() == HostLayout::TequilaNative) return;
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
  FinishLayerFrame();
}

// The transitions of the runner's own lists only: what is drawn within a present call is the editor's or an overlay's.
bool Looks() {
  return (g_watching.load(std::memory_order_relaxed) || g_follows.load(std::memory_order_relaxed) > 0) && !overlay::InPresent() &&
         !reshade::Drawing();
}

void STDMETHODCALLTYPE OnResourceBarriers(ID3D12GraphicsCommandList* list, UINT count, const D3D12_RESOURCE_BARRIER* barriers) {
  if (const BarrierFn skip = g_barrier_fast_skip.load(std::memory_order_relaxed)) {
    skip(list, count, barriers);
    return;
  }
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

std::atomic<bool>& ProvenBy(HideWay way) { return way == HideWay::Drawing ? g_drawing_proven : g_proven; }
bool Hidden() { return g_hiding.load() || interface_draw::Hiding(); }

// Once, when the layer was looked for in vain for so long: what the frames had, for whoever reads the log.
void SayUnknown() {
  LayerFinder::Counts counts;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    counts = g_finder.counts();
  }
  log::Line("interface layer: not known after %llu presents (%llu looked at): %llu frames, %llu with one draw over the scene, %llu with "
            "none, %llu with more; %llu other draws, the last of %u vertices and %d numbers; a picture of its own at game+0xA9438F4: %d",
            static_cast<unsigned long long>(g_in_vain.load()), static_cast<unsigned long long>(g_presents.load()),
            static_cast<unsigned long long>(counts.frames), static_cast<unsigned long long>(counts.one),
            static_cast<unsigned long long>(counts.none), static_cast<unsigned long long>(counts.more),
            static_cast<unsigned long long>(g_other_draws.load()), g_other_vertices.load(), g_other_numbers.load(),
            interface_draw::PictureOfItsOwn());
}

// Which way it is left out, chosen once a frame.
HideWay Choose(bool editor_shown) {
  const bool known = g_known.load();
  const bool exports = g_exports.load() > 0;
  if (known) {
    g_in_vain.store(0);
  } else if (!g_refused.load() && (editor_shown || exports) && g_in_vain.fetch_add(1) + 1 == kPresentsToKnow && !g_said_unknown) {
    g_said_unknown = true;
    SayUnknown();
  }
  HideWays is;
  is.layer_known = known;
  is.layer_proven = g_proven.load();
  is.in_vain = g_in_vain.load();
  is.now = g_way.load();
  if (is.now == HideWay::Drawing && !interface_draw::In()) is.now = HideWay::None;   // its hook is not in yet, or never goes in
  is.exports = exports;
  // The game has no such draw while its host lays the interface over the scene.
  is.drawing = g_drawing.load() && (is.now == HideWay::Drawing || is.in_vain >= kPresentsToKnow) &&
               interface_draw::PictureOfItsOwn() == 0;
  is.drawing_proven = g_drawing_proven.load();
  const HideWay way = ChooseHideWay(is);
  g_way.store(way, std::memory_order_release);
  return way;
}

// The second way's hook goes in once that way is chosen, on a thread that may wait. One that would not is not tried again.
void HookWhenDue() {
  static std::mutex one;
  static bool tried = false;
  std::lock_guard<std::mutex> lock(one);
  if (tried || g_way.load(std::memory_order_acquire) != HideWay::Drawing || g_refused.load() || !g_running.load()) return;
  tried = true;
  std::string why;
  const bool in = interface_draw::Install(&why);
  log::Off(health::part::kInterface,
           in ? std::string() : "the game's own draw of it cannot be left out (" + why + "): the interface stays");
}

// What is wanted now, looked at once a frame.
void Decide(bool editor_shown, bool camera_on) {
  // What ReShade draws into the window's picture looks like the game's own interface: only while it tells when it draws.
  const bool usable = g_running.load() && g_faults.load() < kMostFaults && (!reshade::Loaded() || reshade::Tells());
  const HideWay way = Choose(editor_shown);
  // Nothing of that matters where the game's own draw is left out.
  const bool can = !g_refused.load() && (way == HideWay::Drawing ? g_running.load() && interface_draw::In() : usable && g_known.load());
  // The pause menu and the game's notices are in the same layer: while the scripts stand it is shown.
  const bool open = g_in_view.load() && editor_shown && camera_on && g_kept_in.load() == 0;
  g_view_open.store(open, std::memory_order_release);
  const bool wanted = g_exports.load() > 0 || (open && (ProvenBy(way).load() || g_asked.load()));
  bool hide = can && wanted && !g_let_in.load();
  if (hide) {
    const script_tick::State scripts = script_tick::Get();
    hide = !g_scripts.Frame(scripts.ticks, scripts.age_ms);
  }
  g_hiding.store(hide && way != HideWay::Drawing, std::memory_order_release);
  interface_draw::Hide(hide && way == HideWay::Drawing);
  g_watching.store(usable && !g_refused.load() && (hide || wanted || (editor_shown && !g_known.load())), std::memory_order_release);
  UpdateBarrierFastSkip();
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

// Whether the game came to lay its interface over the scene since the last picture, and whether it did not: a frame counts
// once, however often the routine is called in it and however many pictures show it.
void CountDrawn() {
  static uint64_t calls = 0, skipped = 0;
  uint64_t now = 0, now_skipped = 0;
  interface_draw::Count(&now, &now_skipped);
  if (now != std::exchange(calls, now)) g_drawn_frames.fetch_add(1, std::memory_order_acq_rel);
  if (now_skipped != std::exchange(skipped, now_skipped)) g_not_drawn.fetch_add(1, std::memory_order_acq_rel);
}

// The frames without the interface so far, whichever way.
uint64_t Without() { return g_left_out.load(std::memory_order_acquire) + g_not_drawn.load(std::memory_order_acquire); }

// Waits until the interface has been left out of `frames` more frames of the game's.
bool WaitForLeftOut(uint64_t from, uint64_t frames, ULONGLONG most_ms) {
  const ULONGLONG until = GetTickCount64() + most_ms;
  while (Without() < from + frames) {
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

// The next picture as the game drew it: its brightness, and its small parts where they are asked for.
bool LookAt(float* brightness, PictureParts* parts, std::string* why) {
  overlay::Stats stats;
  std::vector<uint8_t> pixels;
  if (!overlay::Measure(&stats, why, parts ? &pixels : nullptr, false, true)) return false;
  *brightness = 0.21f * stats.mean[0] + 0.72f * stats.mean[1] + 0.07f * stats.mean[2];
  if (!parts) return true;
  const bool all = pixels.size() >= static_cast<size_t>(stats.width) * stats.height * 3;
  if (all && RunWork([&] { *parts = InParts(pixels.data(), stats.width, stats.height); })) return true;
  *why = kNoMemory;
  return false;
}

// The same with the interface back in it for that moment. An export goes on without it: that is waited for.
bool LookAtItAgain(float* brightness, PictureParts* parts, std::string* why) {
  g_let_in.store(true);
  WaitForPictures(kUnderWay);
  const bool read = LookAt(brightness, parts, why);
  g_let_in.store(false);
  WaitForLeftOut(Without(), kUnderWay + 1, kProveMs);
  return read;
}

// Said when it is another than the last time only: until something of the interface is up, it is compared again and again.
void SayWhatWent(const WhatWent& what, float before, float after) {
  static std::atomic<int> said{0};
  const int now = what.seen() ? 1 : what.stood() ? 2 : 3;
  if (said.exchange(now) == now) return;
  log::Line("interface layer: the game's own draw of it left out: brightness %.3f with it, %.3f without it; %d of the picture's %d small "
            "parts went with it and came back%s",
            static_cast<double>(before), static_cast<double>(after), what.went, what.parts,
            now == 1   ? ""
            : now == 2 ? ": nothing of it was up, or it does not go that way: the next one compares again"
                       : ", but the picture moved, so nothing can be told: the next one compares again");
}

}  // namespace

bool Known() {
  const bool drawing = g_way.load(std::memory_order_acquire) == HideWay::Drawing && interface_draw::In();
  return (drawing || g_known.load(std::memory_order_acquire)) && !g_refused.load() && g_running.load();
}

bool Works() { return Known() && (g_way.load(std::memory_order_acquire) != HideWay::Drawing || g_drawing_proven.load()); }

void HideInView(bool hide) {
  g_asked.store(true);
  if (g_in_view.exchange(hide) != hide) log::Line("interface layer: %s in the picture", hide ? "hidden" : "shown");
}

// Not while it only waits to be found out (ProveForView): it is in the picture then, and the switch has to say so.
bool HiddenInView() { return g_in_view.load() && (ProvenBy(g_way.load()).load() || g_asked.load()); }

void ProveForView() {
  static ULONGLONG next = 0, wait = kProveAgainMs;
  HookWhenDue();
  if (ProvenBy(g_way.load()).load() || g_asked.load() || !g_view_open.load(std::memory_order_acquire) || g_exports.load() > 0 || !Known()) return;
  if (GetTickCount64() < next) return;
  float now = 0;
  std::string why;
  // In a dark scene the small bright interface is much of the picture: that says nothing.
  if (LookAt(&now, nullptr, &why) && ClearlyBright(now)) {
    { const LeftOut proof(true, true); }
  }
  // Too dark, or none of it was drawn: seldom, for each try is a hitch and one picture without the film's look.
  if (!ProvenBy(g_way.load()).load()) wait = std::min(wait * 2, kProveAtLeastMs);
  next = GetTickCount64() + wait;
}

bool UseDrawing(bool may, std::string* error) {
  if (!may) {
    g_drawing.store(false);
    if (interface_draw::Remove()) return true;
    *error = "a call may still lead into the plugin";
    return false;
  }
  if (!g_running.load()) {
    *error = "nothing looks at the game's interface: the editor was not opened yet, or switched-off.txt names it";
    return false;
  }
  if (!interface_draw::Install(error)) return false;
  g_drawing.store(true);
  return true;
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
  uint64_t draw_calls = 0, draw_skipped = 0;
  interface_draw::Count(&draw_calls, &draw_skipped);
  const HideWay way = g_way.load();
  char text[1400];
  std::snprintf(text, sizeof text,
                "{\"ok\":true,\"known\":%s,\"refused\":%s,\"proven\":%s,\"hiding\":%s,\"in_view\":%s,\"exports\":%d,\"watching\":%s,"
                "\"faults\":%d,\"older_barriers\":%s,\"presents\":%llu,\"frames\":%llu,\"with_one\":%llu,\"with_none\":%llu,"
                "\"with_more\":%llu,\"left_out\":%llu,\"forgot\":%llu,\"in_a_row\":%d,\"scene\":\"%s\",\"pipeline\":\"0x%llX\",\"behind\":%d,\"in_those\":%s,\"other_draws\":%llu,"
                "\"other_vertices\":%u,\"other_numbers\":%d,\"way\":\"%s\",\"layer_known\":%s,\"in_vain\":%llu,\"own_picture\":%d,"
                "\"draw\":\"%s\",\"draw_hooked\":%s,\"draw_calls\":%llu,\"draw_skipped\":%llu,\"draw_frames\":%llu,"
                "\"draw_left_out\":%llu,\"draw_proven\":%s,\"draw_went\":%d}",
                Known() ? "true" : "false", g_refused.load() ? "true" : "false", ProvenBy(way).load() ? "true" : "false",
                Hidden() ? "true" : "false", g_in_view.load() ? "true" : "false", g_exports.load(),
                g_watching.load() ? "true" : "false", g_faults.load(), g_barrier_hook.installed() ? "true" : "false",
                static_cast<unsigned long long>(g_presents.load()), static_cast<unsigned long long>(counts.frames),
                static_cast<unsigned long long>(counts.one), static_cast<unsigned long long>(counts.none),
                static_cast<unsigned long long>(counts.more), static_cast<unsigned long long>(counts.left_out),
                static_cast<unsigned long long>(counts.forgot), counts.in_a_row, counts.copied ? "copied" : "drawn",
                static_cast<unsigned long long>(pipeline), behind, g_behind_found.load() ? "true" : "false",
                static_cast<unsigned long long>(g_other_draws.load()), g_other_vertices.load(), g_other_numbers.load(),
                way == HideWay::Drawing ? "draw" : way == HideWay::Layer ? "layer" : "none", g_known.load() ? "true" : "false",
                static_cast<unsigned long long>(g_in_vain.load()), interface_draw::PictureOfItsOwn(),
                g_drawing.load() ? "on" : "off", interface_draw::In() ? "true" : "false",
                static_cast<unsigned long long>(draw_calls), static_cast<unsigned long long>(draw_skipped),
                static_cast<unsigned long long>(g_drawn_frames.load()), static_cast<unsigned long long>(g_not_drawn.load()),
                g_drawing_proven.load() ? "true" : "false", g_went.load());
  return text;
}

LeftOut::LeftOut(bool wanted, bool compares) : compares_(compares) {
  if (!wanted) {
    kept_ = true;
    g_kept_in.fetch_add(1);
    if (!Hidden()) return;
    WaitForPictures(kUnderWay);   // it is hidden in the view: those are without it
    return;
  }
  HookWhenDue();
  if (!Known()) {
    log::Line("interface layer: not left out: %s", g_refused.load() ? "without it the picture was gone" : "it was not recognised");
    return;
  }
  way_ = g_way.load();
  // Of the runner's draw it is known what it is. That the interface goes with the game's own has to be seen in the picture.
  const bool see = way_ == HideWay::Drawing;
  PictureParts with, without, with_again;
  float before = 0, after = 0, again = 0;
  std::string why;
  const bool prove = !ProvenBy(way_).load() && !Hidden();   // hidden in the view: there is nothing to compare
  if (prove && !LookAt(&before, see ? &with : nullptr, &why)) {
    log::Line("interface layer: not left out: the picture could not be read (%s)", why.c_str());
    return;
  }
  frames_ = g_seen_frames.load();
  notices_ = g_notices.load();
  left_out_ = g_left_out.load();
  more_ = g_more.load();
  drawn_ = g_drawn_frames.load();
  not_drawn_ = g_not_drawn.load();
  on_ = true;
  g_exports.fetch_add(1);
  if (!WaitForLeftOut(left_out_ + not_drawn_, kUnderWay + 1, kProveMs)) {
    // Nothing of it is in the picture just now, or its draw is another: that is learned again meanwhile.
    log::Line("interface layer: no draw of it to leave out");
    return;
  }
  if (!prove) return;
  if (!LookAt(&after, see ? &without : nullptr, &why)) {
    log::Line("interface layer: the picture without it could not be read (%s)", why.c_str());
    return;
  }
  const bool whole = StillThePicture(before, after);
  const bool read = (!whole || see) && LookAtItAgain(&again, see ? &with_again : nullptr, &why);
  drawn_ = g_drawn_frames.load();   // the frames compared are none of the export's
  not_drawn_ = g_not_drawn.load();
  // The scene may have gone dark by itself meanwhile: with the interface back it is dark still then, and nothing is learned.
  if (!whole && read && !StillThePicture(before, again)) {
    log::Line("interface layer: the scene went dark as it was compared: the next one compares again");
    return;
  }
  if (whole && see) {
    if (!read) {
      log::Line("interface layer: the picture with it again could not be read (%s)", why.c_str());
      return;
    }
    const WhatWent what = Went(with, without, with_again);
    g_went.store(what.stood() ? what.went : -1);
    SayWhatWent(what, before, after);
    g_drawing_proven.store(BrightEnough(before) && what.seen());
    return;
  }
  log::Line("interface layer: the picture's brightness %.3f with it, %.3f without it%s", static_cast<double>(before),
            static_cast<double>(after), whole ? "" : ": it is the picture itself, and stays");
  if (whole) {
    ProvenBy(way_).store(BrightEnough(before));   // in the dark nothing is shown: the next one compares again
    return;
  }
  g_refused.store(true);
  log::Off(health::part::kInterface, "without it the picture was gone, so it stays");
  g_hiding.store(false);
  interface_draw::Hide(false);
  const uint64_t shown = overlay::PresentCount();
  for (int i = 0; i < 100 && overlay::PresentCount() < shown + 3; ++i) Sleep(10);
}

LeftOut::~LeftOut() {
  if (kept_) g_kept_in.fetch_sub(1);
  if (!on_) return;
  const char* const other = g_way.load() != way_ ? "; it was not that way to the end" : "";
  g_exports.fetch_sub(1);
  if (compares_) return;
  log::Line("interface layer: %llu other draws with more than %d numbers came over the picture meanwhile, as the game runner's own notices have",
            static_cast<unsigned long long>(g_notices.load() - notices_), LayerFinder::kMostNumbers);
  if (way_ == HideWay::Drawing) {
    // No more than is known: a draw left out is not yet an interface that is gone.
    log::Line("interface layer: the game's own draw of it over the picture was left out of %llu of %llu frames of the game%s%s",
              static_cast<unsigned long long>(g_not_drawn.load() - not_drawn_),
              static_cast<unsigned long long>(g_drawn_frames.load() - drawn_),
              g_drawing_proven.load() ? "" : "; it was not seen yet that the interface goes with that", other);
    return;
  }
  log::Line("interface layer: left out of %llu of %llu frames of the game, as the draw that lays it over the scene (%llu had more than "
            "one)%s",
            static_cast<unsigned long long>(g_left_out.load() - left_out_), static_cast<unsigned long long>(g_seen_frames.load() - frames_),
            static_cast<unsigned long long>(g_more.load() - more_), other);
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
  } else {
    g_stopping.store(false, std::memory_order_release);
    g_barrier_trampoline = g_barrier_hook.Original<BarrierFn>();
    UpdateBarrierFastSkip();
  }
}

bool NeedsBarriers() {
  return g_watching.load(std::memory_order_relaxed) || g_follows.load(std::memory_order_relaxed) > 0;
}

void Barriers(ID3D12GraphicsCommandList7* list, uint32_t count, const D3D12_BARRIER_GROUP* groups) {
  if (!groups || !Looks()) return;
  Inside inside;
  for (uint32_t i = 0; i < count; ++i) {
    if (groups[i].Type != D3D12_BARRIER_TYPE_TEXTURE) continue;
    for (UINT j = 0; j < groups[i].NumBarriers; ++j) {
      const D3D12_TEXTURE_BARRIER& one = groups[i].pTextureBarriers[j];
      // Native v1.1.0 screen.rs transitions the compositor target directly
      // from Shown to Target. With frame generation this is a proxy buffer,
      // and the resources later copied into DXGI can be different ones.
      if (game_image::Layout() == HostLayout::TequilaNative) {
        if (count != 1 || groups[i].NumBarriers != 1 || !one.pResource ||
            one.Subresources.IndexOrFirstMipLevel != UINT32_MAX) continue;
        if (one.LayoutBefore == D3D12_BARRIER_LAYOUT_PRESENT && one.SyncBefore == D3D12_BARRIER_SYNC_NONE &&
            one.AccessBefore == D3D12_BARRIER_ACCESS_NO_ACCESS && one.LayoutAfter == D3D12_BARRIER_LAYOUT_RENDER_TARGET &&
            one.AccessAfter == D3D12_BARRIER_ACCESS_RENDER_TARGET && g_watching.load()) {
          Follow(list, false);
        } else if (one.LayoutAfter == D3D12_BARRIER_LAYOUT_PRESENT && one.SyncAfter == D3D12_BARRIER_SYNC_NONE &&
                   one.AccessAfter == D3D12_BARRIER_ACCESS_NO_ACCESS) {
          if (Followed* tracked = Of(list)) {
            LetGo(tracked);
            std::lock_guard<std::mutex> lock(g_mutex);
            FinishLayerFrame();
          }
        }
        continue;
      }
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
  CountDrawn();
  if (!g_watching.load(std::memory_order_relaxed)) return;
  NotePictures(swap);
  const uint64_t presents = g_presents.fetch_add(1) + 1;
  if (presents == kSaidAfter && g_seen_frames.load() == 0 && !g_said_nothing && !interface_draw::In()) {
    g_said_nothing = true;
    log::Off(health::part::kInterface, "none of " + std::to_string(presents) + " frames was seen being put into the window's picture: the interface stays");
  }
}

bool Stop() {
  g_stopping.store(true, std::memory_order_release);
  g_barrier_fast_skip.store(nullptr, std::memory_order_release);
  g_running.store(false);
  g_hiding.store(false);
  interface_draw::Hide(false);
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
    } else {
      g_barrier_trampoline = nullptr;
      Sleep(5);   // let any caller that took the fast path just before shutdown return out of the runtime
    }
  }
  return clean;
}

}  // namespace gta6d::interface_layer
