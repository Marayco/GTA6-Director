#include "plugin/game_window.h"
#include "plugin/overlay.h"

#include <windows.h>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

#include "backends/imgui_impl_dx12.h"
#include "core/director_keys.h"
#include "core/export_settings.h"
#include "core/hands.h"
#include "core/portrait.h"
#include "core/portrait_pack.h"
#include "core/ram_preview.h"
#include "core/screen_pointer.h"
#include "core/ui_layout.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "plugin/commands.h"
#include "plugin/director.h"
#include "plugin/fly.h"
#include "core/handheld.h"
#include "core/phone_zoom_ui.h"
#include "core/seen_pose.h"
#include "core/scene_depth.h"
#include "plugin/keys.h"
#include "plugin/log.h"
#include "plugin/native_cursor.h"
#include "plugin/record.h"
#include "ui/key_codes.h"
#include "ui/record_badge.h"
#include "ui/ui_style.h"
#include "kinhook/core/memory.hpp"
#include "kinhook/core/target.hpp"
#include "kinhook/core/types.hpp"
#include "kinhook/hooks/hook_engine.hpp"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")

namespace gta6d::overlay {
namespace {

constexpr size_t kPresentSlot = 8;     // IDXGISwapChain::Present
constexpr size_t kPresent1Slot = 22;   // IDXGISwapChain1::Present1
constexpr UINT kMaxBuffers = 8;
constexpr UINT kTextures = 14;          // room in the texture heap; the font takes the first
constexpr UINT kPathSlot = 4;
constexpr UINT kRamPreviewSlot = 5;       // cached RAM Preview frame for instant 60 fps scrubbing
constexpr UINT kGradeSlot = 6;            // the game's frame as the grade reads it (core/grade.h)
constexpr UINT kPictureSlot = 1;          // the copy of the game's frame
constexpr UINT kPortraitSlot = 2;         // the sheet of the soldiers' portraits (core/portrait.h)
constexpr UINT kVehiclePreviewSlot = 3;   // the sheet of the vehicles' studio previews (core/portrait.h)
constexpr size_t kQueueSearchWords = 0x100;   // how far into a swap chain its queue is looked for
constexpr DWORD kDrainMs = 3000;
constexpr DWORD kGraceMs = 50;
// How long the picture's size has to hold still before the interface's scale follows it
// (FollowScale): a drag of a side passes through many sizes on its way.
constexpr ULONGLONG kScaleRestMs = 250;

using PresentFn =HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);

template <typename T>
void Release(T*& pointer) {
  if (pointer) pointer->Release();
  pointer = nullptr;
}

// The DPI Windows gives the game's window: its screen's (Display > Scale: 96 at 100 percent, 144
// at 150) when the game is aware of DPI per screen, 96 when it is not and Windows stretches the
// window instead. GetDpiForWindow is Windows 10's (1607); without it, or without a window, 96.
UINT WindowDpi(HWND window) {
  using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
  static const auto get = reinterpret_cast<GetDpiForWindowFn>(
      reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow")));
  const UINT dpi = get && window ? get(window) : 0;
  return dpi != 0 ? dpi : kBaseDpi;
}

// The editor's scale for the renderer's picture on its window's screen (core/settings_io.h
// EditorScaleFor): the DPI's, times the person's editor size, held to what the window holds.
float WantedScale(UINT width, UINT height, UINT dpi) {
  return EditorScaleFor(dpi, keys::InterfaceSize(), static_cast<float>(width), static_cast<float>(height));
}

// What a frame is drawn with for one of the swap chain's buffers. Its commands may still be
// running on the graphics card when the buffer comes round again, hence the fence value.
struct FrameSlot {
  ID3D12CommandAllocator* allocator = nullptr;
  ID3D12CommandAllocator* grade_allocator = nullptr;   // the grade's pass, given before the editor's
  ID3D12Resource* ram_preview_upload = nullptr;
  ID3D12Resource* scrub_readback = nullptr;
  bool scrub_pending = false;
  ScrubCaptureMeta scrub_meta{};
  UINT64 fence_value = 0;
};

// Everything the interface draws with. Made on the presenting thread when the first frame
// goes by after the interface is shown, and used there only, under g_draw.
struct Renderer {
  uintptr_t swap_chain = 0;
  ID3D12Device* device = nullptr;
  ID3D12CommandQueue* queue = nullptr;
  ID3D12DescriptorHeap* target_heap = nullptr;
  ID3D12DescriptorHeap* texture_heap = nullptr;
  ID3D12GraphicsCommandList* list = nullptr;
  ID3D12Fence* fence = nullptr;
  HANDLE event = nullptr;
  UINT64 fence_value = 0;
  FrameSlot slots[kMaxBuffers];
  UINT target_size = 0;
  UINT buffers = 0;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  UINT width = 0;
  UINT height = 0;
  HWND window = nullptr;
  bool imgui = false;
  LARGE_INTEGER last_time{};
  ULONGLONG last_present = 0;
  UINT texture_size = 0;                 // from one descriptor of the texture heap to the next
  // The game's frame as it was before the editor was drawn over it: the editor shows it in
  // its monitor. Kept in the COPY_DEST state between frames.
  ID3D12Resource* path_sheet = nullptr;
  PathPreview path_frames;
  D3D12_CPU_DESCRIPTOR_HANDLE back_target{};
  ID3D12Resource* picture = nullptr;
  bool picture_ready = false;
  // The grade (core/grade.h): the game's frame is copied into `grade_source` and drawn back into its
  // buffer through one pixel shader. The source is kept in the COPY_DEST state between frames.
  ID3D12RootSignature* grade_root = nullptr;
  uint32_t depth_bound = 0;   // the generation of the depth copy the heap describes
  ID3D12PipelineState* grade_pipeline = nullptr;
  ID3D12PipelineState* smoke_pipeline = nullptr;
  bool smoke_failed = false;
  DXGI_FORMAT grade_format = DXGI_FORMAT_UNKNOWN;
  // Three raw frames. The descriptor table wraps so t0 is always current.
  ID3D12Resource* grade_source[3] = {};
  UINT source_index = 0;
  unsigned light_history = 0;
  uint64_t light_key = 0, light_present = 0;
  UINT grade_width = 0;
  UINT grade_height = 0;
  DXGI_FORMAT grade_source_format = DXGI_FORMAT_UNKNOWN;
  bool grade_failed = false;             // its shaders or its pipeline could not be made: not tried again
  PhoneZoomUi zoom_ui;
  unsigned grade_frame = 0;
  UINT picture_width = 0;
  UINT picture_height = 0;
  DXGI_FORMAT picture_format = DXGI_FORMAT_UNKNOWN;
  // The soldiers' portraits, side by side in one sheet (core/portrait.h), made when the first
  // portrait comes; kept in the PIXEL_SHADER_RESOURCE state between frames. A cell goes into it
  // through `portrait_upload`, a buffer the size of one cell.
  ID3D12Resource* portraits = nullptr;
  ID3D12Resource* portrait_upload = nullptr;
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT portrait_footprint{};
  bool portraits_failed = false;
  ID3D12Resource* vehicle_previews = nullptr;
  ID3D12Resource* vehicle_preview_upload = nullptr;
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT vehicle_preview_footprint{};
  bool vehicle_previews_failed = false;
  ID3D12Resource* ram_preview = nullptr;
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT ram_preview_footprint{};
  UINT ram_preview_rows = 0;
  UINT64 ram_preview_row_bytes = 0;
  UINT ram_preview_width = 0;
  UINT ram_preview_height = 0;
  uint64_t ram_preview_tag = 0;
  // Passive BC1 scrub capture: downscaled render target matching the swap chain's format, copied
  // into per-backbuffer readback slots (zero GPU stalls).
  ID3D12Resource* scrub_rt = nullptr;
  UINT scrub_w = 0;
  UINT scrub_h = 0;
  DXGI_FORMAT scrub_format = DXGI_FORMAT_UNKNOWN;
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT scrub_footprint{};
  UINT64 scrub_readback_bytes = 0;
  FrameSlot* scrub_active_slot = nullptr;
  ui::Fonts fonts;
  float scale = 0;
  // The picture's size and the window's DPI as FollowScale saw them last, and since when they
  // have been those.
  UINT sized_width = 0;
  UINT sized_height = 0;
  UINT sized_dpi = 0;
  UINT layout_width = 0;  // ImGui space uses the client aspect and the back buffer height.
  LONG sized_client_width = 0;   // and the window's picture on the screen (the frame shown smaller in a window)
  LONG sized_client_height = 0;
  ULONGLONG sized_at = 0;
  // The keyboard, as last read: for edges, and to repeat a held key's character.
  bool down[256] = {};
  double repeat_at[256] = {};
  // Whether the editor hears the pointer and the keys this frame (core/screen_pointer.h).
  PointerGate gate;
  // The hands (core/hands.h) as their steps left them: where the pointer is, what is held, and the
  // frames a wait still has.
  bool hands_were_on = false;
  float hand_x = -1, hand_y = -1;
  uint32_t hand_buttons = 0;
  bool hand_keys[256] = {};
  int hand_wait = 0;
};

// The hands' steps not yet carried out, and since when (GetTickCount64) nothing was asked of them:
// left alone for kHandsIdleMs they give the pointer and the keys back to the machine's own.
constexpr ULONGLONG kHandsIdleMs = 120000;
std::mutex g_hands_mutex;
std::deque<HandStep> g_hand_steps;
std::atomic<bool> g_hands_on{false};
std::atomic<ULONGLONG> g_hands_asked{0};
std::atomic<uint64_t> g_hand_steps_done{0};
std::atomic<int> g_hand_wait{0};   // frames the step in hand still waits

// A measurement of the game's frame, asked for by a command and taken on the presenting
// thread. 0 nothing asked, 1 asked, 2 done, 3 failed.
std::mutex g_measure_mutex;
std::condition_variable g_measure_done;
int g_measure_phase = 0;
Stats g_measure;
std::string g_measure_error;
std::atomic<bool> g_measure_wanted{false};
// With a measurement, asked for by `frame save`: the frame's pixels too (8 bits a channel,
// red, green, blue, rows top to bottom), and whether the frame is taken after the editor has
// been drawn over the game's picture rather than before.
std::vector<uint8_t> g_measure_pixels;
std::atomic<bool> g_measure_keep{false};
std::atomic<bool> g_measure_editor{false};
// Or, for a still or a video's frames at their best (MeasureDeep): 16 bits a channel, the
// picture's own 10 bits widened, instead of the 8-bit pixels.
std::vector<uint16_t> g_measure_deep_pixels;
std::atomic<bool> g_measure_deep{false};
// Or, asked for by `frame save <name> depth`: the frame's depth instead of its colour.
std::atomic<bool> g_measure_depth{false};
DepthStats g_depth_stats;
// The brightness of the picture measured last, every fourth pixel of every fourth row, for
// the next measurement's `change`. Touched on the presenting thread only.
std::vector<float> g_last_grid;
uint32_t g_last_width = 0;
uint32_t g_last_height = 0;

// The editor's pointer as it was in the last frame drawn, for `ui state`.
enum class PointerMode { Away = 0, Cursor, Flying };
constexpr const char* kPointerNames[] = {"away", "cursor", "flying"};
std::atomic<int> g_pointer_mode{0};
std::atomic<float> g_pointer_x{0.0f};
std::atomic<float> g_pointer_y{0.0f};

std::mutex g_mutex;   // Show and Shutdown
std::mutex g_draw;    // the renderer, while a frame is drawn or it is taken apart
std::mutex g_text;    // g_problem
std::string g_problem;
Renderer g_renderer;
ULONGLONG g_retry_at = 0;

kinhook::hooks::InlineHook g_present_hook;
kinhook::hooks::InlineHook g_present1_hook;
uintptr_t g_present_target = 0;
uintptr_t g_present1_target = 0;
uintptr_t g_queue_table = 0;          // the function table every Direct3D 12 command queue carries
DWORD g_tls = TLS_OUT_OF_INDEXES;
std::atomic<bool> g_hooked{false};
std::atomic<bool> g_gone{false};      // the detours are out: both calls start with their own bytes
std::atomic<int> g_inside{0};

std::atomic<bool> g_visible{false};
// Counts up each time the editor is shown, before g_visible says so (Show): a hidden editor draws no
// frame, and its pointer gate is told by the first frame of a new showing (PointerGate::Showing).
std::atomic<uint64_t> g_showings{0};
std::atomic<bool> g_recording{false};   // record mode (SetRecording)
std::atomic<bool> g_recording_shown{false};   // and the editor drawn through it (Show director)
std::atomic<bool> g_closing{false};
std::atomic<bool> g_broken{false};    // drawing faulted once: it is never tried again
// The editor faulted inside its frame (director::Frame): a new editor is drawn the next frame,
// up to kEditorFaultsAllowed times; then the drawing is switched off like any other fault.
constexpr uint32_t kEditorFaultsAllowed = 3;
std::atomic<uint32_t> g_editor_faults{0};
std::atomic<uint32_t> g_editor_fault{0};   // the last one's code
std::atomic<uint64_t> g_presents{0};
std::atomic<uint64_t> g_frames{0};
std::atomic<uint64_t> g_skipped{0};
std::atomic<uint32_t> g_thread{0};
std::atomic<uintptr_t> g_bound{0};
std::atomic<uintptr_t> g_queue{0};
std::atomic<uintptr_t> g_output_window{0};
std::atomic<uint32_t> g_width{0};
std::atomic<uint32_t> g_height{0};
std::atomic<uint32_t> g_dpi{0};
std::atomic<float> g_ui_scale{0};
std::atomic<uint32_t> g_buffers{0};
std::atomic<uint32_t> g_format{0};

void SetProblem(const std::string& text) {
  std::lock_guard<std::mutex> lock(g_text);
  if (text == g_problem) return;
  g_problem = text;
  if (!text.empty()) log::Line("interface: %s", text.c_str());
}

std::string StatusText(const kinhook::Status& status) {
  return std::string(kinhook::StatusCodeName(status.code)) + (status.detail.empty() ? "" : " (" + status.detail + ")");
}

// --- what the editor's work costs -----------------------------------------------------------

// One part's times, kept in windows of a second: the window now running and the one before
// it, so that a reading taken at any moment covers about the last second.
struct Clock {
  int64_t window_at = 0;     // QueryPerformanceCounter's count when the window now running began
  double sum = 0;            // milliseconds, in the window now running
  double worst = 0;
  uint64_t runs = 0;
  double sum_before = 0;     // in the window before it; nothing when that one is not the last second
  double worst_before = 0;
  uint64_t runs_before = 0;
  double last = 0;
  uint64_t total = 0;
};

constexpr size_t kCosts = static_cast<size_t>(Cost::Count);
std::mutex g_cost_mutex;   // g_costs; taken under any other lock, and never held while taking one
Clock g_costs[kCosts];
std::atomic<uint64_t> g_ticks_skipped{0};

int64_t CountsPerSecond() {
  LARGE_INTEGER frequency{};
  QueryPerformanceFrequency(&frequency);
  return frequency.QuadPart > 0 ? frequency.QuadPart : 1;
}

double Milliseconds(int64_t from, int64_t to) {
  return static_cast<double>(to - from) * 1000.0 / static_cast<double>(CountsPerSecond());
}

// Moves a part's clock on to the window `now` is in. The window that ended is kept as the one
// before when it is the second just gone; after a longer quiet, nothing is.
void Roll(Clock& part, int64_t now) {
  const int64_t second = CountsPerSecond();
  if (part.window_at == 0) part.window_at = now;
  const int64_t gone = now - part.window_at;
  if (gone < second) return;
  const bool adjoining = gone < 2 * second;
  part.sum_before = adjoining ? part.sum : 0.0;
  part.worst_before = adjoining ? part.worst : 0.0;
  part.runs_before = adjoining ? part.runs : 0;
  part.sum = 0;
  part.worst = 0;
  part.runs = 0;
  part.window_at += gone / second * second;
}

void AddTime(Cost cost, double ms) {
  const size_t i = static_cast<size_t>(cost);
  if (i >= kCosts) return;
  const int64_t now = Now();
  std::lock_guard<std::mutex> lock(g_cost_mutex);
  Clock& part = g_costs[i];
  Roll(part, now);
  part.sum += ms;
  part.worst = std::max(part.worst, ms);
  ++part.runs;
  part.last = ms;
  ++part.total;
}

// What a part's clock says now. Under g_cost_mutex.
Timing TimingOf(Clock& part, int64_t now) {
  Roll(part, now);
  Timing timing;
  const uint64_t runs = part.runs + part.runs_before;
  timing.average_ms = runs ? (part.sum + part.sum_before) / static_cast<double>(runs) : 0.0;
  timing.worst_ms = std::max(part.worst, part.worst_before);
  timing.last_ms = part.last;
  timing.runs = part.total;
  return timing;
}

// --- finding the present call ---------------------------------------------------------------

struct PresentCalls {
  uintptr_t barrier = 0;
  uintptr_t present = 0;
  uintptr_t present1 = 0;
  uintptr_t queue_table = 0;
  bool wrapped = false;   // found behind Streamline's wrappers
};

bool InDxgi(uintptr_t address, std::string* owner) {
  kinhook::target::ModuleInfo module;
  if (!kinhook::target::QueryModuleByAddress(address, &module)) {
    *owner = "no module";
    return false;
  }
  *owner = module.name;
  return _stricmp(module.name.c_str(), "dxgi.dll") == 0;
}

// The real object behind a wrapper. In a host that uses NVIDIA Streamline (DLSS), DXGI and
// Direct3D 12 hand out Streamline's wrappers, to this plugin as much as to the host; the
// frames themselves are presented by the real swap chain underneath. Streamline gives the
// real object out through slGetNativeInterface, which is part of its public interface.
struct Behind {
  IUnknown* object = nullptr;
  bool counted = false;   // asking took a reference, which has to be given back
};

Behind BehindWrapper(IUnknown* wrapper) {
  Behind behind;
  const HMODULE streamline = GetModuleHandleW(L"sl.interposer.dll");
  if (!streamline) return behind;
  using GetNative = int (*)(void* wrapper, void** native);
  const auto get = reinterpret_cast<GetNative>(GetProcAddress(streamline, "slGetNativeInterface"));
  void* first = nullptr;
  if (!get || get(wrapper, &first) != 0 || !first) return behind;
  behind.object = static_cast<IUnknown*>(first);
  // Whether asking takes a reference is found out, not assumed: ask again and see whether
  // the count went up.
  behind.object->AddRef();
  const ULONG before = behind.object->Release();
  void* second = nullptr;
  if (get(wrapper, &second) == 0 && second == first) {
    behind.object->AddRef();
    const ULONG after = behind.object->Release();
    behind.counted = after > before;
    if (behind.counted) behind.object->Release();   // the second asking's
  }
  return behind;
}

void GiveBack(Behind* behind) {
  if (behind->object && behind->counted) behind->object->Release();
  behind->object = nullptr;
}

// Every DXGI swap chain is the same class, so the present call of one made here is the
// present call of the host's. The swap chain, its window and its queue live for the length
// of this function; the device is the host's own (Direct3D 12 keeps one per adapter).
bool FindPresentCalls(PresentCalls* calls, std::string* error) {
  const HINSTANCE instance = GetModuleHandleW(nullptr);
  WNDCLASSEXW cls{};
  cls.cbSize = sizeof(cls);
  cls.lpfnWndProc = DefWindowProcW;
  cls.hInstance = instance;
  cls.lpszClassName = L"Gta6dPictureProbe";
  RegisterClassExW(&cls);
  const HWND window = CreateWindowExW(0, cls.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr,
                                      instance, nullptr);
  IDXGIFactory2* factory = nullptr;
  ID3D12Device* device = nullptr;
  ID3D12CommandQueue* queue = nullptr;
  IDXGISwapChain1* swap = nullptr;
  bool ok = false;
  do {
    if (!window) {
      *error = "cannot make a window to find the present call with";
      break;
    }
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
      *error = "DXGI gives no factory";
      break;
    }
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
      *error = "Direct3D 12 gives no device";
      break;
    }
    D3D12_COMMAND_QUEUE_DESC queue_desc{};
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (FAILED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)))) {
      *error = "Direct3D 12 gives no command queue";
      break;
    }
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = 64;
    desc.Height = 64;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    if (FAILED(factory->CreateSwapChainForHwnd(queue, window, &desc, nullptr, nullptr, &swap))) {
      *error = "DXGI gives no swap chain to find the present call with";
      break;
    }
    Behind real_swap = BehindWrapper(swap);
    Behind real_queue = BehindWrapper(queue);
    void** table = *reinterpret_cast<void***>(real_swap.object ? real_swap.object : swap);
    calls->present = reinterpret_cast<uintptr_t>(table[kPresentSlot]);
    calls->present1 = reinterpret_cast<uintptr_t>(table[kPresent1Slot]);
    calls->queue_table = *reinterpret_cast<uintptr_t*>(real_queue.object ? real_queue.object : queue);
    calls->wrapped = real_swap.object != nullptr;
    ID3D12CommandAllocator* allocator = nullptr;
    ID3D12GraphicsCommandList* commands = nullptr;
    if (SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)))) {
      if (SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, nullptr, IID_PPV_ARGS(&commands)))) {
        Behind native = BehindWrapper(commands);
        ID3D12GraphicsCommandList7* list7 = nullptr;
        if (SUCCEEDED((native.object ? native.object : commands)->QueryInterface(IID_PPV_ARGS(&list7)))) {
          calls->barrier = (*reinterpret_cast<uintptr_t**>(list7))[80]; // ID3D12GraphicsCommandList7::Barrier
          list7->Release();
        }
        GiveBack(&native);
        commands->Close();
        commands->Release();
      }
      allocator->Release();
    }
    GiveBack(&real_swap);
    GiveBack(&real_queue);
    std::string owner;
    if (!InDxgi(calls->present, &owner) || !InDxgi(calls->present1, &owner)) {
      // Something else stands in front of DXGI (another wrapper, an overlay that swaps
      // tables). Its code is not ours to patch.
      *error = "the present call is not in dxgi.dll but in " + owner;
      break;
    }
    ok = true;
  } while (false);
  Release(swap);
  Release(queue);
  Release(device);
  Release(factory);
  if (window) DestroyWindow(window);
  UnregisterClassW(cls.lpszClassName, instance);
  return ok;
}

// --- drawing --------------------------------------------------------------------------------

void Transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                D3D12_RESOURCE_STATES after) {
  D3D12_RESOURCE_BARRIER barrier{};
  barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  barrier.Transition.pResource = resource;
  barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  barrier.Transition.StateBefore = before;
  barrier.Transition.StateAfter = after;
  list->ResourceBarrier(1, &barrier);
}

#include "plugin/scene_depth.inl"

// The soldiers' portraits as they were given (SetPortrait), and which of them the sheet on the
// graphics card does not have yet. Under a lock of its own, taken last.
std::mutex g_portrait_mutex;
std::vector<uint8_t> g_portrait_pixels[kPortraitCells];
bool g_portrait_waiting[kPortraitCells] = {};
std::atomic<int> g_portraits_waiting{0};

void ForgetPortraitUploads() {
  std::lock_guard<std::mutex> lock(g_portrait_mutex);
  int waiting = 0;
  for (int i = 0; i < kPortraitCells; ++i) {
    g_portrait_waiting[i] = !g_portrait_pixels[i].empty();
    waiting += g_portrait_waiting[i] ? 1 : 0;
  }
  g_portraits_waiting.store(waiting);
}

// Vehicle studio previews (SetVehiclePreview), mirrored from portraits above.
std::mutex g_vehicle_preview_mutex;
std::vector<uint8_t> g_vehicle_preview_pixels[kVehiclePreviewCells];
bool g_vehicle_preview_waiting[kVehiclePreviewCells] = {};
std::atomic<int> g_vehicle_previews_waiting{0};

void ForgetVehiclePreviewUploads() {
  std::lock_guard<std::mutex> lock(g_vehicle_preview_mutex);
  int waiting = 0;
  for (int i = 0; i < kVehiclePreviewCells; ++i) {
    g_vehicle_preview_waiting[i] = !g_vehicle_preview_pixels[i].empty();
    waiting += g_vehicle_preview_waiting[i] ? 1 : 0;
  }
  g_vehicle_previews_waiting.store(waiting);
}

// Staged BC1 scrub frame shared zero-copy from director's RamPreviewStore.
struct PendingRamPreview {
  std::shared_ptr<const std::vector<uint8_t>> pixels;
  uint32_t width = 0;
  uint32_t height = 0;
  uint64_t tag = 0;
};
std::mutex g_ram_preview_mutex;
PendingRamPreview g_ram_preview_pending;
std::atomic<ScrubCaptureCallback> g_scrub_capture_cb{nullptr};

bool WaitForFence(Renderer& r, UINT64 value, DWORD timeout_ms) {
  if (r.fence->GetCompletedValue() >= value) return true;
  if (FAILED(r.fence->SetEventOnCompletion(value, r.event))) return false;
  return WaitForSingleObject(r.event, timeout_ms) == WAIT_OBJECT_0;
}

// Lets go of everything the interface draws with. The graphics card finishes what it was
// given first.
void ReleaseRenderer() {
  Renderer& r = g_renderer;
  if (r.queue && r.fence && r.event) {
    ++r.fence_value;
    if (SUCCEEDED(r.queue->Signal(r.fence, r.fence_value))) WaitForFence(r, r.fence_value, 2000);
  }
  if (r.imgui) {
    ImGui_ImplDX12_Shutdown();
    ImGui::DestroyContext();
  }
  for (FrameSlot& slot : r.slots) {
    Release(slot.allocator);
    Release(slot.grade_allocator);
    Release(slot.ram_preview_upload);
    Release(slot.scrub_readback);
    slot.scrub_pending = false;
  }
  Release(r.scrub_rt);
  r.scrub_w = r.scrub_h = 0;
  r.scrub_format = DXGI_FORMAT_UNKNOWN;
  r.scrub_readback_bytes = 0;
  r.scrub_active_slot = nullptr;
  Release(r.ram_preview);
  r.ram_preview_rows = 0;
  r.ram_preview_row_bytes = 0;
  r.ram_preview_width = r.ram_preview_height = 0;
  r.ram_preview_tag = 0;
  Release(r.path_sheet);
  r.path_frames = {};
  Release(r.picture);
  r.picture_ready = false;
  for (auto& texture : r.grade_source) Release(texture);
  Release(r.grade_pipeline);
  Release(r.smoke_pipeline);
  Release(r.grade_root);
  r.depth_bound = 0;
  Release(r.portraits);
  Release(r.portrait_upload);
  ForgetPortraitUploads();   // a renderer made later starts with an empty sheet
  Release(r.vehicle_previews);
  Release(r.vehicle_preview_upload);
  ForgetVehiclePreviewUploads();
  Release(r.list);
  Release(r.fence);
  if (r.event) CloseHandle(r.event);
  Release(r.texture_heap);
  Release(r.target_heap);
  Release(r.queue);
  Release(r.device);
  r = Renderer{};
  g_bound.store(0);
  g_queue.store(0);
  g_output_window.store(0);
}

// The command queue a swap chain presents with. A frame has to be drawn on exactly that
// queue, and DXGI does not hand it out: it keeps a pointer to it inside the swap chain. Every
// command queue carries the same function table (read off one made here, in
// FindPresentCalls), so the queue is the first thing the swap chain points at that carries it.
ID3D12CommandQueue* FindQueue(IDXGISwapChain* swap) {
  ID3D12CommandQueue* queue = nullptr;
  if (SUCCEEDED(swap->GetDevice(IID_PPV_ARGS(&queue))) && queue) return queue;
  if (!g_queue_table) return nullptr;
  const uintptr_t base = reinterpret_cast<uintptr_t>(swap);
  for (size_t i = 1; i < kQueueSearchWords; ++i) {
    uintptr_t value = 0;
    if (!kinhook::memory::ReadValue(base + i * sizeof(uintptr_t), &value)) break;
    if (value < 0x10000 || value > 0x7FFFFFFFFFFFull || (value & 7) != 0) continue;
    uintptr_t table = 0;
    if (!kinhook::memory::ReadValue(value, &table) || table != g_queue_table) continue;
    if (SUCCEEDED(reinterpret_cast<IUnknown*>(value)->QueryInterface(IID_PPV_ARGS(&queue))) && queue) return queue;
  }
  return nullptr;
}

bool Bind(IDXGISwapChain* swap, const DXGI_SWAP_CHAIN_DESC& desc, std::string* problem) {
  Renderer& r = g_renderer;
  if (desc.BufferCount == 0 || desc.BufferCount > kMaxBuffers) {
    *problem = "the swap chain has " + std::to_string(desc.BufferCount) + " buffers";
    return false;
  }
  r.queue = FindQueue(swap);
  if (!r.queue) {
    *problem = "the swap chain's Direct3D 12 command queue was not found";
    return false;
  }
  if (r.queue->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT || FAILED(r.queue->GetDevice(IID_PPV_ARGS(&r.device)))) {
    *problem = "the swap chain's command queue cannot be drawn with";
    return false;
  }

  D3D12_DESCRIPTOR_HEAP_DESC targets{};
  targets.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
  targets.NumDescriptors = kMaxBuffers + 2;   // backbuffers + PathSheet + passive scrub RT
  D3D12_DESCRIPTOR_HEAP_DESC textures{};
  textures.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
  textures.NumDescriptors = kTextures;
  textures.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
  if (FAILED(r.device->CreateDescriptorHeap(&targets, IID_PPV_ARGS(&r.target_heap))) ||
      FAILED(r.device->CreateDescriptorHeap(&textures, IID_PPV_ARGS(&r.texture_heap)))) {
    *problem = "Direct3D 12 gives no descriptor heap";
    return false;
  }
  r.target_size = r.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  for (UINT i = 0; i < desc.BufferCount; ++i) {
    if (FAILED(r.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&r.slots[i].allocator)))) {
      *problem = "Direct3D 12 gives no command allocator";
      return false;
    }
  }
  if (FAILED(r.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, r.slots[0].allocator, nullptr,
                                         IID_PPV_ARGS(&r.list))) ||
      FAILED(r.list->Close())) {
    *problem = "Direct3D 12 gives no command list";
    return false;
  }
  if (FAILED(r.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&r.fence)))) {
    *problem = "Direct3D 12 gives no fence";
    return false;
  }
  r.event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (!r.event) {
    *problem = "Windows gives no event";
    return false;
  }

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  r.imgui = true;
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;   // nothing is written into the host's folder
  io.LogFilename = nullptr;
  // The editor's pointer shapes are the system cursor's (plugin/native_cursor.h): Dear ImGui says
  // which one it wants, and, as with any backend that shows them, windows resize by their edges.
  io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;
  io.BackendPlatformName = "gta6director";
  r.texture_size = r.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  {
    D3D12_SHADER_RESOURCE_VIEW_DESC null_srv{};
    null_srv.Format = DXGI_FORMAT_BC1_UNORM;
    null_srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    null_srv.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
        D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0, D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_1,
        D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_2, D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1);
    null_srv.Texture2D.MipLevels = 1;
    D3D12_CPU_DESCRIPTOR_HANDLE slot_cpu = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
    slot_cpu.ptr += static_cast<SIZE_T>(kRamPreviewSlot) * r.texture_size;
    r.device->CreateShaderResourceView(nullptr, &null_srv, slot_cpu);
    slot_cpu = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
    slot_cpu.ptr += 11 * r.texture_size;
    null_srv.Format = DXGI_FORMAT_R32_FLOAT;
    r.device->CreateShaderResourceView(nullptr, &null_srv, slot_cpu);
  }
  r.sized_dpi = WindowDpi(desc.OutputWindow);
  r.scale = WantedScale(desc.BufferDesc.Width, desc.BufferDesc.Height, r.sized_dpi);
  g_dpi.store(r.sized_dpi);
  g_ui_scale.store(r.scale);
  r.fonts = ui::LoadFonts(io, r.scale);
  ui::ApplyStyle(r.scale);
  if (!ImGui_ImplDX12_Init(r.device, static_cast<int>(desc.BufferCount), desc.BufferDesc.Format, r.texture_heap,
                           r.texture_heap->GetCPUDescriptorHandleForHeapStart(),
                           r.texture_heap->GetGPUDescriptorHandleForHeapStart())) {
    *problem = "Dear ImGui cannot start on Direct3D 12";
    return false;
  }

  r.swap_chain = reinterpret_cast<uintptr_t>(swap);
  r.buffers = desc.BufferCount;
  r.format = desc.BufferDesc.Format;
  r.window = desc.OutputWindow;
  QueryPerformanceCounter(&r.last_time);
  g_bound.store(r.swap_chain);
  g_queue.store(reinterpret_cast<uintptr_t>(r.queue));
  g_output_window.store(reinterpret_cast<uintptr_t>(r.window));
  g_buffers.store(r.buffers);
  g_format.store(static_cast<uint32_t>(r.format));
  log::Line("interface: drawing on swap chain 0x%llX with queue 0x%llX (%ux%u, %u buffers, format %u), presented by "
            "thread %lu",
            static_cast<unsigned long long>(r.swap_chain),
            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(r.queue)), desc.BufferDesc.Width,
            desc.BufferDesc.Height, desc.BufferCount, static_cast<unsigned>(desc.BufferDesc.Format),
            GetCurrentThreadId());
  return true;
}

// Waits until the graphics card has done everything given to it on the queue so far.
bool Drain(Renderer& r) {
  ++r.fence_value;
  if (FAILED(r.queue->Signal(r.fence, r.fence_value))) return false;
  return WaitForFence(r, r.fence_value, 2000);
}

// The interface's scale follows the window's DPI (a window taken to a screen of another scale),
// the person's editor size, and the picture's size where the window is too small to hold the
// editor at its own. A new scale makes the fonts and the renderer's device objects again (its
// shaders, pipeline and font texture), which takes a while, so it waits until the size and the
// DPI have held still for kScaleRestMs and no side or title bar of the window is being dragged: a
// drag across sizes or screens makes them once, where it ends, rather than at every step of the
// scale it passes. True when they were made.
//
// The game under Vodka keeps its frame's size when its window is made smaller (game_window.cpp: out of full
// screen it is 1280x720 and the frame stays 1920x1080, shrunk into it): the editor is then drawn at the
// scale the window's own size would have, made larger in the frame by as much as the frame is made smaller
// on the screen, so that it looks the same size in a window as on the whole screen.
bool FollowScale(Renderer& r) {
  const ULONGLONG now = GetTickCount64();
  const UINT dpi = WindowDpi(r.window);
  RECT client{};
  LONG shown_width = static_cast<LONG>(r.width);
  LONG shown_height = static_cast<LONG>(r.height);
  if (r.window && GetClientRect(r.window, &client) && client.right > 0 && client.bottom > 0) {
    shown_width = client.right;
    shown_height = client.bottom;
  } else if (r.sized_client_width > 0) {
    shown_width = r.sized_client_width;   // minimised: as it was
    shown_height = r.sized_client_height;
  }
  if (r.width != r.sized_width || r.height != r.sized_height || dpi != r.sized_dpi || shown_width != r.sized_client_width ||
      shown_height != r.sized_client_height) {
    r.sized_width = r.width;
    r.sized_height = r.height;
    r.sized_dpi = dpi;
    r.sized_client_width = shown_width;
    r.sized_client_height = shown_height;
    r.sized_at = now;
    g_dpi.store(dpi);
  }
  r.layout_width = shown_height > 0 ? static_cast<UINT>(std::lround(
      static_cast<double>(shown_width) * r.height / shown_height)) : r.width;
  if (!r.layout_width) r.layout_width = r.width;
  float wanted = WantedScale(r.width, r.height, dpi);
  if (shown_width > 0 && shown_height > 0 && (shown_width != static_cast<LONG>(r.width) || shown_height != static_cast<LONG>(r.height))) {
    const float shrunk = static_cast<float>(shown_height) / static_cast<float>(r.height);
    if (shrunk > 0.05f) {
      wanted = WantedScale(static_cast<UINT>(shown_width), static_cast<UINT>(shown_height), dpi) / shrunk;
      wanted = std::round(wanted * 100.0f) / 100.0f;   // a size a pixel apart is not another scale
    }
  }
  if (wanted == r.scale || now - r.sized_at < kScaleRestMs) return false;
  Drain(r);
  ImGui_ImplDX12_InvalidateDeviceObjects();   // the font texture among them
  ImGuiIO& io = ImGui::GetIO();
  io.Fonts->Clear();
  r.scale = wanted;
  g_ui_scale.store(r.scale);
  r.fonts = ui::LoadFonts(io, r.scale);
  ui::ApplyStyle(r.scale);
  // Made here rather than by the next ImGui_ImplDX12_NewFrame, so that the time they take is
  // all in the scale's timer. Should it fail, ImGui_ImplDX12_NewFrame tries again.
  ImGui_ImplDX12_CreateDeviceObjects();
  return true;
}

// A texture to copy the game's frame into, the same size and format as its buffers, with a
// view for the editor to show it through. The view takes red, green and blue and leaves the
// buffer's alpha out: what the game leaves there is not meant to be seen.
bool EnsurePicture(Renderer& r, ID3D12Resource* buffer) {
  const D3D12_RESOURCE_DESC desc = buffer->GetDesc();
  if (r.picture && r.picture_width == desc.Width && r.picture_height == desc.Height && r.picture_format == desc.Format) {
    return true;
  }
  if (r.picture) {
    Drain(r);
    Release(r.picture);
    r.picture_ready = false;
  }
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC texture{};
  texture.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  texture.Width = desc.Width;
  texture.Height = desc.Height;
  texture.DepthOrArraySize = 1;
  texture.MipLevels = 1;
  texture.Format = desc.Format;
  texture.SampleDesc.Count = 1;
  texture.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
  if (FAILED(r.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture, D3D12_RESOURCE_STATE_COPY_DEST,
                                               nullptr, IID_PPV_ARGS(&r.picture)))) {
    return false;
  }
  D3D12_SHADER_RESOURCE_VIEW_DESC view{};
  view.Format = desc.Format;
  view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  view.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
      D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0, D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_1,
      D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_2, D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1);
  view.Texture2D.MipLevels = 1;
  D3D12_CPU_DESCRIPTOR_HANDLE slot = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
  slot.ptr += static_cast<SIZE_T>(kPictureSlot) * r.texture_size;
  r.device->CreateShaderResourceView(r.picture, &view, slot);
  r.picture_width = static_cast<UINT>(desc.Width);
  r.picture_height = desc.Height;
  r.picture_format = desc.Format;
  return true;
}

// --- the grade --------------------------------------------------------------------------------

// What the Look page asks of the picture (core/grade.h), as the director last said.
std::mutex g_grade_mutex;
Grade g_grade;
using Trails = std::shared_ptr<const std::vector<DriftTrail>>;
PoseHistory<Trails> g_smoke;
uint64_t g_last_smoke = 0;
int g_phone_seconds = -1;
double g_export_time = -1;
uint64_t g_light_key = 0;
bool g_portrait = false;
std::string g_grade_problem;
std::atomic<bool> g_grade_active{false};
std::atomic<uint64_t> g_graded{0};

void GradeProblem(const std::string& text) {
  std::lock_guard<std::mutex> lock(g_grade_mutex);
  if (g_grade_problem != text && !text.empty()) log::Line("grade: %s", text.c_str());
  g_grade_problem = text;
}

// The frames the pass is written for: eight or ten bits a channel, display-coded.
bool GradeFormat(DXGI_FORMAT format) {
  return format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM ||
         format == DXGI_FORMAT_R10G10B10A2_UNORM;
}

// One triangle over the whole picture, and the grade of a pixel: core/grade.h GradedPixel, and the
// grain. k0 to k3 are GradeConstants' sixteen floats.
constexpr char kGradeVertex[] = R"(
cbuffer G : register(b0) { float4 k0; float4 k1; float4 k2; float4 k3; float portrait; float magnification; float badgePosition; float history; float4 opt; float fisheye; float contrast; float saturation; float temperature; };
Texture2D currentFrame : register(t0);
Texture2D previousFrame : register(t1);
Texture2D olderFrame : register(t2);
SamplerState s0 : register(s0);
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; nointerpolation uint useFrame : TEXCOORD1; };
// A script light lasts one game tick. A present can land between submissions.
// Compare a sparse grid once per vertex, then select a whole picture, never
// a per-pixel maximum (which leaves bright trails on moving vehicles).
uint chooseFrame() {
  if (history < 1) return 0;
  float3 sums = 0;
  const float3 weights = float3(.21,.72,.07);
  [loop] for (int i = 0; i < 64; ++i) {
    float2 p = (float2(i % 8, i / 8) + .5) / 8;
    if (portrait > 0) p.x = (p.x - .5) / max(1., k3.z * (16./9.)) + .5;
    sums.x += dot(currentFrame.SampleLevel(s0,p,0).rgb, weights);
    sums.y += dot(previousFrame.SampleLevel(s0,p,0).rgb, weights);
    if (history > 1) sums.z += dot(olderFrame.SampleLevel(s0,p,0).rgb, weights);
  }
  float peak = max(sums.y, sums.z);
  if (sums.x >= peak * .70 || peak - sums.x < 1.28) return 0;
  return sums.y >= .74 * peak ? 1 : 2;
}
V main(uint id : SV_VertexID) {
  V o;
  o.useFrame = chooseFrame();
  o.uv = float2((id << 1) & 2, id & 2);
  o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
  return o;
}
)";
constexpr char kGradePixel[] = R"(
cbuffer G : register(b0) { float4 k0; float4 k1; float4 k2; float4 k3; float portrait; float magnification; float badgePosition; float history; float4 opt; float fisheye; float contrast; float saturation; float temperature; float4 zparams; float4 lens; float4 axis; float4 iris; };
Texture2D<float> sceneDepth : register(t3);
Texture2D t0 : register(t0);
Texture2D t1 : register(t1);
Texture2D t2 : register(t2);
SamplerState s0 : register(s0);
float3 picture(float2 uv, uint pick) {
  [branch] if (pick == 1) return t1.SampleLevel(s0,uv,0).rgb;
  [branch] if (pick == 2) return t2.SampleLevel(s0,uv,0).rgb;
  return t0.SampleLevel(s0,uv,0).rgb;
}
// Signed disc radius in pixels at 1080p (core/lens.h DiscOf). The nearest of the depths around a place, never their
// mean: the depth is coarser than the picture (720 lines for 1080), and an edge of someone in focus taken for the
// blurred street behind them left dark crumbs along their outline.
float disk(float2 uv) {
  float4 near4 = zparams.x + sceneDepth.GatherRed(s0, uv) * zparams.y;
  float power = max(max(near4.x, near4.y), max(near4.z, near4.w));
  float ahead = max(.1, dot(axis.xyz, float3(1, uv.x*2-1, 1-uv.y*2)));
  return clamp((lens.y - power/ahead) * lens.z, -lens.x, lens.x) * ahead * sqrt(ahead);
}
float shine(float3 c) { return 1 + 5 * iris.x * smoothstep(.75,1.,max(c.r,max(c.g,c.b))); }
float3 depthBlur(float2 uv, float3 original) {
  float center = disk(uv);
  float span = abs(center);
  float2 pixel = float2(1 / (1080.0 * max(.1, k3.z)), 1 / 1080.0);
  // Look for foreground discs covering this pixel even when its own surface is sharp.
  [unroll] for (int j=0; j<16; ++j) {
    float a = j * 2.39996323 + axis.w;
    float reach = lens.x * sqrt((j+.5)/16.);
    float front = -disk(uv + float2(cos(a),sin(a))*pixel*reach);
    if (front > reach) span = max(span, front);
  }
  if (span < .5) return original;
  // As many looks as the disc has room for: too few show as dots in a small light's disc.
  int count = int(clamp(span*span, 24, lens.w));
  // Two layers: this surface with what is behind it, and what is nearer, whose discs lie over it.
  float backWeight = shine(original);
  float3 back = original * original * backWeight;
  float3 front = 0;
  float frontWeight = 0, cover = 0;
  float2 dir;
  sincos(axis.w, dir.y, dir.x);
  float sector = 6.2831853/max(3, iris.y);
  [loop] for (int i=0; i<count; ++i) {
    float dist = sqrt((i+iris.z)/count) * span;
    float shape = 1;
    if (iris.y >= 3) {
      float theta = (frac((i*2.39996323+axis.w)/sector+.5)-.5)*sector;
      shape = cos(.5*sector)/cos(theta);
    }
    float2 where = uv + dir*dist*shape*pixel;
    dir = float2(-.73736888*dir.x-.67549029*dir.y, .67549029*dir.x-.73736888*dir.y);
    float other = disk(where);
    bool nearer = other < center-.5;
    // In front of the focus this surface's own disc says how far the outline is soft, and what is behind shows through
    // it, however sharp that is: counted by the disc behind, a blurred shoulder ended in a step.
    float coverage = !nearer && center < 0 ? 1 : saturate(abs(other)-dist+.5);
    // A sharp foreground can't be painted with a more distant surface.
    if (!nearer) coverage *= saturate(abs(center)-dist+.5);
    if (coverage > 0) {
      float3 light = t0.SampleLevel(s0,where,0).rgb;
      float w = coverage * shine(light);
      light *= light;
      if (nearer) {
        // Its light is spread over its own disc: that much of it is here.
        float share = span*span/(count*max(.25,other*other));
        cover += coverage*share;
        front += w*share*light;
        frontWeight += w*share;
      } else {
        back += w*light;
        backWeight += w;
      }
    }
  }
  back /= backWeight;
  if (cover > 0) back = lerp(back, front/frontWeight, saturate(cover));
  return lerp(original,sqrt(back),smoothstep(.5,1.5,span));
}
float speck(float2 p, float seed) {
  float3 p3 = frac(float3(p.xyx) * 0.1031 + seed * 0.0137);
  p3 += dot(p3, p3.yzx + 33.33);
  return frac((p3.x + p3.y) * p3.z);
}
float smooth(float2 cell, float seed) {
  float2 i = floor(cell);
  float2 f = frac(cell);
  f = f * f * (3.0 - 2.0 * f);
  return lerp(lerp(speck(i, seed), speck(i + float2(1, 0), seed), f.x),
              lerp(speck(i + float2(0, 1), seed), speck(i + float2(1, 1), seed), f.x), f.y);
}
// Phone viewfinder, in logical pixels at 1080p. Use distance fields for
// smooth edges at the actual capture resolution, independent of editor DPI.
float edge(float d) {
  float unit = portrait > 0 ? max(1080 * k3.x, 1920 * k3.y) : 1080 * k3.y;
  return saturate(0.5 - d / unit);
}
float boxDistance(float2 p, float2 halfSize, float corner) {
  float2 d = abs(p) - halfSize + corner;
  return length(max(d, 0)) + min(max(d.x, d.y), 0) - corner;
}
float stroke(float2 p, float2 a, float2 b) {
  float2 delta = b - a;
  return length(p - a - delta * saturate(dot(p - a, delta) / dot(delta, delta)));
}
// Rounded numerals on a 12 by 21 unit face.
float numeral(float2 p, int digit) {
  if (digit == 0) return abs(boxDistance(p, float2(6,10.5), 6));
  if (digit == 1) return min(stroke(p, float2(-4,-7), float2(1,-10.5)), stroke(p, float2(1,-10.5), float2(1,10.5)));
  if (digit == 2) {
    float arc = abs(length(p - float2(0,-4.5)) - 6);
    return min(min(max(arc, min(p.y + 4.5, -p.x + p.y - 4.0 + 4.5)),
                   stroke(p, float2(4.5,-0.5), float2(-6,10.5))),
                   stroke(p, float2(-6,10.5), float2(6,10.5)));
  }
  if (digit == 3 || digit == 8) {
    float2 q = float2(p.x, abs(p.y) - 5.25);
    float ring = abs(length(q) - 5.25);
    if (digit == 8) return ring;
    // Leave the left side open after the stroke width is applied.
    float arc = max(ring, -q.x);
    float cap = stroke(float2(q.x, abs(q.y)), float2(0,5.25), float2(-4,3.7));
    return min(arc, cap);
  }
  if (digit == 4) {
    return min(stroke(p, float2(3,-10.5), float2(3,10.5)),
               min(stroke(p, float2(3,-10.5), float2(-7,4)), stroke(p, float2(-7,4), float2(6,4))));
  }
  if (digit == 5) {
    float loopD = abs(length(p - float2(0,4.3)) - 6.2);
    return min(max(loopD, min(-p.x, 3.4 - abs(p.y - 4.3))),
               min(stroke(p, float2(-5,-10.5), float2(5,-10.5)), stroke(p, float2(-5,-10.5), float2(-5.8,1))));
  }
  if (digit == 7) return min(stroke(p, float2(-6,-10.5), float2(6,-10.5)), stroke(p, float2(6,-10.5), float2(-3,10.5)));
  if (digit == 9) p = -p;
  return min(abs(length(p - float2(0,4.5)) - 6), stroke(p, float2(-5.2,1.5), float2(2,-10.5)));
}
float3 phoneUI(float3 c, float2 uv) {
  bool upright = portrait > 0;
  float2 p = (uv - 0.5) * (upright ? float2(1080,1920) : float2(1080 * k3.z, 1080));
  float2 clockPos = p + float2(0, upright ? 864 : 476);
  if (abs(clockPos.x) < 115 && abs(clockPos.y) < 32) {
    c = lerp(c, 0, 0.56 * edge(boxDistance(clockPos, float2(106,27), 27)));
    c = lerp(c, float3(1,0.17,0.2), edge(length(clockPos + float2(79,0)) - 8.5));
    float2 q = clockPos - float2(13,0);
    uint sec = (uint)k3.w - 1u;
    uint pair = q.x < -24 ? (sec / 3600u) % 100u : q.x > 24 ? sec % 60u : (sec / 60u) % 60u;
    float dots = length(float2(abs(q.x) - 24, abs(q.y) - 5.2));
    q.x -= q.x < -24 ? -48 : q.x > 24 ? 48 : 0;
    float glyph = numeral(float2(q.x - (q.x < 0 ? -9 : 9), q.y), q.x < 0 ? pair / 10u : pair % 10u);
    c = lerp(c, 1, edge(min(dots - 1.95, glyph - 1.65)));
  }
  // Stop, pause, and still shutter. They are graphics in the recording,
  // never hit targets for the editor.
  float2 buttons = p - (upright ? float2(0,780) : float2(540 * k3.z - 100, 0));
  float2 offset = upright ? float2(282,0) : float2(0,177);
  if (all(abs(buttons) < offset + 81)) {
    float r = length(buttons);
    c = lerp(c, 0, edge(r - 74) * 0.30);
    c = lerp(c, 1, edge(abs(r - 69) - 3.6));
    c = lerp(c, float3(1,0.18,0.20), edge(boxDistance(buttons, float2(31,31), 8)));
    float2 pausePos = buttons + offset;
    c = lerp(c, 0, edge(length(pausePos) - 45) * 0.52);
    c = lerp(c, 1, edge(boxDistance(float2(abs(pausePos.x) - 9,pausePos.y), float2(5.2,17), 2.5)));
    float photo = length(buttons - offset);
    c = lerp(c, 0, edge(photo - 45) * 0.34);
    c = lerp(c, 1, edge(min(photo - 37, abs(photo - 43) - 1.8)));
  }
  float2 zoom = p - float2(0, upright ? 584 : 452);
  if (abs(zoom.x) < 163 && abs(zoom.y) < 46) {
    c = lerp(c, 0, 0.44 * edge(boxDistance(zoom, float2(156,40), 40)));
    int lens = (int)clamp(floor(zoom.x / 75) + 2, 0, 3);
    float2 tick = zoom - float2((lens - 1.5) * 75,0);
    zoom.x -= (badgePosition - 1.5) * 75;
    float visibility = smoothstep(0.36, 0.86, abs(lens - badgePosition));
    float digit = numeral(tick - float2(lens == 0 ? 3 : 0,0), lens == 0 ? 5 : lens) - 1.55;
    if (lens == 0) digit = min(digit, length(tick - float2(-8,9)) - 1.9);
    c = lerp(c, 1, visibility * edge(digit));
    if (abs(zoom.x) < 37) {
      c = lerp(c, 0.18, 0.93 * edge(length(zoom) - 34));
      uint tenths = (uint)clamp(round(magnification * 10), 1, 999);
      bool decimal = tenths < 100;
      bool wide = !decimal;
      float2 z = zoom / 0.87;
      float2 x = z - float2(decimal ? 21 : wide ? 18 : 8,3);
      float symbol = max(abs(abs(x.x) - abs(x.y)) * 0.707 - 1.5, max(abs(x.x) - 6,abs(x.y) - 7));
      float digits = numeral(z + float2(decimal ? 19 : wide ? 17 : 8,0), wide ? tenths / 100 : tenths / 10);
      if (decimal || wide) digits = min(digits, numeral(z - float2(decimal ? 4 : 1,0), decimal ? tenths % 10 : (tenths / 10) % 10));
      if (decimal) digits = min(digits, length(z - float2(-7,9)) - 0.55);
      c = lerp(c, float3(1,0.82,0.1), edge(min(symbol, digits - 1.65)));
    }
  }
  return c;
}
float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0, nointerpolation uint pick : TEXCOORD1) : SV_Target {
  // The editor and the game's camera keep their normal coordinates. Fit
  // the same centred crop as ShrinkRgb, with a pixel for its filter taps.
  float2 frameUV = uv;
  float2 cropScale = float2(1.0, 1.0);
  if (portrait > 0) {
    float ratio = k3.z * (16.0 / 9.0);
    cropScale = max(float2(ratio, 1 / ratio), 1.0);
    frameUV = (uv - 0.5) * cropScale + 0.5;
    if (any(abs(frameUV - 0.5) > 0.5 + k3.xy * cropScale)) return float4(0,0,0,1);
  }
  float2 sampleUV = uv;
  if (fisheye > 0.001) {
    float aspect = portrait > 0 ? (9.0 / 16.0) : max(0.1, k3.z);
    float2 p = frameUV - 0.5;
    float2 a = aspect >= 1.0 ? float2(p.x * aspect, p.y) : float2(p.x, p.y / aspect);
    float maxR2 = aspect >= 1.0 ? (0.25 * aspect * aspect + 0.25) : (0.25 + 0.25 / (aspect * aspect));
    float r2 = dot(a, a) / maxR2;
    float k = fisheye * 1.6;
    float2 warped = p * ((1.0 + k * r2) / (1.0 + k));
    sampleUV = warped / cropScale + 0.5;
  }
  float3 c;
  if (opt.y > 0.001) {
    float2 rad = frameUV - 0.5;
    float r2 = dot(rad, rad);
    float2 shift = rad * (r2 * opt.y * 0.009);
    c = float3(picture(sampleUV + shift, pick).r, picture(sampleUV, pick).g, picture(sampleUV - shift, pick).b);
  } else {
    c = picture(sampleUV, pick);
  }
  [branch] if (lens.w > 0) c = depthBlur(sampleUV,c);
  if (opt.z > 0.001) {
    float2 blurRad = k3.xy * (opt.z * 3.8);
    float3 b = c * 0.20;
    b += picture(sampleUV + float2( blurRad.x, 0), pick) * 0.10;
    b += picture(sampleUV + float2(-blurRad.x, 0), pick) * 0.10;
    b += picture(sampleUV + float2(0,  blurRad.y), pick) * 0.10;
    b += picture(sampleUV + float2(0, -blurRad.y), pick) * 0.10;
    b += picture(sampleUV + float2( blurRad.x,  blurRad.y) * 0.7071, pick) * 0.10;
    b += picture(sampleUV + float2(-blurRad.x,  blurRad.y) * 0.7071, pick) * 0.10;
    b += picture(sampleUV + float2( blurRad.x, -blurRad.y) * 0.7071, pick) * 0.10;
    b += picture(sampleUV + float2(-blurRad.x, -blurRad.y) * 0.7071, pick) * 0.10;
    c = b;
  }
  if (k0.z != 0) {
    float3 around = (picture(sampleUV + float2(k3.x, 0), pick) + picture(sampleUV - float2(k3.x, 0), pick) +
                     picture(sampleUV + float2(0, k3.y), pick) + picture(sampleUV - float2(0, k3.y), pick)) * 0.25;
    c += (c - around) * k0.z;
  }
  [branch] if (iris.w > 0) {
    // The focus view: sharp keeps its colour, warm is in front of it and cool behind.
    float off = disk(sampleUV);
    float grey = dot(c, float3(.2126,.7152,.0722)) * .8 + .04;
    float3 tint = off < 0 ? float3(1.25,.92,.62) : float3(.66,.92,1.28);
    c = lerp(c, grey*tint, smoothstep(.8,2.4,abs(off)) * .85);
  }
  if (opt.x > 0.001) {
    float2 unit = float2(1.0 / (1080.0 * max(0.1, k3.z)), 1.0 / 1080.0);
    float3 inner = 0, outer = 0;
    static const float2 dirs[8] = {
      float2(1, 0), float2(0.7071, 0.7071), float2(0, 1), float2(-0.7071, 0.7071),
      float2(-1, 0), float2(-0.7071, -0.7071), float2(0, -1), float2(0.7071, -0.7071)
    };
    [unroll] for (int i = 0; i < 8; ++i) {
      float3 s1 = picture(sampleUV + dirs[i] * unit * 7.0, pick);
      float m1 = max(s1.r, max(s1.g, s1.b));
      float w1 = smoothstep(0.56, 1.0, m1);
      float warm1 = saturate((s1.r - s1.b) * 1.4);
      inner += s1 * (w1 * (0.65 + 0.85 * warm1));

      float2 d2 = float2(dirs[i].x * 0.9239 - dirs[i].y * 0.3827, dirs[i].x * 0.3827 + dirs[i].y * 0.9239);
      float3 s2 = picture(sampleUV + d2 * unit * 20.0, pick);
      float m2 = max(s2.r, max(s2.g, s2.b));
      float w2 = smoothstep(0.52, 1.0, m2);
      float warm2 = saturate((s2.r - s2.b) * 1.6);
      outer += s2 * (w2 * (0.40 + 1.10 * warm2));
    }
    inner *= 0.125;
    outer *= 0.125;
    float3 halo = inner * float3(1.0, 0.86, 0.78) * 0.55 + outer * float3(1.0, 0.36, 0.14) * 0.68;
    c = c + halo * opt.x * (1.0 - c * 0.45);
  }
  c = saturate(c * (k0.x * opt.w));
  c = pow(max(c, 0.000001), k0.y);
  c *= float3(1.0 + temperature * 0.18, 1.0, 1.0 - temperature * 0.18);
  float grey = dot(c, float3(0.2126, 0.7152, 0.0722));
  c = lerp(grey.xxx, c, 1.0 + saturation);
  c = saturate((c - 0.5) * (1.0 + contrast) + 0.5);
  float2 d = (frameUV - 0.5) * 2.0;
  float t = saturate((length(d) / 1.41421356 - 0.35) / 0.65);
  c *= 1.0 - k1.x * t * t * (3.0 - 2.0 * t);
  if (k1.y > 0) {
    float2 cell = pos.xy / k1.z;
    float n;
    if (k2.w > 0.5) {
      // Smoothed from speck to speck, with finer specks over them: one size alone reads as blotches.
      n = (smooth(cell, k1.w) - 0.5) * 1.1 + (smooth(cell * 2.0 + 17.0, k1.w + 3.0) - 0.5) * 0.7;
    } else {
      n = speck(floor(cell), k1.w) - 0.5;
    }
    float luma = dot(c, float3(0.2126, 0.7152, 0.0722));
    // Less of it in the lights, as on film, and in the deep shadows, which it would lift.
    c += n * 2.0 * k1.y * (1.0 - 0.6 * luma) * lerp(0.35, 1.0, saturate(luma * 5.0)) * k2.rgb;
  }
  c *= k0.w;
  if (k3.w > 0) c = phoneUI(c, frameUV);
  return float4(saturate(c), 1.0);
}
)";

// Draw the projected clouds into the scene before taking the grade's copy.
// Only pixels inside each small quad evaluate the noise. Seeds and motion
// follow the film clock, including when paused or rendering subframes.
constexpr UINT kSmokeFloats = 25;
static_assert(sizeof(SmokeSprite) == kSmokeFloats * sizeof(float));
constexpr char kSmokeShader[] = R"(
cbuffer S : register(b0) {
  float4 puff, motion, lowA, lowB, highA, highB;
  float feather, aspect;
};
struct V { float4 pos : SV_Position; float2 q : TEXCOORD0; };
V vs(uint id : SV_VertexID) {
  V v;
  v.q = float2(id & 1, id >> 1) * 2 - 1;
  v.pos = float4((puff.xy + v.q * puff.z) * float2(2 / aspect, -2), 0, 1);
  return v;
}
float hash2(float2 p) {
  float3 h = frac(p.xyx * 0.1031);
  h += dot(h, h.yzx + 33.33);
  return frac((h.x + h.y) * h.z);
}
float noise2(float2 p) {
  float2 i = floor(p), f = frac(p);
  f = f * f * (3 - 2 * f);
  return lerp(lerp(hash2(i), hash2(i + float2(1,0)), f.x),
              lerp(hash2(i + float2(0,1)), hash2(i + 1), f.x), f.y);
}
float4 ps(V v) : SV_Target {
  float2 q = v.q;
  float fade = saturate(1 - dot(q, q));
  fade *= smoothstep(-1.05, -0.45, dot(q, motion.zw));
  // Attenuate the whole cloud based on its centre. Cutting each pixel
  // against the projected hull stamps the same polygon into every puff.
  float2 p = puff.xy;
  float4 x = float4(1,.92388,.707107,.382683);
  float4 y = float4(0,.382683,.707107,.92388);
  float4 a = p.x * x + p.y * y;
  float4 b = p.y * x - p.x * y;
  float4 outside = max(max(lowA - a, a - highA), max(lowB - b, b - highB));
  float gap = max(max(outside.x, outside.y), max(outside.z, outside.w));
  float width = max(2.0 * feather, puff.z);
  fade *= lerp(0.045, 1.0, smoothstep(-0.25 * width, 0.85 * width, gap));
  if (fade <= 0) discard;
  float2 cell = q * 3.1 + motion.y + motion.x * float2(0.26, 0.58);
  float n = noise2(cell);
  n = 0.55 * n + 0.28 * noise2(cell * 2.17 + n) + 0.17 * noise2(cell * 5.6 + n);
  float density = puff.w * fade * fade * smoothstep(0.12, 0.86, n) * 2.1;
  return float4(float3(0.60, 0.62, 0.65) * (0.84 + 0.30 * n), 1 - exp(-density));
}
)";

bool EnsureSmoke(Renderer& r) {
  if (r.smoke_pipeline) return true;
  if (r.smoke_failed) return false;
  ID3DBlob *vs = nullptr, *ps = nullptr;
  const auto compile = [](const char* entry, const char* target, ID3DBlob** shader) {
    ID3DBlob* errors = nullptr;
    const HRESULT hr = D3DCompile(kSmokeShader, sizeof(kSmokeShader) - 1, nullptr, nullptr, nullptr, entry,
                                  target, 0, 0, shader, &errors);
    if (errors) {
      log::Line("tire smoke: %s", static_cast<const char*>(errors->GetBufferPointer()));
      errors->Release();
    }
    return SUCCEEDED(hr);
  };
  if (compile("vs", "vs_5_0", &vs) && compile("ps", "ps_5_0", &ps)) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = r.grade_root;
    desc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    auto& blend = desc.BlendState.RenderTarget[0];
    blend.BlendEnable = TRUE;
    blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
    blend.DestBlendAlpha = D3D12_BLEND_ONE;
    blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.SampleMask = UINT_MAX;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = r.grade_format;
    desc.SampleDesc.Count = 1;
    if (FAILED(r.device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&r.smoke_pipeline))))
      log::Line("tire smoke: pipeline creation failed");
  }
  if (vs) vs->Release();
  if (ps) ps->Release();
  r.smoke_failed = !r.smoke_pipeline;
  return !r.smoke_failed;
}

// The pass's shaders, pipeline and source texture, made when the first graded frame comes and anew
// when the picture's size or format changes. False when this picture cannot be graded.
bool EnsureGrade(Renderer& r, ID3D12Resource* buffer) {
  if (r.grade_failed) return false;
  const D3D12_RESOURCE_DESC desc = buffer->GetDesc();
  if (!GradeFormat(desc.Format)) {
    GradeProblem("the picture's format (" + std::to_string(static_cast<unsigned>(desc.Format)) + ") is not one the grade is written for");
    return false;
  }
  if (!r.grade_root) {
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 3;
    D3D12_ROOT_PARAMETER parameters[3] = {};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[0].Constants.Num32BitValues = std::max<UINT>(kSmokeFloats + 1, kGradeFloats + 28);
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[1].DescriptorTable.NumDescriptorRanges = 1;
    parameters[1].DescriptorTable.pDescriptorRanges = &range;
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_DESCRIPTOR_RANGE depth_range = range;
    depth_range.NumDescriptors = 1;
    depth_range.BaseShaderRegister = 3;
    parameters[2] = parameters[1];
    parameters[2].DescriptorTable.pDescriptorRanges = &depth_range;
    parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC root{};
    root.NumParameters = 3;
    root.pParameters = parameters;
    root.NumStaticSamplers = 1;
    root.pStaticSamplers = &sampler;
    ID3DBlob* blob = nullptr;
    if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr)) ||
        FAILED(r.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&r.grade_root)))) {
      if (blob) blob->Release();
      r.grade_failed = true;
      GradeProblem("Direct3D 12 gives no root signature for the grade");
      return false;
    }
    blob->Release();
  }
  if (!r.grade_pipeline || r.grade_format != desc.Format) {
    if (r.grade_pipeline) {
      Drain(r);
      Release(r.grade_pipeline);
      Release(r.smoke_pipeline);
      r.smoke_failed = false;
    }
    ID3DBlob* vertex = nullptr;
    ID3DBlob* pixel = nullptr;
    ID3DBlob* said = nullptr;
    if (FAILED(D3DCompile(kGradeVertex, sizeof(kGradeVertex) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vertex, nullptr)) ||
        FAILED(D3DCompile(kGradePixel, sizeof(kGradePixel) - 1, nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &pixel, &said))) {
      std::string why = "its shader does not compile";
      if (said) why += std::string(": ") + std::string(static_cast<const char*>(said->GetBufferPointer()), said->GetBufferSize());
      if (said) said->Release();
      if (vertex) vertex->Release();
      if (pixel) pixel->Release();
      r.grade_failed = true;
      GradeProblem(why);
      return false;
    }
    if (said) said->Release();
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
    pipeline.pRootSignature = r.grade_root;
    pipeline.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
    pipeline.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
    pipeline.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pipeline.SampleMask = UINT_MAX;
    pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pipeline.NumRenderTargets = 1;
    pipeline.RTVFormats[0] = desc.Format;
    pipeline.SampleDesc.Count = 1;
    const HRESULT made = r.device->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&r.grade_pipeline));
    vertex->Release();
    pixel->Release();
    if (FAILED(made)) {
      r.grade_failed = true;
      GradeProblem("Direct3D 12 gives no pipeline for the grade");
      return false;
    }
    r.grade_format = desc.Format;
  }
  if (!r.grade_source[0] || r.grade_width != desc.Width || r.grade_height != desc.Height || r.grade_source_format != desc.Format) {
    if (r.grade_source[0]) {
      Drain(r);
      for (auto& texture : r.grade_source) Release(texture);
    }
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC texture{};
    texture.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture.Width = desc.Width;
    texture.Height = desc.Height;
    texture.DepthOrArraySize = 1;
    texture.MipLevels = 1;
    texture.Format = desc.Format;
    texture.SampleDesc.Count = 1;
    r.light_history = 0;
    for (auto& source : r.grade_source) {
      if (FAILED(r.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture,
          D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&source)))) {
        for (auto& allocated : r.grade_source) Release(allocated);
        GradeProblem("Could not allocate grade history");
        return false;
      }
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = desc.Format;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = 1;
    D3D12_CPU_DESCRIPTOR_HANDLE at = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
    at.ptr += static_cast<SIZE_T>(kGradeSlot) * r.texture_size;
    for (UINT i = 0; i < 5; ++i) {
      r.device->CreateShaderResourceView(r.grade_source[i % 3], &view, at);
      at.ptr += r.texture_size;
    }
    r.grade_width = static_cast<UINT>(desc.Width);
    r.grade_height = desc.Height;
    r.grade_source_format = desc.Format;
  }
  return true;
}

// Grades the game's frame in its own buffer, which is in the PRESENT state before and after. With
// commands of its own, given to the queue before anything else of this frame: a measurement and the
// editor's copy of the picture then find the graded frame.
bool GradeFrame(Renderer& r, ID3D12Resource* buffer, FrameSlot& slot, UINT index, const Grade& grade,
                const std::vector<SmokeSprite>& smoke, int phone_seconds, bool portrait, double export_time, uint64_t light_key) {
  if (!EnsureGrade(r, buffer)) return false;
  if (!slot.grade_allocator &&
      FAILED(r.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&slot.grade_allocator)))) {
    return false;
  }
  if (FAILED(slot.grade_allocator->Reset()) || FAILED(r.list->Reset(slot.grade_allocator, nullptr))) return false;
  float k[kGradeFloats + 28] = {};
  // The grain moves with each frame; in a video with its pictures, the same in each making of it.
  const unsigned grain = export_time >= 0 ? static_cast<unsigned>(std::llround(export_time * 1000.0)) : r.grade_frame;
  ++r.grade_frame;
  GradeConstants(grade, r.grade_width, r.grade_height, grain, k);
  GradeOptics(grade, k + kGradeFloats + 4);
  k[kGradeFloats + 8] = std::clamp(grade.fisheye, 0.0f, 1.0f);
  k[kGradeFloats + 9] = grade.contrast;
  k[kGradeFloats + 10] = grade.saturation;
  k[kGradeFloats + 11] = grade.temperature;
  k[15] = static_cast<float>(phone_seconds + 1);  // zero disables the phone UI
  k[kGradeFloats] = portrait ? 1.0f : 0.0f;
  const float zoom = phone_seconds >= 0 ? PhoneZoom(fly::Seen().fov) : 1.f;
  k[kGradeFloats + 1] = zoom;
  if (phone_seconds < 0) r.zoom_ui = {};
  const double now = export_time >= 0 ? export_time :
      std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
  k[kGradeFloats + 2] = phone_seconds >= 0 ? r.zoom_ui.Update(zoom, now, export_time >= 0) : 0.f;
  D3D12_CPU_DESCRIPTOR_HANDLE target = r.target_heap->GetCPUDescriptorHandleForHeapStart();
  target.ptr += static_cast<SIZE_T>(index) * r.target_size;
  r.device->CreateRenderTargetView(buffer, nullptr, target);
  const D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(r.grade_width), static_cast<float>(r.grade_height), 0.0f, 1.0f};
  const D3D12_RECT all{0, 0, static_cast<LONG>(r.grade_width), static_cast<LONG>(r.grade_height)};
  r.list->RSSetViewports(1, &viewport);
  r.list->RSSetScissorRects(1, &all);
  r.list->SetGraphicsRootSignature(r.grade_root);
  if (!smoke.empty() && EnsureSmoke(r)) {
    Transition(r.list, buffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    r.list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    r.list->SetPipelineState(r.smoke_pipeline);
    r.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    const float aspect = viewport.Width / viewport.Height;
    r.list->SetGraphicsRoot32BitConstants(0, 1, &aspect, kSmokeFloats);
    const float half = portrait ? std::min(aspect, 9.0f / 16.0f) * 0.5f : aspect * 0.5f;
    if (portrait) {
      const LONG left = std::max(0L, static_cast<LONG>(viewport.Width * 0.5f - half * viewport.Height) - 2);
      const D3D12_RECT crop{left, 0, all.right - left, all.bottom};
      r.list->RSSetScissorRects(1, &crop);
    }
    for (const SmokeSprite& s : smoke) {
      if (s.x + s.radius < -half || s.x - s.radius > half) continue;
      r.list->SetGraphicsRoot32BitConstants(0, kSmokeFloats, &s, 0);
      r.list->DrawInstanced(4, 1, 0, 0);
    }
    if (portrait) r.list->RSSetScissorRects(1, &all);
    Transition(r.list, buffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
  } else {
    Transition(r.list, buffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
  }
  const uint64_t present = PresentCount();
  if (!light_key || light_key != r.light_key || present != r.light_present + 1) r.light_history = 0;
  k[kGradeFloats + 3] = static_cast<float>(r.light_history);
  auto* current = r.grade_source[r.source_index];
  Transition(r.list, current, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
  r.list->CopyResource(current, buffer);
  Transition(r.list, current, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
  Transition(r.list, buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
  r.list->OMSetRenderTargets(1, &target, FALSE, nullptr);
  r.list->SetPipelineState(r.grade_pipeline);
  r.list->SetDescriptorHeaps(1, &r.texture_heap);
  auto depth_srv = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  UINT depth_index = 11;  // typed null, including when the option is disabled
  if (scene_depth::requested.load()) {
    std::lock_guard<std::mutex> lock(scene_depth::mutex);
    const auto& z = scene_depth::snapshot;
    if (scene_depth::texture && scene_depth::Available()) {
      depth_index = 12 + scene_depth::generation % 2;   // the last one's may still be in use
      if (r.depth_bound != scene_depth::generation) {
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        auto cpu = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr += static_cast<SIZE_T>(depth_index) * r.texture_size;
        r.device->CreateShaderResourceView(scene_depth::texture, &srv, cpu);
        r.depth_bound = scene_depth::generation;
      }
      float* values = k + kGradeFloats + 12;
      values[0] = 1.f / (z.inverted ? z.far_plane : z.near_plane);
      values[1] = 1.f / (z.inverted ? z.near_plane : z.far_plane) - values[0];
      values[2] = static_cast<float>(z.width);
      values[3] = static_cast<float>(z.height);
      const auto& lens = scene_depth::lens;
      const auto& s = lens.seen;
      // The pattern of the looks turns from frame to frame only where frames are averaged: a still pattern
      // does not crawl in a picture that is watched.
      const double seed = lens.averaged ? static_cast<double>(r.grade_frame % 4096) : 0.0;
      const float turn = static_cast<float>(std::fmod(seed * 0.7548776662, 1.0) * 6.283185307);
      const float inside = lens.averaged ? static_cast<float>(std::fmod(seed * 0.5698402910, 1.0)) : 0.5f;
      const float told[] = {s.most, s.power, s.scale, static_cast<float>(lens.blurs ? lens.looks : 0), s.axis[0], s.axis[1], s.axis[2], turn,
                            lens.highlights, static_cast<float>(lens.blades), inside, lens.shows_focus ? 1.f : 0.f};
      std::copy_n(told, 12, values + 4);
      k[kGradeFloats + 3] = 0;  // never mix another frame's colour with this depth
    }
  }
  depth_srv.ptr += static_cast<UINT64>(depth_index) * r.texture_size;
  r.list->SetGraphicsRootDescriptorTable(2, depth_srv);
  r.list->SetGraphicsRoot32BitConstants(0, kGradeFloats + 28, k, 0);
  D3D12_GPU_DESCRIPTOR_HANDLE source = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  source.ptr += static_cast<UINT64>(kGradeSlot + r.source_index) * r.texture_size;
  r.list->SetGraphicsRootDescriptorTable(1, source);
  r.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  r.list->DrawInstanced(3, 1, 0, 0);
  Transition(r.list, buffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
  if (FAILED(r.list->Close())) return false;
  if (depth_index >= 12) scene_depth::rendered.store(GetTickCount64());
  r.light_present = present;
  r.light_key = light_key;
  r.light_history = light_key ? std::min(2u, r.light_history + 1) : 0;
  r.source_index = (r.source_index + 2) % 3;
  ID3D12CommandList* lists[] = {r.list};
  r.queue->ExecuteCommandLists(1, lists);
  ++r.fence_value;
  r.queue->Signal(r.fence, r.fence_value);
  slot.fence_value = r.fence_value;
  return true;
}

// Render the clean picture into a single tile using the existing ImGui
// image pipeline. No CPU readback, second Present, or scene camera change.
ImTextureID PathSheet(Renderer& r) {
  if (!r.path_sheet) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    auto desc = r.picture->GetDesc();
    desc.Width = PathPreview::width * PathPreview::columns;
    desc.Height = PathPreview::height * PathPreview::rows;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if (FAILED(r.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&r.path_sheet)))) return nullptr;
    auto target = r.target_heap->GetCPUDescriptorHandleForHeapStart();
    target.ptr += static_cast<SIZE_T>(kMaxBuffers) * r.target_size;
    r.device->CreateRenderTargetView(r.path_sheet, nullptr, target);
    auto slot = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
    slot.ptr += static_cast<SIZE_T>(kPathSlot) * r.texture_size;
    r.device->CreateShaderResourceView(r.path_sheet, nullptr, slot);
  }
  auto handle = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  handle.ptr += static_cast<UINT64>(kPathSlot) * r.texture_size;
  return reinterpret_cast<ImTextureID>(handle.ptr);
}

void BeginTile(const ImDrawList*, const ImDrawCmd* cmd) {
  Renderer& r = *static_cast<Renderer*>(cmd->UserCallbackData);
  Transition(r.list, r.path_sheet, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
  auto target = r.target_heap->GetCPUDescriptorHandleForHeapStart();
  target.ptr += static_cast<SIZE_T>(kMaxBuffers) * r.target_size;
  r.list->OMSetRenderTargets(1, &target, FALSE, nullptr);
  const int slot = r.path_frames.pending;
  D3D12_VIEWPORT tile{static_cast<float>((slot % PathPreview::columns) * PathPreview::width),
                      static_cast<float>((slot / PathPreview::columns) * PathPreview::height),
                      PathPreview::width, PathPreview::height, 0.0f, 1.0f};
  r.list->RSSetViewports(1, &tile);
}

void EndTile(const ImDrawList*, const ImDrawCmd* cmd) {
  Renderer& r = *static_cast<Renderer*>(cmd->UserCallbackData);
  Transition(r.list, r.path_sheet, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  r.list->OMSetRenderTargets(1, &r.back_target, FALSE, nullptr);
}

bool IsSupportedScrubFormat(DXGI_FORMAT fmt) {
  switch (fmt) {
    case DXGI_FORMAT_R10G10B10A2_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
      return true;
    default:
      return false;
  }
}

bool EnsureScrubCapture(Renderer& r, UINT width, UINT height, DXGI_FORMAT fmt) {
  if (width == 0 || height == 0 || (width & 3u) != 0 || (height & 3u) != 0) return false;
  if (fmt != r.format || !IsSupportedScrubFormat(fmt)) return false;
  if (r.scrub_rt && r.scrub_w == width && r.scrub_h == height && r.scrub_format == fmt) return true;
  if (r.scrub_rt) {
    Drain(r);
    Release(r.scrub_rt);
    for (FrameSlot& slot : r.slots) {
      Release(slot.scrub_readback);
      slot.scrub_pending = false;
    }
    r.scrub_w = r.scrub_h = 0;
    r.scrub_format = DXGI_FORMAT_UNKNOWN;
    r.scrub_readback_bytes = 0;
  }
  D3D12_HEAP_PROPERTIES def_heap{};
  def_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC rt{};
  rt.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  rt.Width = width;
  rt.Height = height;
  rt.DepthOrArraySize = 1;
  rt.MipLevels = 1;
  rt.Format = fmt;
  rt.SampleDesc.Count = 1;
  rt.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
  rt.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
  if (FAILED(r.device->CreateCommittedResource(&def_heap, D3D12_HEAP_FLAG_NONE, &rt,
                                               D3D12_RESOURCE_STATE_COPY_SOURCE, nullptr,
                                               IID_PPV_ARGS(&r.scrub_rt)))) {
    return false;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE rtv = r.target_heap->GetCPUDescriptorHandleForHeapStart();
  rtv.ptr += static_cast<SIZE_T>(kMaxBuffers + 1) * r.target_size;
  r.device->CreateRenderTargetView(r.scrub_rt, nullptr, rtv);

  UINT64 total_bytes = 0;
  r.device->GetCopyableFootprints(&rt, 0, 1, 0, &r.scrub_footprint, nullptr, nullptr, &total_bytes);
  D3D12_HEAP_PROPERTIES rb_heap{};
  rb_heap.Type = D3D12_HEAP_TYPE_READBACK;
  D3D12_RESOURCE_DESC buf{};
  buf.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  buf.Width = total_bytes;
  buf.Height = 1;
  buf.DepthOrArraySize = 1;
  buf.MipLevels = 1;
  buf.Format = DXGI_FORMAT_UNKNOWN;
  buf.SampleDesc.Count = 1;
  buf.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  for (UINT i = 0; i < r.buffers && i < kMaxBuffers; ++i) {
    if (FAILED(r.device->CreateCommittedResource(&rb_heap, D3D12_HEAP_FLAG_NONE, &buf,
                                                 D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                 IID_PPV_ARGS(&r.slots[i].scrub_readback)))) {
      Release(r.scrub_rt);
      for (FrameSlot& slot : r.slots) {
        Release(slot.scrub_readback);
        slot.scrub_pending = false;
      }
      return false;
    }
  }
  r.scrub_w = width;
  r.scrub_h = height;
  r.scrub_format = fmt;
  r.scrub_readback_bytes = total_bytes;
  return true;
}

void BeginScrubRt(const ImDrawList*, const ImDrawCmd* cmd) {
  Renderer& r = *static_cast<Renderer*>(cmd->UserCallbackData);
  Transition(r.list, r.scrub_rt, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
  D3D12_CPU_DESCRIPTOR_HANDLE target = r.target_heap->GetCPUDescriptorHandleForHeapStart();
  target.ptr += static_cast<SIZE_T>(kMaxBuffers + 1) * r.target_size;
  r.list->OMSetRenderTargets(1, &target, FALSE, nullptr);
  D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(r.scrub_w), static_cast<float>(r.scrub_h), 0.0f, 1.0f};
  r.list->RSSetViewports(1, &vp);
}

void EndScrubRt(const ImDrawList*, const ImDrawCmd* cmd) {
  Renderer& r = *static_cast<Renderer*>(cmd->UserCallbackData);
  Transition(r.list, r.scrub_rt, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
  if (r.scrub_active_slot && r.scrub_active_slot->scrub_readback) {
    D3D12_TEXTURE_COPY_LOCATION dst{};
    dst.pResource = r.scrub_active_slot->scrub_readback;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint = r.scrub_footprint;
    D3D12_TEXTURE_COPY_LOCATION src{};
    src.pResource = r.scrub_rt;
    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    src.SubresourceIndex = 0;
    r.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
  }
  r.list->OMSetRenderTargets(1, &r.back_target, FALSE, nullptr);
}

void HarvestScrubCapture(Renderer& r, FrameSlot& slot) {
  if (!slot.scrub_pending) return;
  slot.scrub_pending = false;
  const ScrubCaptureCallback cb = g_scrub_capture_cb.load(std::memory_order_acquire);
  if (!cb || !slot.scrub_readback || r.scrub_w == 0 || r.scrub_h == 0 || r.scrub_readback_bytes == 0) return;
  if (slot.scrub_meta.width != r.scrub_w || slot.scrub_meta.height != r.scrub_h ||
      slot.scrub_meta.dxgi_format != static_cast<uint32_t>(r.scrub_format)) {
    return;
  }
  const D3D12_RANGE read_range{0, static_cast<SIZE_T>(r.scrub_readback_bytes)};
  void* mapped = nullptr;
  if (FAILED(slot.scrub_readback->Map(0, &read_range, &mapped)) || !mapped) return;
  const size_t row_bytes = static_cast<size_t>(r.scrub_w) * 4u;
  const size_t src_pitch = r.scrub_footprint.Footprint.RowPitch;
  std::vector<uint8_t> raw(row_bytes * r.scrub_h);
  const uint8_t* src = static_cast<const uint8_t*>(mapped) + r.scrub_footprint.Offset;
  for (UINT y = 0; y < r.scrub_h; ++y) {
    std::memcpy(raw.data() + static_cast<size_t>(y) * row_bytes, src + static_cast<size_t>(y) * src_pitch, row_bytes);
  }
  const D3D12_RANGE written{0, 0};
  slot.scrub_readback->Unmap(0, &written);
  cb(slot.scrub_meta, std::move(raw), row_bytes);
}

ImTextureID PictureId(const Renderer& r) {
  D3D12_GPU_DESCRIPTOR_HANDLE handle = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  handle.ptr += static_cast<UINT64>(kPictureSlot) * r.texture_size;
  return reinterpret_cast<ImTextureID>(handle.ptr);
}

// The sheet of the soldiers' portraits, with a view for the editor to draw its cards through, and
// the buffer a cell's pixels go to the graphics card in. Made when the first portrait is there.
bool EnsurePortraits(Renderer& r) {
  if (r.portraits) return true;
  if (r.portraits_failed) return false;
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC sheet{};
  sheet.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  sheet.Width = kPortraitSheetWidth;
  sheet.Height = kPortraitSheetHeight;
  sheet.DepthOrArraySize = 1;
  sheet.MipLevels = 1;
  sheet.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sheet.SampleDesc.Count = 1;
  sheet.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
  D3D12_RESOURCE_DESC cell = sheet;
  cell.Width = kPortraitWidth;
  cell.Height = kPortraitHeight;
  UINT64 bytes = 0;
  r.device->GetCopyableFootprints(&cell, 0, 1, 0, &r.portrait_footprint, nullptr, nullptr, &bytes);
  D3D12_HEAP_PROPERTIES upload{};
  upload.Type = D3D12_HEAP_TYPE_UPLOAD;
  D3D12_RESOURCE_DESC buffer{};
  buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  buffer.Width = bytes;
  buffer.Height = 1;
  buffer.DepthOrArraySize = 1;
  buffer.MipLevels = 1;
  buffer.Format = DXGI_FORMAT_UNKNOWN;
  buffer.SampleDesc.Count = 1;
  buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  if (bytes == 0 ||
      FAILED(r.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &sheet,
                                               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                                               IID_PPV_ARGS(&r.portraits))) ||
      FAILED(r.device->CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_GENERIC_READ,
                                               nullptr, IID_PPV_ARGS(&r.portrait_upload)))) {
    Release(r.portraits);
    Release(r.portrait_upload);
    r.portraits_failed = true;   // not tried again on every frame
    return false;
  }
  D3D12_SHADER_RESOURCE_VIEW_DESC view{};
  view.Format = sheet.Format;
  view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  view.Texture2D.MipLevels = 1;
  D3D12_CPU_DESCRIPTOR_HANDLE slot = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
  slot.ptr += static_cast<SIZE_T>(kPortraitSlot) * r.texture_size;
  r.device->CreateShaderResourceView(r.portraits, &view, slot);
  return true;
}

ImTextureID PortraitsId(const Renderer& r) {
  D3D12_GPU_DESCRIPTOR_HANDLE handle = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  handle.ptr += static_cast<UINT64>(kPortraitSlot) * r.texture_size;
  return reinterpret_cast<ImTextureID>(handle.ptr);
}

// One portrait that the sheet does not have yet goes into it with this frame's commands. True when
// commands were added: the frame's work must then be done before the buffer is used again.
bool UploadPortrait(Renderer& r) {
  if (g_portraits_waiting.load(std::memory_order_acquire) <= 0 || !EnsurePortraits(r)) return false;
  void* mapped = nullptr;
  const D3D12_RANGE none{0, 0};
  if (FAILED(r.portrait_upload->Map(0, &none, &mapped)) || !mapped) return false;
  int cell = -1;
  {
    std::lock_guard<std::mutex> lock(g_portrait_mutex);
    for (int i = 0; i < kPortraitCells && cell < 0; ++i) {
      if (g_portrait_waiting[i]) cell = i;
    }
    if (cell >= 0) {
      const size_t row = static_cast<size_t>(kPortraitWidth) * 4;
      const uint8_t* from = g_portrait_pixels[cell].data();
      uint8_t* to = static_cast<uint8_t*>(mapped) + r.portrait_footprint.Offset;
      for (int y = 0; y < kPortraitHeight; ++y) {
        std::memcpy(to + static_cast<size_t>(y) * r.portrait_footprint.Footprint.RowPitch, from + static_cast<size_t>(y) * row, row);
      }
      g_portrait_waiting[cell] = false;
      g_portraits_waiting.fetch_sub(1);
    }
  }
  r.portrait_upload->Unmap(0, nullptr);
  int x = 0, y = 0;
  if (cell < 0 || !PortraitCellOrigin(cell, &x, &y)) return false;
  Transition(r.list, r.portraits, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
  D3D12_TEXTURE_COPY_LOCATION to{};
  to.pResource = r.portraits;
  to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  to.SubresourceIndex = 0;
  D3D12_TEXTURE_COPY_LOCATION from{};
  from.pResource = r.portrait_upload;
  from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  from.PlacedFootprint = r.portrait_footprint;
  r.list->CopyTextureRegion(&to, static_cast<UINT>(x), static_cast<UINT>(y), 0, &from, nullptr);
  Transition(r.list, r.portraits, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  return true;
}

bool EnsureVehiclePreviews(Renderer& r) {
  if (r.vehicle_previews) return true;
  if (r.vehicle_previews_failed) return false;
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC sheet{};
  sheet.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  sheet.Width = kVehiclePreviewSheetWidth;
  sheet.Height = kVehiclePreviewSheetHeight;
  sheet.DepthOrArraySize = 1;
  sheet.MipLevels = 1;
  sheet.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sheet.SampleDesc.Count = 1;
  sheet.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
  D3D12_RESOURCE_DESC cell = sheet;
  cell.Width = kVehiclePreviewWidth;
  cell.Height = kVehiclePreviewHeight;
  UINT64 bytes = 0;
  r.device->GetCopyableFootprints(&cell, 0, 1, 0, &r.vehicle_preview_footprint, nullptr, nullptr, &bytes);
  D3D12_HEAP_PROPERTIES upload{};
  upload.Type = D3D12_HEAP_TYPE_UPLOAD;
  D3D12_RESOURCE_DESC buffer{};
  buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  buffer.Width = bytes;
  buffer.Height = 1;
  buffer.DepthOrArraySize = 1;
  buffer.MipLevels = 1;
  buffer.Format = DXGI_FORMAT_UNKNOWN;
  buffer.SampleDesc.Count = 1;
  buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  if (bytes == 0 ||
      FAILED(r.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &sheet,
                                               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                                               IID_PPV_ARGS(&r.vehicle_previews))) ||
      FAILED(r.device->CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_GENERIC_READ,
                                               nullptr, IID_PPV_ARGS(&r.vehicle_preview_upload)))) {
    Release(r.vehicle_previews);
    Release(r.vehicle_preview_upload);
    r.vehicle_previews_failed = true;
    return false;
  }
  D3D12_SHADER_RESOURCE_VIEW_DESC view{};
  view.Format = sheet.Format;
  view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  view.Texture2D.MipLevels = 1;
  D3D12_CPU_DESCRIPTOR_HANDLE slot = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
  slot.ptr += static_cast<SIZE_T>(kVehiclePreviewSlot) * r.texture_size;
  r.device->CreateShaderResourceView(r.vehicle_previews, &view, slot);
  return true;
}

ImTextureID VehiclePreviewsId(const Renderer& r) {
  D3D12_GPU_DESCRIPTOR_HANDLE handle = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  handle.ptr += static_cast<UINT64>(kVehiclePreviewSlot) * r.texture_size;
  return reinterpret_cast<ImTextureID>(handle.ptr);
}

ImTextureID RamPreviewId(const Renderer& r) {
  D3D12_GPU_DESCRIPTOR_HANDLE handle = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  handle.ptr += static_cast<UINT64>(kRamPreviewSlot) * r.texture_size;
  return reinterpret_cast<ImTextureID>(handle.ptr);
}

bool EnsureRamPreview(Renderer& r, UINT width, UINT height) {
  if (width == 0 || height == 0 || (width & 3u) != 0 || (height & 3u) != 0) return false;
  if (r.ram_preview && r.ram_preview_width == width && r.ram_preview_height == height) return true;
  if (r.ram_preview) {
    if (r.queue && r.fence && r.event) {
      ++r.fence_value;
      if (SUCCEEDED(r.queue->Signal(r.fence, r.fence_value))) WaitForFence(r, r.fence_value, 2000);
    }
    Release(r.ram_preview);
    for (FrameSlot& slot : r.slots) Release(slot.ram_preview_upload);
    r.ram_preview_rows = 0;
    r.ram_preview_row_bytes = 0;
    r.ram_preview_width = r.ram_preview_height = 0;
    r.ram_preview_tag = 0;
  }
  D3D12_HEAP_PROPERTIES def_heap{};
  def_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC tex{};
  tex.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  tex.Width = width;
  tex.Height = height;
  tex.DepthOrArraySize = 1;
  tex.MipLevels = 1;
  tex.Format = DXGI_FORMAT_BC1_UNORM;
  tex.SampleDesc.Count = 1;
  tex.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
  if (FAILED(r.device->CreateCommittedResource(&def_heap, D3D12_HEAP_FLAG_NONE, &tex,
                                               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                                               IID_PPV_ARGS(&r.ram_preview)))) {
    return false;
  }
  UINT num_rows = 0;
  UINT64 row_bytes = 0;
  UINT64 upload_bytes = 0;
  r.device->GetCopyableFootprints(&tex, 0, 1, 0, &r.ram_preview_footprint, &num_rows, &row_bytes, &upload_bytes);
  D3D12_HEAP_PROPERTIES up_heap{};
  up_heap.Type = D3D12_HEAP_TYPE_UPLOAD;
  D3D12_RESOURCE_DESC buf{};
  buf.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  buf.Width = upload_bytes;
  buf.Height = 1;
  buf.DepthOrArraySize = 1;
  buf.MipLevels = 1;
  buf.Format = DXGI_FORMAT_UNKNOWN;
  buf.SampleDesc.Count = 1;
  buf.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  for (UINT i = 0; i < r.buffers && i < kMaxBuffers; ++i) {
    if (FAILED(r.device->CreateCommittedResource(&up_heap, D3D12_HEAP_FLAG_NONE, &buf,
                                                 D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                 IID_PPV_ARGS(&r.slots[i].ram_preview_upload)))) {
      Release(r.ram_preview);
      for (FrameSlot& slot : r.slots) Release(slot.ram_preview_upload);
      return false;
    }
  }
  D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
  srv.Format = DXGI_FORMAT_BC1_UNORM;
  srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  srv.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
      D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0, D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_1,
      D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_2, D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1);
  srv.Texture2D.MipLevels = 1;
  D3D12_CPU_DESCRIPTOR_HANDLE slot_cpu = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
  slot_cpu.ptr += static_cast<SIZE_T>(kRamPreviewSlot) * r.texture_size;
  r.device->CreateShaderResourceView(r.ram_preview, &srv, slot_cpu);
  r.ram_preview_rows = num_rows;
  r.ram_preview_row_bytes = row_bytes;
  r.ram_preview_width = width;
  r.ram_preview_height = height;
  r.ram_preview_tag = 0;
  return true;
}

void UploadRamPreview(Renderer& r, FrameSlot& slot) {
  PendingRamPreview pending;
  {
    std::lock_guard<std::mutex> lock(g_ram_preview_mutex);
    pending = g_ram_preview_pending;
  }
  if (!pending.pixels || pending.width == 0 || pending.height == 0 || pending.tag == 0) return;
  const size_t expected = Bc1ByteSize(pending.width, pending.height);
  if (expected == 0 || pending.pixels->size() < expected) return;
  if (!EnsureRamPreview(r, pending.width, pending.height) || !slot.ram_preview_upload) return;
  if (pending.tag == r.ram_preview_tag) return;

  void* mapped = nullptr;
  const D3D12_RANGE none{0, 0};
  if (FAILED(slot.ram_preview_upload->Map(0, &none, &mapped)) || !mapped) return;
  const size_t src_row = static_cast<size_t>(r.ram_preview_row_bytes);
  const uint8_t* from = pending.pixels->data();
  uint8_t* to = static_cast<uint8_t*>(mapped) + r.ram_preview_footprint.Offset;
  const size_t dst_pitch = r.ram_preview_footprint.Footprint.RowPitch;
  for (UINT y = 0; y < r.ram_preview_rows; ++y) {
    std::memcpy(to + static_cast<size_t>(y) * dst_pitch, from + static_cast<size_t>(y) * src_row, src_row);
  }
  slot.ram_preview_upload->Unmap(0, nullptr);

  Transition(r.list, r.ram_preview, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
  D3D12_TEXTURE_COPY_LOCATION dst_loc{};
  dst_loc.pResource = r.ram_preview;
  dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  dst_loc.SubresourceIndex = 0;
  D3D12_TEXTURE_COPY_LOCATION src_loc{};
  src_loc.pResource = slot.ram_preview_upload;
  src_loc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  src_loc.PlacedFootprint = r.ram_preview_footprint;
  r.list->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
  Transition(r.list, r.ram_preview, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  r.ram_preview_tag = pending.tag;
}

bool UploadVehiclePreview(Renderer& r) {
  if (g_vehicle_previews_waiting.load(std::memory_order_acquire) <= 0 || !EnsureVehiclePreviews(r)) return false;
  void* mapped = nullptr;
  const D3D12_RANGE none{0, 0};
  if (FAILED(r.vehicle_preview_upload->Map(0, &none, &mapped)) || !mapped) return false;
  int cell = -1;
  {
    std::lock_guard<std::mutex> lock(g_vehicle_preview_mutex);
    for (int i = 0; i < kVehiclePreviewCells && cell < 0; ++i) {
      if (g_vehicle_preview_waiting[i]) cell = i;
    }
    if (cell >= 0) {
      const size_t row = static_cast<size_t>(kVehiclePreviewWidth) * 4;
      const uint8_t* from = g_vehicle_preview_pixels[cell].data();
      uint8_t* to = static_cast<uint8_t*>(mapped) + r.vehicle_preview_footprint.Offset;
      for (int y = 0; y < kVehiclePreviewHeight; ++y) {
        std::memcpy(to + static_cast<size_t>(y) * r.vehicle_preview_footprint.Footprint.RowPitch,
                    from + static_cast<size_t>(y) * row, row);
      }
      g_vehicle_preview_waiting[cell] = false;
      g_vehicle_previews_waiting.fetch_sub(1);
    }
  }
  r.vehicle_preview_upload->Unmap(0, nullptr);
  int x = 0, y = 0;
  if (cell < 0 || !VehiclePreviewCellOrigin(cell, &x, &y)) return false;
  Transition(r.list, r.vehicle_previews, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
  D3D12_TEXTURE_COPY_LOCATION to{};
  to.pResource = r.vehicle_previews;
  to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  to.SubresourceIndex = 0;
  D3D12_TEXTURE_COPY_LOCATION from{};
  from.pResource = r.vehicle_preview_upload;
  from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  from.PlacedFootprint = r.vehicle_preview_footprint;
  r.list->CopyTextureRegion(&to, static_cast<UINT>(x), static_cast<UINT>(y), 0, &from, nullptr);
  Transition(r.list, r.vehicle_previews, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  return true;
}

bool Down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

double Seconds() {
  LARGE_INTEGER now{};
  LARGE_INTEGER frequency{};
  QueryPerformanceCounter(&now);
  QueryPerformanceFrequency(&frequency);
  return static_cast<double>(now.QuadPart) / static_cast<double>(frequency.QuadPart);
}

// The character a key gives with the modifiers held now, in the keyboard layout of the
// game's window.
void TypeKey(const Renderer& r, ImGuiIO& io, int vk) {
  BYTE state[256] = {};
  for (const int modifier : {VK_SHIFT, VK_LSHIFT, VK_RSHIFT, VK_CONTROL, VK_LCONTROL, VK_RCONTROL, VK_MENU, VK_LMENU, VK_RMENU}) {
    if (Down(modifier)) state[modifier] = 0x80;
  }
  if (GetKeyState(VK_CAPITAL) & 1) state[VK_CAPITAL] = 0x01;
  state[vk] = 0x80;
  const HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(r.window, nullptr));
  wchar_t text[8] = {};
  // 4: leave the keyboard's state (dead keys) as it is.
  const int count = ToUnicodeEx(static_cast<UINT>(vk), MapVirtualKeyExW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC, layout), state,
                                text, 8, 4, layout);
  for (int i = 0; i < count; ++i) {
    if (text[i] >= 0x20 && text[i] != 0x7F) io.AddInputCharacterUTF16(text[i]);
  }
}

// True for a key that types a character: Space, letters, digits, the number pad, punctuation.
bool Types(int vk) {
  return vk == VK_SPACE || (vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z') || (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE) ||
         (vk >= 0xBA && vk <= 0xC0) || (vk >= 0xDB && vk <= 0xDF) || vk == 0xE2;
}

// The keys read for the editor: every key Dear ImGui has a name for (ui/key_codes.h), the
// modifiers by side, and every key that types.
struct ReadKeys {
  bool read[256] = {};
  ReadKeys() {
    for (int vk = 1; vk < 256; ++vk) read[vk] = Types(vk) || ui::ImGuiKeyOfVk(vk) != ImGuiKey_None;
    read[VK_SHIFT] = false;
    read[VK_CONTROL] = false;
    read[VK_MENU] = false;
  }
};

bool Watched(int vk) {
  static const ReadKeys keys;
  return vk > 0 && vk < 256 && keys.read[vk];
}

// Whether a press is kept from the editor. A press the watcher of the director's keys acts on
// (plugin/keys.h: N, the F keys, or whatever the person chose) is, or one press would do two
// things; its character still types. In a text field the keys it reads are its own. Tab goes
// to a text field only: anywhere else Dear ImGui would move the keyboard into one, and Tab does
// nothing in the editor.
bool KeptFromEditor(int vk, bool ctrl, bool shift, bool alt, bool text_field) {
  if (vk == VK_TAB) return !text_field;
  if (vk >= VK_LSHIFT && vk <= VK_RMENU) return false;
  if (text_field && TextFieldKey(vk)) return false;
  Chord chord;
  chord.key = vk;
  chord.ctrl = ctrl;
  chord.shift = shift;
  chord.alt = alt;
  return keys::WatcherTakes(chord);
}

// One of the game's windows is in front.
bool GameInFront() { return game_window::HasInputFocus(); }

// The window under the cursor is the game's own: nothing covers it there. WindowFromPoint sends
// nothing to a window of another thread (it hit-tests those by their rectangles), so the
// presenting thread never waits on the game's window thread here.
bool OverGameWindow(HWND game, POINT screen) {
  const HWND under = WindowFromPoint(screen);
  return game && under && GetAncestor(under, GA_ROOT) == game;
}

// Where the editor's pointer is this frame, in pixels of the picture. It is the system
// cursor: while the free camera is on, the game's hold on the cursor is let go of
// (plugin/game_input.h), so it moves as on the desktop and can leave the window. The game hides
// it over its window; plugin/native_cursor.h shows it again in the editor's shapes, and where
// that is not seen to work the pointer is drawn into the frame instead. While the right mouse
// button flies the camera the cursor is held where it is and hidden; it is there again, in the
// same place, when the button comes up. Behind another window the editor still hears the pointer
// over the game's window (core/screen_pointer.h PointerGate): its title bar and sides take the
// first click, as any window's do. Every frame drawn comes here, a take's too, and the gate hears it
// in one call (PointerGate::Hear): what is held through a take or a flight, or while the editor was
// hidden, is not the editor's after.
// The key that ends a take, for the recording timer: Record's first key, or the free camera's when
// Record has none (either ends it). On the presenting thread only; read again only when the settings
// change.
const std::string& StopKey() {
  static uint64_t revision = 0;
  static std::string text;
  const uint64_t now = keys::Revision();
  if (now != revision || text.empty()) {
    revision = now;
    const Settings settings = keys::Get();
    Chord chord = settings.keys.Get("record");
    if (chord.key == 0) chord = settings.keys.Get("free-camera");
    text = chord.key != 0 ? ChordText(chord) : std::string();
  }
  return text;
}

PointerMode PointerAt(Renderer& r, bool taking, const fly::State& flight, uint32_t buttons, ImVec2* at,
                      PointerGate::Heard* heard) {
  PointerGate::Moment now;
  now.showing = g_showings.load(std::memory_order_acquire);
  now.taking = taking;
  now.steering = !taking && flight.flying && fly::Steering();
  POINT screen{};
  now.cursor = !taking && !now.steering && r.window && GetCursorPos(&screen);
  if (!GameInFront()) {
    r.gate.Away(buttons);
    return PointerMode::Away;
  }
  now.in_front = now.cursor && OverGameWindow(r.window, screen);
  now.over_host = false;
  now.down = buttons;
  *heard = r.gate.Hear(now);
  if (now.steering) return PointerMode::Flying;
  if (!heard->pointer) return PointerMode::Away;
  POINT point = screen;
  RECT client{};
  PicturePoint picture;
  if (!ScreenToClient(r.window, &point) || !GetClientRect(r.window, &client) ||
      !ClientToPicture(point.x, point.y, client.right, client.bottom, r.layout_width, r.height, &picture)) {
    return PointerMode::Away;
  }
  *at = ImVec2(picture.x, picture.y);
  return PointerMode::Cursor;
}

// A mouse button (0 left, 1 right, 2 middle). While the flight holds the raw input it is read
// from there; the system's key state may not see buttons the game's window gets no messages
// for. With legacy messages on (fly::Legacy) it sees them all, and a button counts as down only
// while it agrees: a release that went past the flight's raw input then lets go all the same.
bool ButtonDown(bool raw, int button) {
  static constexpr int kButtonKeys[3] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON};
  if (!raw) return Down(kButtonKeys[button]);
  return fly::ButtonDown(button) && (!fly::Legacy() || Down(kButtonKeys[button]));
}

// The keys all let go of, for the editor: another window has the keyboard, or nobody is heard.
void LetGoOfKeys(Renderer& r, ImGuiIO& io) {
  for (int vk = 1; vk < 256; ++vk) {
    const ImGuiKey key = ui::ImGuiKeyOfVk(vk);
    if (r.down[vk] && key != ImGuiKey_None) io.AddKeyEvent(key, false);
  }
  io.AddKeyEvent(ImGuiKey_ModCtrl, false);
  io.AddKeyEvent(ImGuiKey_ModShift, false);
  io.AddKeyEvent(ImGuiKey_ModAlt, false);
  std::fill(std::begin(r.down), std::end(r.down), false);
}

// The mouse, the buttons and the keys all let go of, for the editor: the pointer is away.
void LetGo(Renderer& r, ImGuiIO& io) {
  io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
  for (int b = 0; b < 5; ++b) io.AddMouseButtonEvent(b, false);
  LetGoOfKeys(r, io);
  fly::TakeWheel();
}

// The buttons as the system has them, a bit each: left, right, middle, then the side buttons, which
// are for the editor's actions a person gave them in Settings > Keys.
uint32_t ButtonsDown(const fly::State& flight) {
  const bool raw = flight.flying && flight.input;
  uint32_t buttons = 0;
  for (int b = 0; b < 3; ++b) buttons |= ButtonDown(raw, b) ? 1u << b : 0u;
  buttons |= Down(VK_XBUTTON1) ? 1u << 3 : 0u;
  buttons |= Down(VK_XBUTTON2) ? 1u << 4 : 0u;
  return buttons;
}

// The hands are on: the editor's pointer and keys are what their steps made them, and the machine's
// mouse and keyboard are not read at all. One step a frame.
void ReadHands(Renderer& r, ImGuiIO& io) {
  if (!r.hands_were_on) {
    // Whatever the machine's keyboard held is let go of first.
    LetGo(r, io);
    r.hands_were_on = true;
    r.hand_buttons = 0;
    r.hand_wait = 0;
    std::fill(std::begin(r.hand_keys), std::end(r.hand_keys), false);
  }
  float wheel = 0;
  std::string typed;
  if (r.hand_wait > 0) {
    --r.hand_wait;
    g_hand_wait.store(r.hand_wait);
  } else {
    HandStep step;
    bool any = false;
    {
      std::lock_guard<std::mutex> lock(g_hands_mutex);
      if (!g_hand_steps.empty()) {
        step = g_hand_steps.front();
        g_hand_steps.pop_front();
        any = true;
      }
    }
    if (any) {
      switch (step.kind) {
        case HandStep::Kind::Move:
          r.hand_x = step.x;
          r.hand_y = step.y;
          break;
        case HandStep::Kind::MoveClient: {
          RECT client{};
          PicturePoint picture;
          if (r.window && GetClientRect(r.window, &client) &&
              ClientToPicture(static_cast<int>(std::lround(step.x)), static_cast<int>(std::lround(step.y)), client.right,
                              client.bottom, r.layout_width, r.height, &picture)) {
            r.hand_x = picture.x;
            r.hand_y = picture.y;
          }
          break;
        }
        case HandStep::Kind::Down: r.hand_buttons |= 1u << step.n; break;
        case HandStep::Kind::Up: r.hand_buttons &= ~(1u << step.n); break;
        case HandStep::Kind::Wait:
          r.hand_wait = step.n - 1;
          g_hand_wait.store(r.hand_wait);
          break;
        case HandStep::Kind::Wheel: wheel = static_cast<float>(step.n); break;
        case HandStep::Kind::KeyDown:
          if (step.n > 0 && step.n < 256) r.hand_keys[step.n] = true;
          break;
        case HandStep::Kind::KeyUp:
          if (step.n > 0 && step.n < 256) r.hand_keys[step.n] = false;
          break;
        case HandStep::Kind::Text: typed = step.text; break;
      }
      g_hand_steps_done.fetch_add(1, std::memory_order_acq_rel);
    }
  }
  g_pointer_mode.store(static_cast<int>(PointerMode::Cursor));
  g_pointer_x.store(r.hand_x);
  g_pointer_y.store(r.hand_y);
  io.AddMousePosEvent(r.hand_x, r.hand_y);
  for (int b = 0; b < 5; ++b) io.AddMouseButtonEvent(b, (r.hand_buttons & (1u << b)) != 0);
  if (wheel != 0) io.AddMouseWheelEvent(0, wheel);
  io.AddKeyEvent(ImGuiKey_ModCtrl, r.hand_keys[VK_LCONTROL] || r.hand_keys[VK_RCONTROL]);
  io.AddKeyEvent(ImGuiKey_ModShift, r.hand_keys[VK_LSHIFT] || r.hand_keys[VK_RSHIFT]);
  io.AddKeyEvent(ImGuiKey_ModAlt, r.hand_keys[VK_LMENU] || r.hand_keys[VK_RMENU]);
  for (int vk = 1; vk < 256; ++vk) {
    if (r.hand_keys[vk] == r.down[vk]) continue;
    const ImGuiKey key = ui::ImGuiKeyOfVk(vk);
    if (key != ImGuiKey_None) io.AddKeyEvent(key, r.hand_keys[vk]);
    r.down[vk] = r.hand_keys[vk];
  }
  if (!typed.empty()) io.AddInputCharactersUTF8(typed.c_str());
}

// The mouse and the keyboard, read where the frame is drawn: no window procedure of the
// host is touched, and Dear ImGui hears about them on the one thread it lives on. Every frame,
// a take's included: the pointer gate is told what is held in each (PointerAt).
void ReadInput(Renderer& r, ImGuiIO& io, bool taking) {
  if (g_hands_on.load(std::memory_order_acquire) && !taking) {
    if (GetTickCount64() - g_hands_asked.load() > kHandsIdleMs) {
      g_hands_on.store(false, std::memory_order_release);
      log::Line("overlay: the hands were left alone for two minutes: the pointer and the keys are the machine's again");
    } else {
      ReadHands(r, io);
      return;
    }
  }
  if (r.hands_were_on) {
    // The hands let go: nothing they held is held on.
    r.hands_were_on = false;
    LetGo(r, io);
  }
  const fly::State flight = fly::Get();
  ImVec2 at;
  PointerGate::Heard heard;
  const PointerMode mode = PointerAt(r, taking, flight, ButtonsDown(flight), &at, &heard);
  if (taking) {
    // Only the take's timer is drawn. A button held meanwhile (firing in first person) is not the
    // editor's when the take ends, until it is let go.
    LetGo(r, io);
    return;
  }
  g_pointer_mode.store(static_cast<int>(mode));
  if (mode == PointerMode::Cursor) {
    g_pointer_x.store(at.x);
    g_pointer_y.store(at.y);
  }
  if (mode == PointerMode::Away || mode == PointerMode::Flying) {
    // Away from the game, or flying the camera: everything is let go of.
    LetGo(r, io);
    return;
  }
  io.AddMousePosEvent(at.x, at.y);
  for (int b = 0; b < 5; ++b) io.AddMouseButtonEvent(b, (heard.buttons & (1u << b)) != 0);
  const float wheel = fly::TakeWheel();
  if (wheel != 0) io.AddMouseWheelEvent(0, wheel);
  if (!heard.keys) {
    // Behind another window: the pointer is the editor's, the keyboard that window's.
    LetGoOfKeys(r, io);
    return;
  }

  // One reading of the keyboard, so every key's edge is seen against the same moment.
  bool now[256] = {};
  for (int vk = 0; vk < 256; ++vk) {
    if (Watched(vk)) now[vk] = Down(vk);
  }
  const bool ctrl = now[VK_LCONTROL] || now[VK_RCONTROL];
  const bool shift = now[VK_LSHIFT] || now[VK_RSHIFT];
  const bool alt = now[VK_LMENU] || now[VK_RMENU];
  io.AddKeyEvent(ImGuiKey_ModCtrl, ctrl);
  io.AddKeyEvent(ImGuiKey_ModShift, shift);
  io.AddKeyEvent(ImGuiKey_ModAlt, alt);
  // Every key the editor has a name for, a press kept from it aside. A release always goes:
  // Dear ImGui passes over the release of a key it never saw go down.
  const bool text_field = io.WantTextInput;
  for (int vk = 1; vk < 256; ++vk) {
    if (now[vk] == r.down[vk]) continue;
    const ImGuiKey key = ui::ImGuiKeyOfVk(vk);
    if (key == ImGuiKey_None) continue;
    if (now[vk] && KeptFromEditor(vk, ctrl, shift, alt, text_field)) continue;
    io.AddKeyEvent(key, now[vk]);
  }
  // Characters, with a repeat of their own for a key held down. None while Ctrl is held
  // without Alt: those are shortcuts.
  const double seconds = Seconds();
  const bool typing = !ctrl || alt;
  for (int vk = 0; vk < 256; ++vk) {
    if (!now[vk] || !Types(vk)) continue;
    if (!r.down[vk]) {
      if (typing) TypeKey(r, io, vk);
      r.repeat_at[vk] = seconds + 0.45;
    } else if (seconds >= r.repeat_at[vk]) {
      if (typing) TypeKey(r, io, vk);
      r.repeat_at[vk] = seconds + 0.035;
    }
  }
  std::copy(std::begin(now), std::end(now), std::begin(r.down));
}

// One pixel of a copy of the frame as red, green and blue, 0 to 1. False for a format that
// is not read.
bool Pixel(const uint8_t* row, UINT x, DXGI_FORMAT format, double c[3]) {
  switch (format) {
    case DXGI_FORMAT_R10G10B10A2_UNORM: {
      uint32_t v = 0;
      std::memcpy(&v, row + static_cast<size_t>(x) * 4, 4);
      c[0] = (v & 1023) / 1023.0;
      c[1] = ((v >> 10) & 1023) / 1023.0;
      c[2] = ((v >> 20) & 1023) / 1023.0;
      return true;
    }
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
      for (int i = 0; i < 3; ++i) c[i] = row[static_cast<size_t>(x) * 4 + i] / 255.0;
      return true;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
      for (int i = 0; i < 3; ++i) c[i] = row[static_cast<size_t>(x) * 4 + 2 - i] / 255.0;
      return true;
    default:
      return false;
  }
}

// One pixel as 16 bits a channel, from the picture's own values: nothing rounded away.
void Pixel16(const uint8_t* row, UINT x, DXGI_FORMAT format, uint16_t c[3]) {
  switch (format) {
    case DXGI_FORMAT_R10G10B10A2_UNORM: {
      uint32_t v = 0;
      std::memcpy(&v, row + static_cast<size_t>(x) * 4, 4);
      c[0] = Widen10(v & 1023);
      c[1] = Widen10((v >> 10) & 1023);
      c[2] = Widen10((v >> 20) & 1023);
      return;
    }
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
      for (int i = 0; i < 3; ++i) c[i] = Widen8(row[static_cast<size_t>(x) * 4 + 2 - i]);
      return;
    default:   // R8G8B8A8, the only other read (Pixel answered for the format before)
      for (int i = 0; i < 3; ++i) c[i] = Widen8(row[static_cast<size_t>(x) * 4 + i]);
      return;
  }
}

double Luma(const double c[3]) { return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]; }

// Reads a copy of the frame: its mean colour, its detail, and how it changed since the last
// one measured.
bool Average(const uint8_t* data, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint, DXGI_FORMAT format, Stats* out,
             std::vector<uint8_t>* pixels, std::vector<uint16_t>* deep, std::string* error) {
  const UINT width = footprint.Footprint.Width;
  const UINT height = footprint.Footprint.Height;
  double probe[3] = {};
  if (!Pixel(data, 0, format, probe)) {
    *error = "the picture's format " + std::to_string(static_cast<int>(format)) + " is not read";
    return false;
  }
  double sum[3] = {};
  double detail = 0;
  uint64_t count = 0;
  for (UINT y = 0; y < height; y += 2) {
    const uint8_t* row = data + static_cast<size_t>(y) * footprint.Footprint.RowPitch;
    for (UINT x = 0; x + 1 < width; x += 2) {
      double c[3] = {};
      double next[3] = {};
      Pixel(row, x, format, c);
      Pixel(row, x + 1, format, next);
      for (int i = 0; i < 3; ++i) sum[i] += c[i];
      detail += std::fabs(Luma(c) - Luma(next));
      ++count;
    }
  }
  if (!count) {
    *error = "the picture is empty";
    return false;
  }
  const uint32_t grid_width = width / 4;
  const uint32_t grid_height = height / 4;
  std::vector<float> grid(static_cast<size_t>(grid_width) * grid_height);
  for (uint32_t gy = 0; gy < grid_height; ++gy) {
    const uint8_t* row = data + static_cast<size_t>(gy) * 4 * footprint.Footprint.RowPitch;
    for (uint32_t gx = 0; gx < grid_width; ++gx) {
      double c[3] = {};
      Pixel(row, gx * 4, format, c);
      grid[static_cast<size_t>(gy) * grid_width + gx] = static_cast<float>(Luma(c));
    }
  }
  out->change = -1;
  if (!grid.empty() && g_last_width == width && g_last_height == height && g_last_grid.size() == grid.size()) {
    double change = 0;
    for (size_t i = 0; i < grid.size(); ++i) change += std::fabs(grid[i] - g_last_grid[i]);
    out->change = static_cast<float>(change / static_cast<double>(grid.size()));
  }
  g_last_grid = std::move(grid);
  g_last_width = width;
  g_last_height = height;
  out->width = width;
  out->height = height;
  out->format = static_cast<uint32_t>(format);
  for (int i = 0; i < 3; ++i) out->mean[i] = static_cast<float>(sum[i] / static_cast<double>(count));
  out->detail = static_cast<float>(detail / static_cast<double>(count));
  out->samples = count;
  if (pixels) {
    // Every pixel, as the picture's own values: no colour space is converted.
    pixels->resize(static_cast<size_t>(width) * height * 3);
    for (UINT y = 0; y < height; ++y) {
      const uint8_t* row = data + static_cast<size_t>(y) * footprint.Footprint.RowPitch;
      uint8_t* to = pixels->data() + static_cast<size_t>(y) * width * 3;
      for (UINT x = 0; x < width; ++x) {
        double c[3] = {};
        Pixel(row, x, format, c);
        for (int i = 0; i < 3; ++i) {
          const double v = c[i] < 0 ? 0 : (c[i] > 1 ? 1 : c[i]);
          to[static_cast<size_t>(x) * 3 + i] = static_cast<uint8_t>(v * 255.0 + 0.5);
        }
      }
    }
  }
  if (deep) {
    deep->resize(static_cast<size_t>(width) * height * 3);
    for (UINT y = 0; y < height; ++y) {
      const uint8_t* row = data + static_cast<size_t>(y) * footprint.Footprint.RowPitch;
      uint16_t* to = deep->data() + static_cast<size_t>(y) * width * 3;
      for (UINT x = 0; x < width; ++x) Pixel16(row, x, format, to + static_cast<size_t>(x) * 3);
    }
  }
  return true;
}

// Copies the buffer (in COPY_SOURCE) to memory the processor can read, waits for it, and
// measures it. Runs on the presenting thread, once for each measurement asked for.
bool MeasureBuffer(Renderer& r, ID3D12Resource* buffer, FrameSlot& slot, Stats* out, std::vector<uint8_t>* pixels,
                   std::vector<uint16_t>* deep, std::string* error, DepthStats* depth = nullptr) {
  const D3D12_RESOURCE_DESC desc = buffer->GetDesc();
  const auto rest = depth ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_PRESENT;
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
  UINT64 total = 0;
  r.device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_READBACK;
  D3D12_RESOURCE_DESC bytes{};
  bytes.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  bytes.Width = total;
  bytes.Height = 1;
  bytes.DepthOrArraySize = 1;
  bytes.MipLevels = 1;
  bytes.SampleDesc.Count = 1;
  bytes.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  ID3D12Resource* readback = nullptr;
  if (FAILED(r.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bytes, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                               IID_PPV_ARGS(&readback)))) {
    *error = "Direct3D 12 gives no memory to read the picture back into";
    return false;
  }
  bool ok = false;
  if (SUCCEEDED(slot.allocator->Reset()) && SUCCEEDED(r.list->Reset(slot.allocator, nullptr))) {
    Transition(r.list, buffer, rest, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION to{};
    to.pResource = readback;
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = footprint;
    D3D12_TEXTURE_COPY_LOCATION from{};
    from.pResource = buffer;
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.SubresourceIndex = 0;
    r.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    Transition(r.list, buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, rest);
    if (SUCCEEDED(r.list->Close())) {
      ID3D12CommandList* lists[] = {r.list};
      r.queue->ExecuteCommandLists(1, lists);
      ok = Drain(r);
      slot.fence_value = r.fence_value;
    }
  }
  if (!ok) {
    *error = "the picture could not be copied";
  } else {
    void* mapped = nullptr;
    const D3D12_RANGE range{0, static_cast<SIZE_T>(total)};
    if (FAILED(readback->Map(0, &range, &mapped))) {
      *error = "the copy of the picture cannot be read";
      ok = false;
    } else {
      if (depth) {
        const DepthRange range_z{depth->near_plane, depth->far_plane, depth->inverted};
        const size_t count = static_cast<size_t>(depth->width) * depth->height;
        if (pixels) pixels->resize(count * 3);
        depth->min = 1;
        depth->max = 0;
        size_t zeros = 0, ones = 0, valid = 0;
        for (UINT y = 0; y < depth->height; ++y) {
          const auto* row = reinterpret_cast<const float*>(static_cast<const uint8_t*>(mapped) + y * footprint.Footprint.RowPitch);
          for (UINT x = 0; x < depth->width; ++x) {
            const float z = row[x];
            if (!(z >= 0 && z <= 1)) continue;
            ++valid;
            zeros += z == 0;
            ones += z == 1;
            depth->min = std::min(depth->min, z);
            depth->max = std::max(depth->max, z);
            if (x == depth->width / 2 && y == depth->height / 2) {
              depth->centre = z;
              depth->centre_metres = range_z.Metres(z);
            }
            if (pixels) std::fill_n(pixels->data() + (y * depth->width + x) * 3, 3, range_z.Preview(z));
          }
        }
        depth->zero_share = static_cast<float>(zeros) / static_cast<float>(count);
        depth->one_share = static_cast<float>(ones) / static_cast<float>(count);
        ok = valid == count && depth->max > depth->min;
        if (!ok) *error = "Empty or invalid depth frame.";
      } else ok = Average(static_cast<const uint8_t*>(mapped), footprint, desc.Format, out, pixels, deep, error);
      const D3D12_RANGE none{0, 0};
      readback->Unmap(0, &none);
    }
  }
  readback->Release();
  return ok;
}

void FinishMeasure(bool ok, const Stats& stats, std::vector<uint8_t> pixels, const std::string& error,
                   std::vector<uint16_t> deep = {}) {
  std::lock_guard<std::mutex> lock(g_measure_mutex);
  if (g_measure_phase != 1) return;
  g_measure = stats;
  g_measure_pixels = std::move(pixels);
  g_measure_deep_pixels = std::move(deep);
  g_measure_error = error;
  g_measure_phase = ok ? 2 : 3;
  g_measure_wanted.store(false);
  g_measure_done.notify_all();
}

// Measures the buffer as it is now and hands the result to the command waiting for it.
void TakeMeasure(Renderer& r, ID3D12Resource* buffer, FrameSlot& slot) {
  Stats stats;
  std::string error;
  std::vector<uint8_t> pixels;
  std::vector<uint16_t> deep;
  const bool keep = g_measure_keep.load(std::memory_order_acquire);
  const bool want_deep = g_measure_deep.load(std::memory_order_acquire);
  const bool ok = MeasureBuffer(r, buffer, slot, &stats, keep ? &pixels : nullptr, want_deep ? &deep : nullptr, &error);
  FinishMeasure(ok, stats, std::move(pixels), error, std::move(deep));
}

// The editor faulted inside the Dear ImGui frame (director::Frame) and left windows, colours and
// fonts pushed. They are closed and the frame is ended without being drawn, so the next frame
// begins clean. Past kEditorFaultsAllowed something is wrong beyond the editor: the drawing is
// switched off (OnFrame's rule for a fault).
void EditorFaulted(uint32_t fault) {
  ImGui::ErrorCheckEndFrameRecover(nullptr);
  GImGui->FontStack.resize(0);   // not among what the recovery pops; NewFrame sets the font again
  ImGui::EndFrame();
  g_editor_fault.store(fault);
  const uint32_t count = g_editor_faults.fetch_add(1) + 1;
  if (count < kEditorFaultsAllowed) return;
  g_broken.store(true, std::memory_order_release);
  char text[112];
  sprintf_s(text, "the editor faulted %u times (last 0x%08X) and has been switched off", count, fault);
  SetProblem(text);
}

bool DrawFrame(IDXGISwapChain* swap) {
  // Pair the view with this back buffer before fence waits, readback and editor work.
  director::FrameArgs args;
  bool retain_picture = false;
  director::ScrubCaptureRequest scrub_req;
  args.retain_picture = &retain_picture;
  args.scrub_capture = &scrub_req;
  Renderer& r = g_renderer;
  IDXGISwapChain3* swap3 = nullptr;
  if (FAILED(swap->QueryInterface(IID_PPV_ARGS(&swap3)))) return false;
  const UINT index = swap3->GetCurrentBackBufferIndex();
  swap3->Release();
  if (index >= r.buffers) return false;
  FrameSlot& slot = r.slots[index];
  if (!WaitForFence(r, slot.fence_value, 500)) return false;
  HarvestScrubCapture(r, slot);
  ID3D12Resource* buffer = nullptr;
  if (FAILED(swap->GetBuffer(index, IID_PPV_ARGS(&buffer)))) return false;

  // The grade first of all (core/grade.h): whatever looks at the game's frame after this sees it graded.
  if (g_grade_active.load(std::memory_order_acquire) ||
      (scene_depth::requested.load() && scene_depth::Available())) {
    Grade grade;
    std::vector<SmokeSprite> smoke;
    Trails trails;
    int phone_seconds;
    double export_time;
    uint64_t light_key;
    bool portrait;
    {
      std::lock_guard<std::mutex> lock(g_grade_mutex);
      grade = g_grade;
      g_smoke.Seen(PresentCount(), fly::SeenLag(), &trails);
      phone_seconds = g_phone_seconds;
      export_time = g_export_time;
      light_key = g_light_key;
      portrait = g_portrait;
    }
    // Match the trail, the car mask and the camera to the same presented
    // picture. The script thread is several frames ahead of that picture.
    if (trails) {
      const auto shown = fly::Seen();
      CameraView view;
      std::copy_n(shown.position, 3, view.position);
      view.yaw = shown.yaw;
      view.pitch = shown.pitch;
      view.roll = shown.roll;
      view.fov = shown.fov;
      if (shown.flying) {
        for (const auto& t : *trails) ProjectTireSmoke(view, t.pose, t.size, t.clouds, &smoke);
      }
    }
    if (GradeFrame(r, buffer, slot, index, grade, smoke, phone_seconds, portrait, export_time, light_key)) {
      g_graded.fetch_add(1, std::memory_order_relaxed);
      GradeProblem("");
    }
  }

  // A measurement goes first: it reads the game's frame alone. One asked for with the editor
  // in it waits until the editor has been drawn (when the editor is up at all).
  const bool measure = g_measure_wanted.load(std::memory_order_acquire);
  const bool after_editor =
      measure && g_measure_editor.load(std::memory_order_acquire) && g_visible.load(std::memory_order_acquire);
  if (measure && g_measure_depth.load()) {
    std::lock_guard<std::mutex> depth_lock(scene_depth::mutex);
    if (scene_depth::recorded != scene_depth::consumed &&
        scene_depth::last_copy.load() >= scene_depth::measure_after.load()) {
      scene_depth::consumed = scene_depth::recorded;
      Stats stats;
      std::vector<uint8_t> pixels;
      std::string error;
      g_depth_stats = scene_depth::snapshot;
      const bool ok = MeasureBuffer(r, scene_depth::texture, slot, &stats, g_measure_keep.load() ? &pixels : nullptr,
                                    nullptr, &error, &g_depth_stats);
      FinishMeasure(ok, stats, std::move(pixels), error);
    }
  } else if (measure && !after_editor) TakeMeasure(r, buffer, slot);
  if (!g_visible.load(std::memory_order_acquire)) {
    buffer->Release();
    return true;
  }

  LARGE_INTEGER now{};
  LARGE_INTEGER frequency{};
  QueryPerformanceCounter(&now);
  QueryPerformanceFrequency(&frequency);
  const float dt = static_cast<float>(now.QuadPart - r.last_time.QuadPart) / static_cast<float>(frequency.QuadPart);
  r.last_time = now;
  const int64_t scaling = Now();
  if (FollowScale(r)) Took(Cost::Scale, scaling);
  // Record mode: nothing of the editor is drawn, only the take's timer; or, with the director shown, the
  // whole editor with the game in its picture, which listens to nothing until the take ends.
  const bool taking = g_recording.load(std::memory_order_acquire);
  const bool shown = taking && g_recording_shown.load(std::memory_order_acquire);
  const bool picture = (!taking || shown) && EnsurePicture(r, buffer);
  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = ImVec2(static_cast<float>(r.layout_width), static_cast<float>(r.height));
  io.DeltaTime = dt > 0.0001f ? (dt < 1.0f ? dt : 1.0f) : 0.0001f;
  // Fall back to the software pointer if the OS cannot show the requested shape.
  io.MouseDrawCursor = !taking && (g_hands_on.load() || !native_cursor::Showing());
  ImGui::GetStyle().MouseCursorScale = 1.0f;
  ReadInput(r, io, taking);
  ImGui_ImplDX12_NewFrame();
  ImGui::NewFrame();
  args.width = io.DisplaySize.x;
  args.height = static_cast<float>(r.height);
  args.scale = r.scale;
  args.dt = io.DeltaTime;
  args.picture = picture ? PictureId(r) : nullptr;
  r.path_frames.pending = -1;
  if (picture && !taking) {
    args.path_sheet = PathSheet(r);
    if (args.path_sheet) args.path_frames = &r.path_frames;
  }
  args.recording = taking;
  if (taking) {
    args.recording_seconds = record::Get().elapsed;
    args.recording_stop = StopKey();
  }
  args.picture_aspect = r.height ? static_cast<float>(r.width) / static_cast<float>(r.height) : 16.0f / 9.0f;
  args.portraits = r.portraits ? PortraitsId(r) : nullptr;
  args.vehicle_previews = r.vehicle_previews ? VehiclePreviewsId(r) : nullptr;
  args.ram_preview = r.texture_heap ? RamPreviewId(r) : nullptr;
  if (taking && !shown) {
    // The take's timer and the key that ends it, over the game's frame.
    ui::DrawRecordBadge(r.fonts, args.width, args.height, r.scale, args.recording_seconds, args.recording_stop);
  } else if (const uint32_t fault = director::Frame(r.fonts, args)) {
    // Nothing of this frame is drawn; the game's frame goes out as it is, and is let go.
    EditorFaulted(fault);
    if (after_editor) FinishMeasure(false, Stats{}, {}, "the editor faulted in that frame");
    buffer->Release();
    return false;
  }
  if (!taking) {
    const auto mode = static_cast<PointerMode>(g_pointer_mode.load());
    native_cursor::Want(mode == PointerMode::Flying ? ImGuiMouseCursor_None :
                        mode == PointerMode::Away ? ImGuiMouseCursor_Arrow : ImGui::GetMouseCursor());
  }
  if (r.path_frames.pending >= 0 && args.picture && args.path_sheet) {
    auto* list = ImGui::GetForegroundDrawList();
    list->AddCallback(BeginTile, &r);
    list->PushClipRect(ImVec2(0,0), ImVec2(PathPreview::width * PathPreview::columns,
                                           PathPreview::height * PathPreview::rows), false);
    list->AddImage(args.picture, ImVec2(0,0), ImVec2(args.width, args.height));
    list->PopClipRect();
    list->AddCallback(EndTile, &r);
    list->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
  }
  bool capture_armed = false;
  ScrubCaptureMeta capture_meta{};
  r.scrub_active_slot = nullptr;
  if (!taking && scrub_req.want && picture && !retain_picture && args.picture &&
      EnsureScrubCapture(r, scrub_req.width, scrub_req.height, r.picture_format)) {
    r.scrub_active_slot = &slot;
    capture_armed = true;
    capture_meta.doc_serial = scrub_req.doc_serial;
    capture_meta.doc_revision = scrub_req.doc_revision;
    capture_meta.camera_id = scrub_req.camera_id;
    capture_meta.frame = scrub_req.frame;
    capture_meta.width = r.scrub_w;
    capture_meta.height = r.scrub_h;
    capture_meta.dxgi_format = static_cast<uint32_t>(r.scrub_format);
    capture_meta.pass_id = scrub_req.pass_id;
    capture_meta.sweep_from = scrub_req.sweep_from;
    auto* fg = ImGui::GetForegroundDrawList();
    fg->AddCallback(BeginScrubRt, &r);
    fg->PushClipRect(ImVec2(0, 0), ImVec2(static_cast<float>(r.scrub_w), static_cast<float>(r.scrub_h)), false);
    fg->AddImage(args.picture, ImVec2(0, 0), ImVec2(args.width, args.height));
    fg->PopClipRect();
    fg->AddCallback(EndScrubRt, &r);
    fg->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
  }
  const int64_t rendering = Now();
  ImGui::Render();
  // Vodka scales the fixed buffer to the window. Undo its horizontal stretch
  // for UI geometry and scissors. Texture UVs and offscreen targets stay native.
  if (r.layout_width != r.width) {
    ImDrawData* data = ImGui::GetDrawData();
    const float x = static_cast<float>(r.width) / r.layout_width;
    data->DisplaySize.x = static_cast<float>(r.width);
    for (int i = 0; i < data->CmdListsCount; ++i) {
      ImDrawList& list = *data->CmdLists[i];
      for (auto& vertex : list.VtxBuffer) vertex.pos.x *= x;
      bool offscreen = false;
      for (auto& cmd : list.CmdBuffer) {
        if (cmd.UserCallback == BeginTile || cmd.UserCallback == BeginScrubRt) offscreen = true;
        if (cmd.UserCallback == EndTile || cmd.UserCallback == EndScrubRt) offscreen = false;
        if (!offscreen) {
          cmd.ClipRect.x *= x;
          cmd.ClipRect.z *= x;
        }
      }
    }
  }
  double render_ms = Milliseconds(rendering, Now());

  bool drawn = false;
  bool portrait = false;
  bool vehicle_preview = false;
  if (SUCCEEDED(slot.allocator->Reset()) && SUCCEEDED(r.list->Reset(slot.allocator, nullptr))) {
    D3D12_CPU_DESCRIPTOR_HANDLE target = r.target_heap->GetCPUDescriptorHandleForHeapStart();
    target.ptr += static_cast<SIZE_T>(index) * r.target_size;
    r.back_target = target;
    r.device->CreateRenderTargetView(buffer, nullptr, target);
    // A soldier's portrait or vehicle preview new to its sheet goes in first, one each per frame.
    portrait = UploadPortrait(r);
    vehicle_preview = UploadVehiclePreview(r);
    UploadRamPreview(r, slot);
    // A frame that is being presented is in the PRESENT state, and has to be again after.
    // The game's picture is copied out first, for the editor's monitor.
    if (picture && (!retain_picture || !r.picture_ready)) {
      Transition(r.list, buffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
      r.list->CopyResource(r.picture, buffer);
      r.picture_ready = true;
      Transition(r.list, r.picture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
      Transition(r.list, buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    } else {
      if (picture) Transition(r.list, r.picture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
      Transition(r.list, buffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    r.list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    r.list->SetDescriptorHeaps(1, &r.texture_heap);
    const int64_t recording = Now();
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), r.list);
    r.scrub_active_slot = nullptr;
    render_ms += Milliseconds(recording, Now());
    Transition(r.list, buffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    if (picture) Transition(r.list, r.picture, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    if (SUCCEEDED(r.list->Close())) {
      ID3D12CommandList* lists[] = {r.list};
      r.queue->ExecuteCommandLists(1, lists);
      ++r.fence_value;
      r.queue->Signal(r.fence, r.fence_value);
      slot.fence_value = r.fence_value;
      drawn = true;
      if (capture_armed) {
        slot.scrub_meta = capture_meta;
        slot.scrub_pending = true;
      }
    }
  }
  if (portrait || vehicle_preview) {
    // The upload buffer is reused for the next cell: the copy has to finish first.
    if (!drawn || !WaitForFence(r, r.fence_value, 2000)) {
      if (portrait) ForgetPortraitUploads();
      if (vehicle_preview) ForgetVehiclePreviewUploads();
    }
  }
  AddTime(Cost::Render, render_ms);
  if (after_editor) {
    // The editor's drawing has to be done before its frame is copied out.
    if (drawn && Drain(r)) {
      TakeMeasure(r, buffer, slot);
    } else {
      FinishMeasure(false, Stats{}, {}, "the editor was not drawn into that frame");
    }
  }
  buffer->Release();
  return drawn;
}

void FrameBody(IDXGISwapChain* swap) {
  DXGI_SWAP_CHAIN_DESC desc{};
  if (FAILED(swap->GetDesc(&desc))) return;
  Renderer& r = g_renderer;
  const uintptr_t id = reinterpret_cast<uintptr_t>(swap);
  const ULONGLONG now = GetTickCount64();
  if (r.swap_chain && r.swap_chain != id) {
    // A second swap chain of the host's. It becomes the one drawn on only when the first
    // has stopped presenting (the host made its picture anew).
    if (now - r.last_present < 2000) return;
    ReleaseRenderer();
  }
  if (r.swap_chain && (r.format != desc.BufferDesc.Format || r.buffers != desc.BufferCount)) ReleaseRenderer();
  if (!r.swap_chain) {
    if (now < g_retry_at) return;
    std::string problem;
    if (!Bind(swap, desc, &problem)) {
      ReleaseRenderer();
      g_retry_at = now + 2000;
      SetProblem(problem);
      g_skipped.fetch_add(1);
      return;
    }
    SetProblem("");
  }
  r.last_present = now;
  r.width = desc.BufferDesc.Width;
  r.height = desc.BufferDesc.Height;
  g_width.store(r.width);
  g_height.store(r.height);
  const bool visible = g_visible.load(std::memory_order_acquire);
  if (DrawFrame(swap)) {
    if (visible) g_frames.fetch_add(1);
  } else {
    g_skipped.fetch_add(1);
  }
}

// On its own, so the structured exception handling has no C++ objects to unwind around it.
bool GuardedFrame(IDXGISwapChain* swap, DWORD* fault) {
  __try {
    FrameBody(swap);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    *fault = GetExceptionCode();
    return false;
  }
}

void OnFrame(IDXGISwapChain* swap) {
  g_presents.fetch_add(1, std::memory_order_relaxed);
  g_thread.store(GetCurrentThreadId(), std::memory_order_relaxed);
  // Hidden, a frame costs the two lines above, unless the picture is to be measured.
  if ((!g_visible.load(std::memory_order_acquire) && !g_measure_wanted.load(std::memory_order_acquire)) ||
      g_closing.load(std::memory_order_acquire) || g_broken.load(std::memory_order_acquire)) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_draw);
  if (g_closing.load(std::memory_order_acquire) || g_broken.load(std::memory_order_acquire)) return;
  DWORD fault = 0;
  if (!GuardedFrame(swap, &fault)) {
    // Whatever state that left behind is not touched again: no more frames, and nothing of
    // it is taken apart on the way out.
    g_broken.store(true, std::memory_order_release);
    char text[96];
    sprintf_s(text, "drawing faulted (0x%08lX) and has been switched off", fault);
    SetProblem(text);
  }
}

// --- the detours ----------------------------------------------------------------------------

struct Inside {
  Inside() { g_inside.fetch_add(1, std::memory_order_acq_rel); }
  ~Inside() { g_inside.fetch_sub(1, std::memory_order_acq_rel); }
};

// True for the outermost present call on this thread: one present call may be made of
// another, and a frame is drawn on once.
bool EnterThread() {
  if (g_tls == TLS_OUT_OF_INDEXES || TlsGetValue(g_tls)) return false;
  TlsSetValue(g_tls, reinterpret_cast<LPVOID>(1));
  return true;
}

void LeaveThread() { TlsSetValue(g_tls, nullptr); }

// A call that arrives while the detour is being taken out: the call's own first bytes are
// back in a moment, and it goes in through them.
void WaitForOwnBytes() {
  for (int i = 0; i < 2000 && !g_gone.load(std::memory_order_acquire); ++i) Sleep(1);
}

HRESULT STDMETHODCALLTYPE OnPresent(IDXGISwapChain* swap, UINT sync, UINT flags) {
  Inside inside;
  const auto admitted = g_present_hook.Rundown().TryEnter();
  if (!admitted) {
    WaitForOwnBytes();
    return reinterpret_cast<PresentFn>(g_present_target)(swap, sync, flags);
  }
  const bool outer = EnterThread();
  if (outer && !(flags & DXGI_PRESENT_TEST)) OnFrame(swap);
  const HRESULT result = g_present_hook.Original<PresentFn>()(swap, sync, flags);
  if (outer) LeaveThread();
  return result;
}

HRESULT STDMETHODCALLTYPE OnPresent1(IDXGISwapChain1* swap, UINT sync, UINT flags,
                                     const DXGI_PRESENT_PARAMETERS* parameters) {
  Inside inside;
  const auto admitted = g_present1_hook.Rundown().TryEnter();
  if (!admitted) {
    WaitForOwnBytes();
    return reinterpret_cast<Present1Fn>(g_present1_target)(swap, sync, flags, parameters);
  }
  const bool outer = EnterThread();
  if (outer && !(flags & DXGI_PRESENT_TEST)) OnFrame(swap);
  const HRESULT result = g_present1_hook.Original<Present1Fn>()(swap, sync, flags, parameters);
  if (outer) LeaveThread();
  return result;
}

bool InstallOne(kinhook::hooks::InlineHook* hook, const char* name, uintptr_t target, void* detour, std::string* error) {
  kinhook::hooks::InlineHookConfig config;
  config.name = name;
  config.target = target;
  config.detour = reinterpret_cast<uintptr_t>(detour);
  // Recorders and overlays patch this call too. Ours goes in front of theirs and calls on.
  config.foreign_policy = kinhook::ForeignHookPolicy::ChainOver;
  const kinhook::Status status = hook->Install(config);
  if (!status) {
    *error = std::string("cannot route ") + name + " through the plugin: " + StatusText(status);
    return false;
  }
  log::Line("interface: %s at 0x%llX goes through the plugin", name, static_cast<unsigned long long>(target));
  return true;
}

// True when the hook is out and the call starts with its own bytes again.
bool RemoveOne(kinhook::hooks::InlineHook* hook, const char* name) {
  if (!hook->installed()) return true;
  // Someone who patched the call after us calls on into our detour. Taking ours out would
  // take theirs out with it, so it stays, and with it the plugin.
  const kinhook::Status intact = hook->VerifyIntegrity();
  if (!intact) {
    log::Line("interface: %s was patched again by someone else (%s): leaving the detour in", name,
              StatusText(intact).c_str());
    return false;
  }
  const kinhook::Status status = hook->Remove(kDrainMs);
  if (status) return true;
  log::Line("interface: %s could not be given back cleanly: %s", name, StatusText(status).c_str());
  if (hook->installed()) hook->Rundown().Reset();   // still in: calls go through it as before
  return false;
}

namespace scene_depth {

void STDMETHODCALLTYPE OnBarriers(ID3D12GraphicsCommandList7* list, UINT count, const D3D12_BARRIER_GROUP* barriers) {
  Inside inside;
  const auto admitted = barriers_hook.Rundown().TryEnter();
  if (!admitted) {
    WaitForOwnBytes();
    return barriers_fn(list, count, barriers);
  }
  const auto call = barriers_hook.Original<BarriersFn>();
  call(list, count, barriers);
  if (!Wanted() || !barriers) return;
  for (UINT i = 0; i < count; ++i) {
    const auto& group = barriers[i];
    if (group.Type != D3D12_BARRIER_TYPE_TEXTURE) continue;
    for (UINT j = 0; j < group.NumBarriers; ++j) {
      const auto& b = group.pTextureBarriers[j];
      if (b.LayoutBefore != D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE ||
          b.LayoutAfter != D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ ||
          b.SyncAfter == D3D12_BARRIER_SYNC_SPLIT || b.Subresources.FirstPlane ||
          b.Flags || !b.pResource || list->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) continue;
      const auto d = b.pResource->GetDesc();
      if (d.Format != DXGI_FORMAT_R32G8X24_TYPELESS || d.MipLevels != 1 || d.DepthOrArraySize != 1 ||
          d.SampleDesc.Count != 1 || d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
          d.Width < 800 || d.Width > 4096 || d.Height < 450 || d.Height > 2160 ||
          d.Width * 9 != d.Height * 16 || d.Width > g_width.load() || d.Height > g_height.load()) continue;
      Capture(list, b, d, call);
      return;
    }
  }
}

bool Start(std::string* error) {
  if (enabled.load()) return true;
  if (!barriers_fn) { *error = "Enhanced barriers are unavailable."; return false; }
  if (!InstallOne(&barriers_hook, "ID3D12GraphicsCommandList7::Barrier",
                  reinterpret_cast<uintptr_t>(barriers_fn), &OnBarriers, error)) return false;
  enabled.store(true);
  return true;
}
}  // namespace scene_depth

bool InstallHooks(std::string* error) {
  PresentCalls calls;
  if (!FindPresentCalls(&calls, error)) return false;
  if (g_tls == TLS_OUT_OF_INDEXES) g_tls = TlsAlloc();
  if (g_tls == TLS_OUT_OF_INDEXES) {
    *error = "Windows gives no thread-local slot";
    return false;
  }
  g_present_target = calls.present;
  g_present1_target = calls.present1;
  g_queue_table = calls.queue_table;
  scene_depth::barriers_fn = reinterpret_cast<scene_depth::BarriersFn>(calls.barrier);
  if (calls.wrapped) log::Line("interface: the host presents through Streamline; drawing on the real swap chain behind it");
  g_gone.store(false);
  if (!InstallOne(&g_present_hook, "IDXGISwapChain::Present", calls.present, &OnPresent, error)) return false;
  if (calls.present1 != calls.present &&
      !InstallOne(&g_present1_hook, "IDXGISwapChain1::Present1", calls.present1, &OnPresent1, error)) {
    RemoveOne(&g_present_hook, "IDXGISwapChain::Present");
    g_gone.store(true);
    return false;
  }
  g_hooked.store(true);
  return true;
}

}  // namespace

bool Show(bool visible, std::string* error) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (visible && !g_hooked.load()) {
    if (g_closing.load()) {
      *error = "the interface is being taken out";
      return false;
    }
    if (!InstallHooks(error)) return false;
  }
  if (visible && !scene_depth::enabled.load()) {
    std::string problem;
    if (!scene_depth::Start(&problem)) log::Line("depth: %s", problem.c_str());
  }
  if (visible != g_visible.load()) log::Line(visible ? "interface: shown" : "interface: hidden");
  if (visible && !g_visible.load()) g_showings.fetch_add(1, std::memory_order_acq_rel);
  if (!visible) g_pointer_mode.store(static_cast<int>(PointerMode::Away));
  g_visible.store(visible, std::memory_order_release);
  return true;
}

void SetRecording(bool on, bool editor_shown) {
  g_recording_shown.store(on && editor_shown, std::memory_order_release);
  if (on != g_recording.exchange(on)) {
    log::Line(on ? (editor_shown ? "interface: recording a take, the editor shown" : "interface: recording a take")
                 : "interface: the take is over");
  }
  if (on) g_pointer_mode.store(static_cast<int>(PointerMode::Away));
  if (on) {
    // The hands' steps still waiting were for the editor, which is not drawn during a take: they are let
    // go, so that the command that asked for them ends (2026-12-15: a click on Record followed by a wait
    // kept `ui do` until its caller gave up, a minute into the take).
    std::lock_guard<std::mutex> lock(g_hands_mutex);
    g_hand_steps.clear();
    g_hand_wait.store(0);
  }
}

namespace {

bool MeasureNext(Stats* out, std::string* error, std::vector<uint8_t>* pixels, bool with_editor, bool depth,
                 std::vector<uint16_t>* deep = nullptr, DepthStats* result = nullptr) {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_hooked.load()) {
      std::string install_error;
      if (g_closing.load() || !InstallHooks(&install_error)) {
        *error = install_error.empty() ? "the interface is being taken out" : install_error;
        return false;
      }
    }
    if (depth && !scene_depth::Start(error)) return false;
  }
  std::unique_lock<std::mutex> lock(g_measure_mutex);
  // One frame is read at a time: a still, a video's frame, the notices' watch and `frame save` wait for
  // their turn (each reads within one frame) instead of failing on one another.
  if (!g_measure_done.wait_for(lock, std::chrono::milliseconds(3000), [] { return g_measure_phase == 0; })) {
    *error = "a measurement is under way";
    return false;
  }
  g_measure_phase = 1;
  g_measure_pixels.clear();
  g_measure_deep_pixels.clear();
  g_measure_keep.store(pixels != nullptr, std::memory_order_release);
  g_measure_deep.store(deep != nullptr, std::memory_order_release);
  g_measure_editor.store(with_editor, std::memory_order_release);
  // During a seek an older command list can still be queued for presentation.
  if (depth) scene_depth::measure_after.store(PresentCount() + 1);
  g_measure_depth.store(depth, std::memory_order_release);
  g_measure_wanted.store(true, std::memory_order_release);
  const bool answered = g_measure_done.wait_for(lock, std::chrono::milliseconds(3000), [] { return g_measure_phase != 1; });
  const int phase = g_measure_phase;
  g_measure_phase = 0;
  g_measure_wanted.store(false);
  bool ok = false;
  if (!answered) {
    *error = "no frame was presented within 3 s";
  } else if (phase != 2) {
    *error = g_measure_error;
  } else {
    *out = g_measure;
    if (result) *result = g_depth_stats;
    if (pixels) *pixels = std::move(g_measure_pixels);
    if (deep) *deep = std::move(g_measure_deep_pixels);
    ok = true;
  }
  g_measure_pixels.clear();
  g_measure_deep_pixels.clear();
  // The next reader waiting for its turn takes it once this lock is let go.
  g_measure_done.notify_all();
  return ok;
}

}  // namespace

bool Measure(Stats* out, std::string* error, std::vector<uint8_t>* pixels, bool with_editor) {
  return MeasureNext(out, error, pixels, with_editor, false);
}

bool MeasureDeep(Stats* out, std::string* error, std::vector<uint16_t>* rgb16) {
  return MeasureNext(out, error, nullptr, false, false, rgb16);
}

bool MeasureDepth(DepthStats* out, std::string* error, std::vector<uint8_t>* pixels) {
  Stats ignored;
  if (MeasureNext(&ignored, error, pixels, false, true, nullptr, out)) return true;
  if (*error == "no frame was presented within 3 s") {
    std::lock_guard<std::mutex> lock(scene_depth::mutex);
    *error = scene_depth::reason;
  }
  return false;
}

int64_t Now() {
  LARGE_INTEGER now{};
  QueryPerformanceCounter(&now);
  return now.QuadPart;
}

void Took(Cost cost, int64_t since) { AddTime(cost, Milliseconds(since, Now())); }

void TickSkipped() { g_ticks_skipped.fetch_add(1, std::memory_order_relaxed); }

bool SetPortrait(int cell, const std::vector<uint8_t>& rgba) {
  if (cell < 0 || cell >= kPortraitCells || rgba.size() != static_cast<size_t>(kPortraitWidth) * kPortraitHeight * 4) {
    return false;
  }
  std::lock_guard<std::mutex> lock(g_portrait_mutex);
  g_portrait_pixels[cell] = rgba;
  if (!g_portrait_waiting[cell]) {
    g_portrait_waiting[cell] = true;
    g_portraits_waiting.fetch_add(1);
  }
  return true;
}

bool PortraitReady(int cell) {
  if (cell < 0 || cell >= kPortraitCells) return false;
  std::lock_guard<std::mutex> lock(g_portrait_mutex);
  return !g_portrait_pixels[cell].empty() && !g_portrait_waiting[cell];
}

bool PackedPortraits(const uint8_t** data, size_t* size) {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&PackedPortraits), &own)) {
    return false;
  }
  const HRSRC found = FindResourceW(own, kPortraitPackResource, MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(own, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  if (!bytes) return false;
  *data = static_cast<const uint8_t*>(bytes);
  *size = SizeofResource(own, found);
  return true;
}

bool SetVehiclePreview(int cell, const std::vector<uint8_t>& rgba) {
  if (cell < 0 || cell >= kVehiclePreviewCells ||
      rgba.size() != static_cast<size_t>(kVehiclePreviewWidth) * kVehiclePreviewHeight * 4) {
    return false;
  }
  std::lock_guard<std::mutex> lock(g_vehicle_preview_mutex);
  g_vehicle_preview_pixels[cell] = rgba;
  if (!g_vehicle_preview_waiting[cell]) {
    g_vehicle_preview_waiting[cell] = true;
    g_vehicle_previews_waiting.fetch_add(1);
  }
  return true;
}

bool VehiclePreviewReady(int cell) {
  if (cell < 0 || cell >= kVehiclePreviewCells) return false;
  std::lock_guard<std::mutex> lock(g_vehicle_preview_mutex);
  return !g_vehicle_preview_pixels[cell].empty() && !g_vehicle_preview_waiting[cell];
}

bool PackedVehiclePreviews(const uint8_t** data, size_t* size) {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&PackedVehiclePreviews), &own)) {
    return false;
  }
  const HRSRC found = FindResourceW(own, kVehiclePreviewPackResource, MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(own, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  if (!bytes) return false;
  *data = static_cast<const uint8_t*>(bytes);
  *size = SizeofResource(own, found);
  return true;
}

void SetScrubCaptureCallback(ScrubCaptureCallback cb) {
  g_scrub_capture_cb.store(cb, std::memory_order_release);
}

void SetRamPreviewFrame(std::shared_ptr<const std::vector<uint8_t>> bc1, uint32_t width, uint32_t height,
                        uint64_t tag) {
  std::lock_guard<std::mutex> lock(g_ram_preview_mutex);
  g_ram_preview_pending = PendingRamPreview{std::move(bc1), width, height, tag};
}

void ClearRamPreviewFrame() {
  std::lock_guard<std::mutex> lock(g_ram_preview_mutex);
  g_ram_preview_pending = PendingRamPreview{};
}

void Portraits(size_t* kept, size_t* uploaded) {
  std::lock_guard<std::mutex> lock(g_portrait_mutex);
  *kept = 0;
  *uploaded = 0;
  for (int i = 0; i < kPortraitCells; ++i) {
    if (g_portrait_pixels[i].empty()) continue;
    ++*kept;
    if (!g_portrait_waiting[i]) ++*uploaded;
  }
}

uint64_t PresentCount() { return g_presents.load(std::memory_order_relaxed); }

uintptr_t OutputWindow() { return g_output_window.load(std::memory_order_acquire); }

bool DepthLensReady() {
  const auto last = scene_depth::rendered.load();
  return last && scene_depth::requested.load() && GetTickCount64() - last < 250;
}

bool DepthLens(const EditorLens& lens) {
  using namespace scene_depth;
  if (!(lens.seen.most > 0 && enabled.load() && g_visible.load())) {
    requested.store(false);
    rendered.store(0);
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(scene_depth::mutex);
    scene_depth::lens = lens;
  }
  requested.store(true);
  return lens.blurs && DepthLensReady();
}

void SetGrade(const Grade& grade, std::vector<DriftTrail> smoke, int phone_seconds, bool portrait, double export_time, uint64_t light_key) {
  std::lock_guard<std::mutex> lock(g_grade_mutex);
  g_grade = grade;
  const uint64_t present = PresentCount();
  Trails trails;
  if (!smoke.empty()) {
    trails = std::make_shared<const std::vector<DriftTrail>>(std::move(smoke));
    g_last_smoke = present;
  }
  g_smoke.Push(present, trails);
  g_phone_seconds = phone_seconds;
  g_export_time = export_time;
  g_light_key = light_key;
  g_portrait = portrait;
  const bool visible = trails || (g_last_smoke && present <= g_last_smoke + fly::SeenLag());
  g_grade_active.store(light_key || GradeActive(grade) || visible || phone_seconds >= 0 || portrait, std::memory_order_release);
}

GradeNow GetGrade() {
  GradeNow now;
  std::lock_guard<std::mutex> lock(g_grade_mutex);
  now.grade = g_grade;
  now.active = g_grade_active.load(std::memory_order_acquire);
  now.frames = g_graded.load(std::memory_order_relaxed);
  now.problem = g_grade_problem;
  return now;
}

State Get() {
  State state;
  state.hooked = g_hooked.load();
  state.swap_chain = g_bound.load();
  state.bound = state.swap_chain != 0;
  state.queue = g_queue.load();
  state.visible = g_visible.load();
  state.recording = g_recording.load();
  state.recording_shown = state.recording && g_recording_shown.load();
  state.presents = PresentCount();
  state.frames = g_frames.load();
  state.skipped = g_skipped.load();
  state.editor_faults = g_editor_faults.load();
  state.editor_fault = g_editor_fault.load();
  state.width = g_width.load();
  state.height = g_height.load();
  state.buffers = g_buffers.load();
  state.format = g_format.load();
  state.thread = g_thread.load();
  state.dpi = g_dpi.load();
  state.ui_scale = g_ui_scale.load();
  {
    // Not held while the director's lock is taken below: the director notes its times under it.
    std::lock_guard<std::mutex> lock(g_cost_mutex);
    const int64_t now = Now();
    state.frame = TimingOf(g_costs[static_cast<size_t>(Cost::Frame)], now);
    state.reads = TimingOf(g_costs[static_cast<size_t>(Cost::Reads)], now);
    state.render = TimingOf(g_costs[static_cast<size_t>(Cost::Render)], now);
    state.tick_wait = TimingOf(g_costs[static_cast<size_t>(Cost::TickWait)], now);
    state.scale = TimingOf(g_costs[static_cast<size_t>(Cost::Scale)], now);
  }
  state.ticks_skipped = g_ticks_skipped.load();
  director::Monitor(&state.monitor[0], &state.monitor[1], &state.monitor[2], &state.monitor[3]);
  const int mode = g_pointer_mode.load();
  state.pointer = mode >= 0 && mode < static_cast<int>(std::size(kPointerNames)) ? kPointerNames[mode] : "away";
  state.pointer_at[0] = g_pointer_x.load();
  state.pointer_at[1] = g_pointer_y.load();
  std::lock_guard<std::mutex> lock(g_text);
  state.problem = g_problem;
  return state;
}

bool HandsDo(const std::string& script, std::string* error) {
  std::vector<HandStep> steps;
  if (!ParseHands(script, &steps, error)) return false;
  std::lock_guard<std::mutex> lock(g_hands_mutex);
  if (g_hand_steps.size() + steps.size() > 4096) {
    *error = "too many steps are waiting";
    return false;
  }
  for (HandStep& step : steps) g_hand_steps.push_back(std::move(step));
  g_hands_asked.store(GetTickCount64());
  g_hands_on.store(true, std::memory_order_release);
  return true;
}

void HandsOff() {
  std::lock_guard<std::mutex> lock(g_hands_mutex);
  g_hand_steps.clear();
  g_hand_wait.store(0);
  g_hands_on.store(false, std::memory_order_release);
}

HandsNow Hands() {
  HandsNow now;
  now.on = g_hands_on.load(std::memory_order_acquire);
  now.done = g_hand_steps_done.load(std::memory_order_acquire);
  std::lock_guard<std::mutex> lock(g_hands_mutex);
  now.waiting = g_hand_steps.size() + (g_hand_wait.load() > 0 ? 1 : 0);
  return now;
}

bool Shutdown() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_visible.store(false, std::memory_order_release);
  g_closing.store(true, std::memory_order_release);
  bool clean = true;
  if (g_hooked.load()) {
    scene_depth::enabled.store(false);
    const bool barriers = RemoveOne(&scene_depth::barriers_hook, "ID3D12GraphicsCommandList7::Barrier");
    const bool first = RemoveOne(&g_present_hook, "IDXGISwapChain::Present");
    const bool second = RemoveOne(&g_present1_hook, "IDXGISwapChain1::Present1");
    clean = first && second && barriers;
    g_gone.store(true, std::memory_order_release);
    if (clean) g_hooked.store(false);
  }
  if (clean) {
    // A call that was already inside a detour finishes its frame and leaves.
    const ULONGLONG deadline = GetTickCount64() + kDrainMs;
    while (g_inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
    clean = g_inside.load(std::memory_order_acquire) == 0;
    if (clean) Sleep(kGraceMs);
    else log::Line("interface: a present call is still inside the plugin");
  }
  {
    std::lock_guard<std::mutex> draw(g_draw);
    if (clean && scene_depth::texture && !g_broken.load() && g_renderer.queue && Drain(g_renderer)) {
      Release(scene_depth::texture);
      Release(scene_depth::retired);
    }
    if (!g_broken.load()) ReleaseRenderer();
  }
  if (clean && g_tls != TLS_OUT_OF_INDEXES) {
    TlsFree(g_tls);
    g_tls = TLS_OUT_OF_INDEXES;
  }
  if (clean) log::Line("interface: out, the host presents as before");
  return clean;
}

}  // namespace gta6d::overlay
