#include "plugin/game_window.h"
#include "plugin/game_image.h"
#include "plugin/overlay.h"

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <iterator>
#include <limits>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "backends/imgui_impl_dx12.h"
#include "core/director_keys.h"
#include "core/export_settings.h"
#include "core/fence_wait.h"
#include "core/frame_pixels.h"
#include "core/over_rows.h"
#include "core/game_start.h"
#include "core/guarded_call.h"
#include "core/guarded_work.h"
#include "core/hdr_picture.h"
#include "core/health.h"
#include "core/image_cell.h"
#include "core/hands.h"
#include "core/key_taps.h"
#include "core/portrait.h"
#include "core/portrait_pack.h"
#include "core/ram_preview.h"
#include "core/screen_pointer.h"
#include "core/ui_layout.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "plugin/body_capture.h"
#include "plugin/commands.h"
#include "plugin/depth_blur.h"
#include "plugin/flare_lights.h"
#include "plugin/lut_texture.h"
#include "plugin/director.h"
#include "plugin/fly.h"
#include "plugin/frame_burst.h"
#include "plugin/free_camera.h"
#include "plugin/game_clock.h"
#include "plugin/grade_pipelines.h"
#include "plugin/interface_layer.h"
#include "core/handheld.h"
#include "core/phone_zoom_ui.h"
#include "core/shown_frame.h"
#include "core/scene_depth.h"
#include "plugin/keys.h"
#include "plugin/log.h"
#include "plugin/marks_pass.h"
#include "plugin/overlay_pass.h"
#include "plugin/native_cursor.h"
#include "plugin/population.h"
#include "plugin/record.h"
#include "plugin/reshade.h"
#include "plugin/script_tick.h"
#include "plugin/switched_off.h"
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

namespace gta6d::interface_layer {
bool NeedsBarriers();
}  // namespace gta6d::interface_layer

namespace gta6d::overlay {
namespace {

constexpr size_t kPresentSlot = 8;     // IDXGISwapChain::Present
constexpr size_t kPresent1Slot = 22;   // IDXGISwapChain1::Present1
constexpr UINT kMaxBuffers = 8;
constexpr UINT kBlurSlot = 14;            // the depth of field's layers (plugin/depth_blur.h)
constexpr UINT kFlareSlot = kBlurSlot + DepthBlur::kViews;   // the lights the lens flares from (plugin/flare_lights.h)
constexpr UINT kLutSlot = kFlareSlot + 1;   // the film's LUT (plugin/lut_texture.h)
constexpr UINT kStillsSlot = kLutSlot + 1;  // the sheet of a list's small pictures (core/scene_preview.h)
constexpr UINT kMotionSlot = kStillsSlot + 1;   // nothing, and how far the picture's pixels went, twice (scene_motion.inl)
constexpr UINT kReachSlot = kMotionSlot + 3;    // what that comes over (plugin/motion_reach.h)
constexpr UINT kTextures = kReachSlot + MotionReach::kViews;   // room in the texture heap; the font takes the first
constexpr UINT kPathSlot = 4;
constexpr UINT kRamPreviewSlot = 5;       // cached RAM Preview frame for instant 60 fps scrubbing
constexpr UINT kGradeSlot = 6;            // the game's frame as the grade reads it (core/grade.h)
constexpr UINT kPictureSlot = 1;          // the copy of the game's frame
constexpr UINT kPortraitSlot = 2;         // the sheet of the soldiers' portraits (core/portrait.h)
constexpr UINT kVehiclePreviewSlot = 3;   // the sheet of the vehicles' studio previews (core/portrait.h)
constexpr size_t kQueueSearchWords = 0x100;   // how far into a swap chain its queue is looked for
// A present call on its way out is waited for this long. With little memory free one stood in the driver for 11 s and
// more; a plugin that does not wait for it stays in the game for good.
constexpr DWORD kDrainMs = 15000;
constexpr DWORD kGraceMs = 50;
constexpr DWORD kReShadeMs = 3000;   // for a picture to come, for ReShade to be left in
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
  ID3D12CommandAllocator* grade_allocator = nullptr;   // used when pre-editor passes flush before readback or burst
  ID3D12Resource* rtv_resource = nullptr;              // non-owning cache key for cached backbuffer RTV
  ID3D12Resource* scrub_readback = nullptr;
  bool scrub_pending = false;
  ScrubCaptureMeta scrub_meta{};
  UINT64 fence_value = 0;
  UINT64 busy_until = 0;     // a measurement that was not waited out still runs in `allocator` until then
  bool card_timed = false;   // the card wrote the grade's two moments of this slot (Renderer::stamps)
};

// A picture of BC1 blocks that comes whole from memory: the moving preview's frame, and the sheet of a list's small pictures.
// Each buffer of the swap chain has its own way up to the graphics card, so none is written while it is read.
enum Blocks { kPreviewBlocks, kStillsBlocks, kBlocks };
constexpr UINT kBlocksSlot[kBlocks] = {kRamPreviewSlot, kStillsSlot};
struct BlockPicture {
  ID3D12Resource* texture = nullptr;
  ID3D12Resource* upload[kMaxBuffers] = {};
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
  UINT rows = 0;
  UINT64 row_bytes = 0;
  UINT width = 0;
  UINT height = 0;
  uint64_t tag = 0;

  void Drop() {
    Release(texture);
    for (ID3D12Resource*& one : upload) Release(one);
    *this = BlockPicture{};
  }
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
  // The swap chain's buffer while it is drawn on. Held here, so that a fault in the middle does not keep it: a swap
  // chain with a buffer held cannot change its size.
  ID3D12Resource* back_buffer = nullptr;
  // What the card had not finished reading when nobody waited any longer: let go once it is past the value.
  struct Late {
    ID3D12Resource* what = nullptr;
    UINT64 until = 0;
  };
  Late late[8];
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
  // With ReShade: the picture with its effects, before its menu and texts were drawn over it (KeepClean). Kept in the
  // COPY_DEST state between frames.
  ID3D12Resource* clean = nullptr;
  UINT64 clean_width = 0;                // the picture's it was made for, or could not be
  UINT clean_height = 0;
  DXGI_FORMAT clean_format = DXGI_FORMAT_UNKNOWN;
  bool aside = false;                    // the editor is not drawn: ReShade's menu is open
  // The grade (core/grade.h): the game's frame is copied into `grade_source` and drawn back into its
  // buffer through one pixel shader. The source is kept in the COPY_DEST state between frames.
  ID3D12RootSignature* grade_root = nullptr;
  uint32_t depth_bound = 0;   // the generation of the depth copy the heap describes
  uint32_t motion_bound = 0;  // and of the motion's
  std::chrono::steady_clock::time_point last_grade;   // when the pass was made for a picture last, and how long there is between two
  double present_seconds = 0;
  MotionReach reach;
  MarksPass marks;
  GradePipelines pipelines;   // the grade's, the smoke's and the small passes'
  // Three raw frames. The descriptor table wraps so t0 is always current.
  ID3D12Resource* grade_source[3] = {};
  UINT source_index = 0;
  unsigned light_history = 0;
  uint64_t light_key = 0, light_present = 0;
  // Previous present's camera pose for real-time shutter motion blur (overlay.cpp RecordGrade).
  UINT grade_width = 0;
  UINT grade_height = 0;
  DXGI_FORMAT grade_source_format = DXGI_FORMAT_UNKNOWN;
  DepthBlur blur;                        // the depth of field in small passes
  FlareLights flare;                     // the lights the lens flares from
  LutTexture lut;                        // the film's LUT
  bool blur_failed = false;              // those could not be made for this size: pixel by pixel, as in a still
  uint64_t alone_at = 0;                 // the present the game's own lens was first told sharp by, under this one's blur
  bool blurs_twice = false;              // the frame graded last may have the game's own blur in it too
  // When the card began and ended each slot's grade, two moments a slot, and where they are read.
  ID3D12QueryHeap* stamps = nullptr;
  ID3D12Resource* stamps_read = nullptr;
  // What a picture is copied back into (MeasureBuffer). The card is always done with it between two reads.
  ID3D12Resource* readback = nullptr;
  UINT64 readback_size = 0;
  ULONGLONG readback_used = 0;
  double stamps_per_ms = 0;
  bool grade_failed = false;             // its pipeline could not be made: not tried again
  OverlayPass overlays;                  // the film's overlays, over the grade
  PhoneZoomUi zoom_ui;
  float phone_zoom = 1, phone_badge = 0;   // the viewfinder's lens in the frame graded last
  unsigned grade_frame = 0;
  UINT picture_width = 0;
  UINT picture_height = 0;
  DXGI_FORMAT picture_format = DXGI_FORMAT_UNKNOWN;
  // The soldiers' portraits, side by side in one sheet (core/portrait.h), made when the first
  // portrait comes; kept in the PIXEL_SHADER_RESOURCE state between frames. Each swapchain
  // backbuffer slot has its own upload buffer so cells upload without a synchronous GPU stall.
  ID3D12Resource* portraits = nullptr;
  ID3D12Resource* portrait_upload[kMaxBuffers] = {};
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT portrait_footprint{};
  bool portraits_failed = false;
  ID3D12Resource* vehicle_previews = nullptr;
  ID3D12Resource* vehicle_preview_upload[kMaxBuffers] = {};
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT vehicle_preview_footprint{};
  bool vehicle_previews_failed = false;
  BlockPicture blocks[kBlocks];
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
  SeenKeys seen_keys;   // when a frame last found each key down (GiveTaps)
  double repeat_at[256] = {};
  HeldKeys held_keys;   // down already as the editor got the keyboard: no presses of its own
  bool from_flight = false;   // the last frame without it was a flight's: what was pressed since counts
  uint64_t keys_showing = 0;   // g_showings as the keys were last read
  bool told_held[256] = {};    // a line in the log for each, once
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
std::atomic<bool> g_measure_plain{false};   // the game's own frame, without the look: the notices' watch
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
std::atomic<bool> g_measure_compare{false};   // its detail and its change are wanted too
std::vector<float> g_last_grid;
uint32_t g_last_width = 0;
uint32_t g_last_height = 0;

// The editor's pointer as it was in the last frame drawn, for `ui state`.
enum class PointerMode { Away = 0, Cursor, Flying };
constexpr const char* kPointerNames[] = {"away", "cursor", "flying"};
std::atomic<int> g_pointer_mode{0};
std::atomic<float> g_pointer_x{0.0f};
std::atomic<float> g_pointer_y{0.0f};

ReShadePicture::Frame g_reshade;   // what is in the picture being presented; the presenting thread's
// The copy kept of the picture is from before ReShade's effects (KeepGames), or nobody had asked for one when they came.
// The presenting thread's: as the events tell it, and what holds for the picture being presented.
struct GamesOwn {
  bool kept = false;
  bool not_asked = false;
};
GamesOwn g_games_told, g_games_own;

std::mutex g_mutex;   // Show and Shutdown
std::mutex g_draw;    // the renderer, while a frame is drawn or it is taken apart
std::mutex g_text;    // g_problem
std::string g_problem;
Renderer g_renderer;
std::atomic<bool> g_readback_kept{false};   // Renderer::readback is there: it is let go after a while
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
// The host's own present calls, where it presents through Streamline: one for each of the game's frames, while the ones
// above are of all the pictures shown, the generated ones with them.
kinhook::hooks::InlineHook g_host_hook;
kinhook::hooks::InlineHook g_host1_hook;
uintptr_t g_host_target = 0;
uintptr_t g_host1_target = 0;
std::atomic<uint32_t> g_host_thread{0};      // the thread that is in one of them
std::mutex g_shown_mutex;                    // g_shown_frame, told of both by two threads
ShownFrame g_shown_frame;
std::atomic<double> g_picture_moment{0};
std::atomic<int> g_pictures_each{1};
std::atomic<bool> g_by_host{false};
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
std::atomic<bool> g_hdr{false};   // PictureIsHdr

void SetProblem(const std::string& text) {
  std::lock_guard<std::mutex> lock(g_text);
  if (text == g_problem) return;
  g_problem = text;
  log::Off(health::part::kPicture, text);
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
  static const int64_t frequency = [] {
    LARGE_INTEGER hz{};
    QueryPerformanceFrequency(&hz);
    return hz.QuadPart > 0 ? hz.QuadPart : 1;
  }();
  return frequency;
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
  uintptr_t host_present = 0, host_present1 = 0;   // Streamline's, which the host calls; 0 without it
  uintptr_t queue_table = 0;
  uintptr_t older_barrier = 0;   // ID3D12GraphicsCommandList::ResourceBarrier, for plugin/interface_layer.h
  bool wrapped = false;   // found behind Streamline's wrappers
  bool in_reshade = false;   // ReShade's own: the real one behind it was not found
};

bool InDxgi(uintptr_t address, std::string* owner) {
  kinhook::target::ModuleInfo module;
  if (!kinhook::target::QueryModuleByAddress(address, &module)) {
    *owner = "no module";
    return false;
  }
  *owner = module.name + (reshade::Inside(address) ? " (ReShade)" : "");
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

// Past ReShade's object too, when ReShade is there, in whatever order the two stand.
Behind RealOf(IUnknown* object, REFIID kind) {
  Behind behind = BehindWrapper(object);
  if (!reshade::Loaded()) return behind;
  for (int i = 0; i < 4; ++i) {
    IUnknown* const now = behind.object ? behind.object : object;
    Behind next;
    next.object = reshade::Behind(now, kind);
    next.counted = next.object != nullptr;
    if (!next.object) next = BehindWrapper(now);
    if (!next.object || next.object == now) {
      GiveBack(&next);
      break;
    }
    // One that is not counted lives as long as `object` does.
    GiveBack(&behind);
    behind = next;
  }
  return behind;
}

// The real one in the place of ReShade's, so that what is made with it is real as well. Without ReShade nothing.
template <typename T>
void UseReal(T*& object) {
  if (!reshade::Loaded()) return;
  Behind real = RealOf(object, __uuidof(T));
  T* typed = nullptr;
  if (real.object && SUCCEEDED(real.object->QueryInterface(IID_PPV_ARGS(&typed)))) {
    object->Release();
    object = typed;
  }
  GiveBack(&real);
}

bool InStreamline(uintptr_t address) {
  kinhook::target::ModuleInfo module;
  return kinhook::target::QueryModuleByAddress(address, &module) && _stricmp(module.name.c_str(), "sl.interposer.dll") == 0;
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
    UseReal(factory);
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
      *error = "Direct3D 12 gives no device";
      break;
    }
    UseReal(device);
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
    Behind real_swap = RealOf(swap, __uuidof(IDXGISwapChain1));
    Behind real_queue = RealOf(queue, __uuidof(ID3D12CommandQueue));
    void** table = *reinterpret_cast<void***>(real_swap.object ? real_swap.object : swap);
    calls->present = reinterpret_cast<uintptr_t>(table[kPresentSlot]);
    calls->present1 = reinterpret_cast<uintptr_t>(table[kPresent1Slot]);
    calls->queue_table = *reinterpret_cast<uintptr_t*>(real_queue.object ? real_queue.object : queue);
    calls->wrapped = real_swap.object != nullptr && GetModuleHandleW(L"sl.interposer.dll") != nullptr;
    if (real_swap.object) {
      void** const outer = *reinterpret_cast<void***>(swap);
      const uintptr_t host = reinterpret_cast<uintptr_t>(outer[kPresentSlot]), host1 = reinterpret_cast<uintptr_t>(outer[kPresent1Slot]);
      if (InStreamline(host)) calls->host_present = host;
      if (InStreamline(host1)) calls->host_present1 = host1;
    }
    ID3D12CommandAllocator* allocator = nullptr;
    ID3D12GraphicsCommandList* commands = nullptr;
    if (SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)))) {
      if (SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, nullptr, IID_PPV_ARGS(&commands)))) {
        Behind native = RealOf(commands, __uuidof(ID3D12GraphicsCommandList));
        ID3D12GraphicsCommandList7* list7 = nullptr;
        if (SUCCEEDED((native.object ? native.object : commands)->QueryInterface(IID_PPV_ARGS(&list7)))) {
          calls->barrier = (*reinterpret_cast<uintptr_t**>(list7))[80]; // ID3D12GraphicsCommandList7::Barrier
          calls->older_barrier = (*reinterpret_cast<uintptr_t**>(list7))[26];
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
    // An overlay that puts its own calls into DXGI's table (VISE's does) goes on to DXGI's own: the one to be behind.
    std::string owner;
    const auto find_own = [&owner](uintptr_t* call, void** cell) {
      return InDxgi(*call, &owner) || (CellAsInFile(cell, call) && InDxgi(*call, &owner));
    };
    if (!find_own(&calls->present, &table[kPresentSlot]) || !find_own(&calls->present1, &table[kPresent1Slot])) {
      // Something else stands in front of DXGI (another wrapper). Its code is not ours to patch.
      *error = "the present call is not in dxgi.dll but in " + owner;
      break;
    }
    calls->in_reshade = reshade::Inside(calls->present);
    ok = true;
  } while (false);
  Release(swap);
  Release(queue);
  Release(device);
  Release(factory);
  // Some hosts (e.g. Vodka) load sl.interposer.dll dynamically instead of replacing dxgi.dll, so the
  // plugin's own CreateDXGIFactory1 call bypasses Streamline. Probe through sl.interposer.dll's own
  // exports when present so we still find Streamline's Present entry points for frame-gen marks.
  if (ok && !calls->host_present) {
    if (const HMODULE sl = GetModuleHandleW(L"sl.interposer.dll")) {
      using SlCreateFactory = HRESULT(WINAPI*)(REFIID, void**);
      using SlCreateDevice = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
      const auto sl_make_factory = reinterpret_cast<SlCreateFactory>(GetProcAddress(sl, "CreateDXGIFactory1"));
      const auto sl_make_device = reinterpret_cast<SlCreateDevice>(GetProcAddress(sl, "D3D12CreateDevice"));
      IDXGIFactory2* sl_factory = nullptr;
      ID3D12Device* sl_device = nullptr;
      ID3D12CommandQueue* sl_queue = nullptr;
      IDXGISwapChain1* sl_swap = nullptr;
      if (sl_make_factory && sl_make_device &&
          SUCCEEDED(sl_make_factory(IID_PPV_ARGS(&sl_factory))) &&
          SUCCEEDED(sl_make_device(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&sl_device)))) {
        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = 64;
        sd.Height = 64;
        sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        if (SUCCEEDED(sl_device->CreateCommandQueue(&qd, IID_PPV_ARGS(&sl_queue))) &&
            SUCCEEDED(sl_factory->CreateSwapChainForHwnd(sl_queue, window, &sd, nullptr, nullptr, &sl_swap))) {
          Behind behind = BehindWrapper(sl_swap);
          void** const outer = *reinterpret_cast<void***>(sl_swap);
          const uintptr_t host = reinterpret_cast<uintptr_t>(outer[kPresentSlot]);
          const uintptr_t host1 = reinterpret_cast<uintptr_t>(outer[kPresent1Slot]);
          if (InStreamline(host)) calls->host_present = host;
          if (InStreamline(host1)) calls->host_present1 = host1;
          if (behind.object || calls->host_present) calls->wrapped = true;
          GiveBack(&behind);
        }
      }
      Release(sl_swap);
      Release(sl_queue);
      Release(sl_device);
      Release(sl_factory);
    }
  }
  if (window) DestroyWindow(window);
  UnregisterClassW(cls.lpszClassName, instance);
  return ok;
}

// --- drawing --------------------------------------------------------------------------------

void Transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                D3D12_RESOURCE_STATES after) {
  if (before == after) return;
  D3D12_RESOURCE_BARRIER barrier{};
  barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  barrier.Transition.pResource = resource;
  barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  barrier.Transition.StateBefore = before;
  barrier.Transition.StateAfter = after;
  list->ResourceBarrier(1, &barrier);
}

void Transition2(ID3D12GraphicsCommandList* list, ID3D12Resource* a, D3D12_RESOURCE_STATES a_before,
                 D3D12_RESOURCE_STATES a_after, ID3D12Resource* b, D3D12_RESOURCE_STATES b_before,
                 D3D12_RESOURCE_STATES b_after) {
  D3D12_RESOURCE_BARRIER barriers[2] = {};
  UINT count = 0;
  if (a_before != a_after) {
    barriers[count].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barriers[count].Transition = {a, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a_before, a_after};
    ++count;
  }
  if (b_before != b_after) {
    barriers[count].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barriers[count].Transition = {b, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, b_before, b_after};
    ++count;
  }
  if (count) list->ResourceBarrier(count, barriers);
}

D3D12_CPU_DESCRIPTOR_HANDLE SlotTarget(Renderer& r, FrameSlot& slot, UINT index, ID3D12Resource* buffer) {
  D3D12_CPU_DESCRIPTOR_HANDLE target = r.target_heap->GetCPUDescriptorHandleForHeapStart();
  target.ptr += static_cast<SIZE_T>(index) * r.target_size;
  if (slot.rtv_resource != buffer) {
    r.device->CreateRenderTargetView(buffer, nullptr, target);
    slot.rtv_resource = buffer;
  }
  return target;
}

#include "plugin/scene_depth.inl"
#include "plugin/scene_motion.inl"
#include "plugin/marks_overlay.inl"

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

// Staged BC1 pictures, shared, not copied.
struct PendingBlocks {
  std::shared_ptr<const std::vector<uint8_t>> pixels;
  uint32_t width = 0;
  uint32_t height = 0;
  uint64_t tag = 0;
};
std::mutex g_blocks_mutex;
PendingBlocks g_blocks_pending[kBlocks];
std::atomic<ScrubCaptureCallback> g_scrub_capture_cb{nullptr};

bool WaitForFence(Renderer& r, UINT64 value, DWORD timeout_ms) {
  return WaitForFenceValue(r.fence, value, r.event, timeout_ms);
}

// Waits until the graphics card has done everything given to it on the queue so far. False when it has not in two
// seconds: what it may still use is then neither released nor written over.
bool Drain(Renderer& r) {
  ++r.fence_value;
  if (FAILED(r.queue->Signal(r.fence, r.fence_value))) return false;
  return WaitForFence(r, r.fence_value, 2000);
}

// Lets go of `what` once the card is past everything given to it so far. With no room to remember it, it stays.
void ReleaseLater(Renderer& r, ID3D12Resource* what) {
  for (Renderer::Late& late : r.late) {
    if (late.what) continue;
    late.what = what;
    late.until = r.fence_value;
    return;
  }
}
void ReleaseLate(Renderer& r) {
  for (Renderer::Late& late : r.late) {
    if (late.what && r.fence->GetCompletedValue() >= late.until) Release(late.what);
  }
}

// Lets go of everything the interface draws with. The graphics card finishes what it was
// given first.
void ReleaseRenderer() {
  Renderer& r = g_renderer;
  if (r.queue && r.fence && r.event && !Drain(r) && SUCCEEDED(r.device->GetDeviceRemovedReason())) {
    // The card stands, and may still read all of it. It is left where it is: that costs memory, where releasing it
    // could cost the game.
    log::Line("interface: the graphics card is not done with the last frames; what they are drawn with stays in memory");
    if (r.imgui) {
      ImGui::GetIO().BackendRendererUserData = nullptr;
      ImGui::DestroyContext();
    }
    r.pipelines.Finish();   // their threads end all the same
    r.overlays.Finish();
    r.marks.Finish();
    ForgetPortraitUploads();
    ForgetVehiclePreviewUploads();
    r = Renderer{};
    g_bound.store(0);
    g_queue.store(0);
    g_output_window.store(0);
    return;
  }
  if (r.imgui) {
    ImGui_ImplDX12_Shutdown();
    ImGui::DestroyContext();
  }
  for (Renderer::Late& late : r.late) Release(late.what);
  for (FrameSlot& slot : r.slots) {
    Release(slot.allocator);
    Release(slot.grade_allocator);
    Release(slot.scrub_readback);
    slot.scrub_pending = false;
  }
  Release(r.scrub_rt);
  r.scrub_w = r.scrub_h = 0;
  r.scrub_format = DXGI_FORMAT_UNKNOWN;
  r.scrub_readback_bytes = 0;
  r.scrub_active_slot = nullptr;
  for (BlockPicture& picture : r.blocks) picture.Drop();
  Release(r.path_sheet);
  r.path_frames = {};
  Release(r.picture);
  Release(r.clean);
  r.picture_ready = false;
  for (auto& texture : r.grade_source) Release(texture);
  r.pipelines.Release();
  r.overlays.Release();
  Release(r.grade_root);
  r.blur.Release();
  r.flare.Release();
  r.reach.Release();
  r.lut.Release();
  Release(r.stamps);
  Release(r.stamps_read);
  Release(r.readback);
  r.readback_size = 0;
  r.depth_bound = 0;
  r.motion_bound = 0;
  r.marks.Release();
  Release(r.portraits);
  for (ID3D12Resource*& one : r.portrait_upload) Release(one);
  ForgetPortraitUploads();   // a renderer made later starts with an empty sheet
  Release(r.vehicle_previews);
  for (ID3D12Resource*& one : r.vehicle_preview_upload) Release(one);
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
    D3D12_CPU_DESCRIPTOR_HANDLE slot_cpu{};
    for (const UINT slot : kBlocksSlot) {
      slot_cpu = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
      slot_cpu.ptr += static_cast<SIZE_T>(slot) * r.texture_size;
      r.device->CreateShaderResourceView(nullptr, &null_srv, slot_cpu);
    }
    slot_cpu = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
    slot_cpu.ptr += 11 * r.texture_size;
    null_srv.Format = DXGI_FORMAT_R32_FLOAT;
    r.device->CreateShaderResourceView(nullptr, &null_srv, slot_cpu);
    null_srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    for (UINT i = 0; i < DepthBlur::kViews + 1; ++i) {   // and the flare's after them
      slot_cpu = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
      slot_cpu.ptr += static_cast<SIZE_T>(kBlurSlot + i) * r.texture_size;
      r.device->CreateShaderResourceView(nullptr, &null_srv, slot_cpu);
    }
    slot_cpu = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
    slot_cpu.ptr += static_cast<SIZE_T>(kLutSlot) * r.texture_size;
    LutTexture::NoView(r.device, slot_cpu);
    slot_cpu = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
    slot_cpu.ptr += static_cast<SIZE_T>(kMotionSlot) * r.texture_size;
    null_srv.Format = DXGI_FORMAT_R16G16_FLOAT;
    r.device->CreateShaderResourceView(nullptr, &null_srv, slot_cpu);
    for (UINT i = 0; i < MotionReach::kViews; ++i) {
      slot_cpu = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
      slot_cpu.ptr += static_cast<SIZE_T>(kReachSlot + i) * r.texture_size;
      r.device->CreateShaderResourceView(nullptr, &null_srv, slot_cpu);
    }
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
  if (!Drain(r)) {
    r.sized_at = now;   // the card stands: tried again after another rest
    return false;
  }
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
    if (!Drain(r)) return false;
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
OverlayLayers g_overlays;                    // that show now
std::string g_overlays_problem;
std::atomic<bool> g_overlays_held{false};    // the film has some, now or later
std::atomic<bool> g_grade_active{false};
std::atomic<uint64_t> g_graded{0};
std::atomic<uint64_t> g_without_look{0};   // frames that went out before their look was there, or was right
std::atomic<bool> g_small_passes{true};   // SmallPasses

void GradeProblem(const std::string& text) {
  std::lock_guard<std::mutex> lock(g_grade_mutex);
  if (g_grade_problem == text) return;
  g_grade_problem = text;
  log::Off(health::part::kLook, text);
}

void SayOverlaysProblem(const std::string& text) {
  std::lock_guard<std::mutex> lock(g_grade_mutex);
  if (g_overlays_problem == text) return;
  g_overlays_problem = text;
  log::Off(health::part::kOverlays, text);
}

// Whether the screen the picture goes to shows HDR (core/hdr_picture.h IsHdrPicture): 1, 0, or -1 when Windows does not say.
int ScreenShowsHdr(IDXGISwapChain* swap) {
  IDXGIOutput* output = nullptr;
  if (FAILED(swap->GetContainingOutput(&output)) || !output) return -1;
  IDXGIOutput6* screen = nullptr;
  DXGI_OUTPUT_DESC1 desc{};
  const bool said = SUCCEEDED(output->QueryInterface(IID_PPV_ARGS(&screen))) && SUCCEEDED(screen->GetDesc1(&desc));
  if (screen) screen->Release();
  output->Release();
  return !said ? -1 : desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020 ? 1 : 0;
}

// The frames the pass is written for: eight or ten bits a channel, display-coded.
bool GradeFormat(DXGI_FORMAT format) {
  return format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM ||
         format == DXGI_FORMAT_R10G10B10A2_UNORM;
}

// Draw the projected clouds into the scene before taking the grade's copy.
// Only pixels inside each small quad evaluate the noise. Seeds and motion
// follow the film clock, including when paused or rendering subframes.
constexpr UINT kSmokeFloats = 25;
static_assert(sizeof(SmokeSprite) == kSmokeFloats * sizeof(float));

// The pass's constants: GradeConstants, the 32 of its other parts, the LUT's two, and 4 of the shutter (depth_of_field.hlsli G).
constexpr UINT kGradeNumbers = kGradeFloats + 32 + 2 + 4;
// No smear in the window is longer than this many of the picture's heights.
constexpr float kFarthestSmear = 0.2f;

// What the pass's shaders are given: constants, the last three frames, the scene's depth, the blur's layers, the flare's
// lights and the LUT.
bool EnsureGradeRoot(Renderer& r) {
  if (r.grade_root) return true;
  if (r.grade_failed) return false;
  D3D12_DESCRIPTOR_RANGE range{};
  range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
  range.NumDescriptors = 3;
  D3D12_ROOT_PARAMETER parameters[8] = {};
  parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
  parameters[0].Constants.Num32BitValues = std::max<UINT>(kSmokeFloats + 1, kGradeNumbers);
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
  D3D12_DESCRIPTOR_RANGE layers_range = range;
  layers_range.NumDescriptors = DepthBlur::kViews / 2;
  layers_range.BaseShaderRegister = 4;
  parameters[3] = parameters[2];
  parameters[3].DescriptorTable.pDescriptorRanges = &layers_range;
  D3D12_DESCRIPTOR_RANGE flare_range = depth_range;
  flare_range.BaseShaderRegister = 4 + DepthBlur::kViews / 2;
  parameters[4] = parameters[1];   // for the vertices, which gather the lights
  parameters[4].DescriptorTable.pDescriptorRanges = &flare_range;
  D3D12_DESCRIPTOR_RANGE lut_range = flare_range;
  lut_range.BaseShaderRegister = flare_range.BaseShaderRegister + 1;
  parameters[5] = parameters[1];   // VS loads domain metadata once per vertex; PS samples tetrahedral points
  parameters[5].DescriptorTable.pDescriptorRanges = &lut_range;
  D3D12_DESCRIPTOR_RANGE motion_range = lut_range;
  motion_range.BaseShaderRegister = lut_range.BaseShaderRegister + 1;
  parameters[6] = parameters[2];
  parameters[6].DescriptorTable.pDescriptorRanges = &motion_range;
  D3D12_DESCRIPTOR_RANGE reach_range = motion_range;
  reach_range.NumDescriptors = MotionReach::kViews;
  reach_range.BaseShaderRegister = motion_range.BaseShaderRegister + 1;
  parameters[7] = parameters[2];
  parameters[7].DescriptorTable.pDescriptorRanges = &reach_range;
  D3D12_STATIC_SAMPLER_DESC sampler{};
  sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
  sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
  sampler.MaxLOD = D3D12_FLOAT32_MAX;
  sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  D3D12_ROOT_SIGNATURE_DESC root{};
  root.NumParameters = 8;
  root.pParameters = parameters;
  root.NumStaticSamplers = 1;
  root.pStaticSamplers = &sampler;
  ID3DBlob* blob = nullptr;
  const bool made =
      SUCCEEDED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr)) &&
      SUCCEEDED(r.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&r.grade_root)));
  if (blob) blob->Release();
  if (made) return true;
  r.grade_failed = true;
  GradeProblem("Direct3D 12 gives no root signature for the grade");
  return false;
}

// The pass's pipelines and source textures, made when the first graded frame comes and anew when the picture's size or
// format changes. False when this picture cannot be graded, or not yet: its pipelines take a while the first time
// (plugin/grade_pipelines.h).
bool EnsureGrade(Renderer& r, ID3D12Resource* buffer) {
  if (r.grade_failed) return false;
  const D3D12_RESOURCE_DESC desc = buffer->GetDesc();
  if (!GradeFormat(desc.Format)) {
    GradeProblem("the picture's format (" + std::to_string(static_cast<unsigned>(desc.Format)) + ") is not one the grade is written for");
    return false;
  }
  if (!EnsureGradeRoot(r)) return false;
  if (!r.pipelines.For(desc.Format)) {
    if (!Drain(r)) return false;
    r.pipelines.Ask(r.device, r.grade_root, desc.Format);
  }
  if (!r.pipelines.Made(desc.Format)) return false;
  if (!r.pipelines.grade) {
    r.grade_failed = true;
    GradeProblem("Direct3D 12 gives no pipeline for the grade");
    return false;
  }
  if (!r.grade_source[0] || r.grade_width != desc.Width || r.grade_height != desc.Height || r.grade_source_format != desc.Format) {
    if (r.grade_source[0]) {
      if (!Drain(r)) return false;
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
    r.source_index = 0;
    if (FAILED(r.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture,
        D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&r.grade_source[0])))) {
      GradeProblem("Could not allocate grade source");
      return false;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = desc.Format;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = 1;
    D3D12_CPU_DESCRIPTOR_HANDLE at = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
    at.ptr += static_cast<SIZE_T>(kGradeSlot) * r.texture_size;
    for (UINT i = 0; i < 5; ++i) {
      r.device->CreateShaderResourceView(r.grade_source[0], &view, at);
      at.ptr += r.texture_size;
    }
    r.blur_failed = false;
    r.grade_width = static_cast<UINT>(desc.Width);
    r.grade_height = desc.Height;
    r.grade_source_format = desc.Format;
  }
  return true;
}

// Allocates the two extra history render targets lazily when light-history temporal mixing is active.
bool EnsureGradeHistory(Renderer& r) {
  if (r.grade_source[1] && r.grade_source[2]) return true;
  if (!r.grade_source[0] || !Drain(r)) return false;
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  const D3D12_RESOURCE_DESC texture = r.grade_source[0]->GetDesc();
  for (int i = 1; i < 3; ++i) {
    if (FAILED(r.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture,
        D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&r.grade_source[i])))) {
      Release(r.grade_source[1]);
      Release(r.grade_source[2]);
      return false;
    }
  }
  D3D12_SHADER_RESOURCE_VIEW_DESC view{};
  view.Format = r.grade_source_format;
  view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  view.Texture2D.MipLevels = 1;
  D3D12_CPU_DESCRIPTOR_HANDLE at = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
  at.ptr += static_cast<SIZE_T>(kGradeSlot) * r.texture_size;
  for (UINT i = 0; i < 5; ++i) {
    r.device->CreateShaderResourceView(r.grade_source[i % 3], &view, at);
    at.ptr += r.texture_size;
  }
  return true;
}

// The depth of field's small passes for this size of picture. False when they cannot be made: the blur is then done
// pixel by pixel.
bool EnsureBlur(Renderer& r) {
  if (r.blur_failed || !r.pipelines.blur.of[0]) return false;
  if (r.blur.Fits(r.grade_width, r.grade_height)) return true;
  if (!Drain(r)) return false;
  auto views = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
  views.ptr += static_cast<SIZE_T>(kBlurSlot) * r.texture_size;
  std::string why;
  if (r.blur.Make(r.device, r.grade_width, r.grade_height, views, r.texture_size, &why)) return true;
  r.blur_failed = true;
  log::Line("grade: no small passes for the depth of field (%s): it is done pixel by pixel", why.c_str());
  return false;
}

// The two moments of a slot's grade on the card: read when its commands are done, and room for the next ones. False
// when they cannot be had.
bool EnsureStamps(Renderer& r) {
  if (r.stamps && r.stamps_read) return true;
  if (r.stamps_per_ms < 0) return false;
  D3D12_QUERY_HEAP_DESC desc{};
  desc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
  desc.Count = kMaxBuffers * 2;
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_READBACK;
  D3D12_RESOURCE_DESC room{};
  room.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  room.Width = kMaxBuffers * 2 * sizeof(UINT64);
  room.Height = room.DepthOrArraySize = room.MipLevels = 1;
  room.SampleDesc.Count = 1;
  room.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  UINT64 hertz = 0;
  if (FAILED(r.queue->GetTimestampFrequency(&hertz)) || hertz == 0 || FAILED(r.device->CreateQueryHeap(&desc, IID_PPV_ARGS(&r.stamps))) ||
      FAILED(r.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &room, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                               IID_PPV_ARGS(&r.stamps_read)))) {
    Release(r.stamps);
    Release(r.stamps_read);
    r.stamps_per_ms = -1;
    return false;
  }
  r.stamps_per_ms = static_cast<double>(hertz) / 1000.0;
  return true;
}

void ReadStamps(Renderer& r, FrameSlot& slot, UINT index) {
  if (!slot.card_timed) return;
  slot.card_timed = false;
  const D3D12_RANGE read{index * 2 * sizeof(UINT64), (index * 2 + 2) * sizeof(UINT64)}, wrote{0, 0};
  void* at = nullptr;
  if (FAILED(r.stamps_read->Map(0, &read, &at))) return;
  const UINT64* moments = static_cast<const UINT64*>(at) + index * 2;
  if (moments[1] >= moments[0]) AddTime(Cost::Card, static_cast<double>(moments[1] - moments[0]) / r.stamps_per_ms);
  r.stamps_read->Unmap(0, &wrote);
}

bool g_focus_in_picture = false;   // the picture of this present is tinted by the focus view; the presenting thread's

// Prepared resources and state for recording the grade pass onto the frame's shared command list.
struct GradePlan {
  bool ready = false;
  bool finest = false;
  bool small_passes = false;
  bool have_history = false;
  bool timed = false;
  bool flare = false;
  bool lut_upload = false;
  bool depth_used = false;
  const CubeLut* lut = nullptr;
  float flares = 0.0f;
  uint64_t light_key = 0;
  uint64_t present = 0;
};

// Allocates or resizes any resources the grade pass needs (all possible Drain(r) calls happen here, before the command list
// is opened).
bool PrepareGrade(Renderer& r, ID3D12Resource* buffer, FrameSlot& slot, UINT index, const Grade& grade, uint64_t light_key,
                  GradePlan* out) {
  *out = GradePlan{};
  if (!EnsureGrade(r, buffer)) return false;
  ReadStamps(r, slot, index);
  // A still taken while the film plays is read before the director has said that one is taken: it is made as one all the same.
  out->finest = g_measure_wanted.load(std::memory_order_acquire) && g_measure_deep.load(std::memory_order_acquire);
  if (scene_depth::requested.load()) {
    std::unique_lock<std::mutex> lock(scene_depth::mutex);
    const EditorLens lens = scene_depth::LensInPicture();
    lock.unlock();
    out->small_passes = lens.passes && g_small_passes.load(std::memory_order_relaxed) && lens.blurs && lens.looks > 0 &&
                        lens.seen.most > 0 && (!out->finest || TooFewLooks(EditorLens::kFinest, lens.seen.most)) && EnsureBlur(r);
  }
  // Another LUT: the card is done with the one before it first.
  const CubeLut* lut = LutShows(grade) > 0 ? grade.lut.get() : nullptr;
  if (lut && !r.lut.Settled(*lut) && !Drain(r)) return false;
  out->lut = lut;
  out->have_history = light_key != 0 ? EnsureGradeHistory(r) : (r.grade_source[1] != nullptr && r.grade_source[2] != nullptr);
  if (!out->have_history) {
    light_key = 0;
    r.source_index = 0;
  }
  out->light_key = light_key;
  out->timed = EnsureStamps(r);
  auto lights = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
  lights.ptr += static_cast<SIZE_T>(kFlareSlot) * r.texture_size;
  out->flares = FlarePacked(grade);
  out->flare = out->flares > 0 && r.pipelines.flare && r.flare.Make(r.device, lights);
  out->ready = true;
  return true;
}

// Records the grade pass (and optional tire smoke / direct ReShade clean copy) onto the already-open command list `r.list`.
// When `overlay_target` is non-null, renders directly into it (in PIXEL_SHADER_RESOURCE before/after) so LayOverlays skips a
// full-res CopyResource. Updates `*buffer_state` to track `buffer`'s live D3D12 state.
void RecordGrade(Renderer& r, ID3D12Resource* buffer, D3D12_RESOURCE_STATES* buffer_state, FrameSlot& slot, UINT index,
                 const Grade& grade, const std::vector<SmokeSprite>& smoke, int phone_seconds, bool viewfinder_later,
                 bool portrait, double export_time, bool use_clean, ID3D12Resource* overlay_target,
                 D3D12_CPU_DESCRIPTOR_HANDLE overlay_rtv, GradePlan* plan) {
  if (plan->timed) r.list->EndQuery(r.stamps, D3D12_QUERY_TYPE_TIMESTAMP, index * 2);
  float k[kGradeNumbers] = {};
  if (plan->lut) {
    auto view = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
    view.ptr += static_cast<SIZE_T>(kLutSlot) * r.texture_size;
    if (!r.lut.Settled(*plan->lut)) {
      if (r.lut.Make(r.device, r.list, view, *plan->lut)) plan->lut_upload = true;
      else log::Line("grade: the graphics card has no room for the LUT; the picture is shown without it");
    }
    if (r.lut.Shows(*plan->lut)) GradeLut(grade, k + kGradeFloats + 32);
  }
  // The grain moves with each frame; in a video with its pictures, the same in each making of it.
  const unsigned grain = export_time >= 0 ? static_cast<unsigned>(std::llround(export_time * 1000.0)) : r.grade_frame;
  ++r.grade_frame;
  GradeConstants(grade, r.grade_width, r.grade_height, grain, k);
  GradeOptics(grade, k + kGradeFloats + 4);
  k[kGradeFloats + 8] = std::clamp(grade.fisheye, 0.0f, 1.0f);
  k[kGradeFloats + 9] = grade.contrast;
  k[kGradeFloats + 10] = grade.saturation;
  k[kGradeFloats + 11] = grade.temperature;
  k[kGradeFloats + 28] = std::clamp(grade.shadow_tint, -1.0f, 1.0f);
  k[kGradeFloats + 29] = std::clamp(grade.highlight_tint, -1.0f, 1.0f);
  k[kGradeFloats + 30] = std::clamp(grade.matte, 0.0f, 1.0f);
  k[kGradeFloats + 31] = plan->flare ? plan->flares : 0.0f;
  k[15] = viewfinder_later ? 0.0f : static_cast<float>(phone_seconds + 1);  // zero disables the phone UI
  k[kGradeFloats] = portrait ? 1.0f : 0.0f;
  const float zoom = phone_seconds >= 0 ? PhoneZoom(fly::Seen().fov) : 1.f;
  k[kGradeFloats + 1] = zoom;
  if (phone_seconds < 0) r.zoom_ui = {};
  const double now = export_time >= 0 ? export_time :
      std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
  k[kGradeFloats + 2] = phone_seconds >= 0 ? r.zoom_ui.Update(zoom, now, export_time >= 0) : 0.f;
  r.phone_zoom = zoom;
  r.phone_badge = k[kGradeFloats + 2];
  const D3D12_CPU_DESCRIPTOR_HANDLE target = SlotTarget(r, slot, index, buffer);
  const D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(r.grade_width), static_cast<float>(r.grade_height), 0.0f, 1.0f};
  const D3D12_RECT all{0, 0, static_cast<LONG>(r.grade_width), static_cast<LONG>(r.grade_height)};
  r.list->RSSetViewports(1, &viewport);
  r.list->RSSetScissorRects(1, &all);
  r.list->SetGraphicsRootSignature(r.grade_root);
  auto* current = r.grade_source[r.source_index];
  const bool draw_smoke = !smoke.empty() && r.pipelines.smoke != nullptr;
  if (use_clean && !draw_smoke && r.clean) {
    // Copy ReShade's clean picture directly into grade_source, avoiding a redundant full-res copy through the backbuffer.
    Transition2(r.list, r.clean, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE,
                current, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    r.list->CopyResource(current, r.clean);
    Transition2(r.list, current, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE,
                r.clean, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
  } else {
    if (use_clean && r.clean) {
      Transition2(r.list, r.clean, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE,
                  buffer, *buffer_state, D3D12_RESOURCE_STATE_COPY_DEST);
      r.list->CopyResource(buffer, r.clean);
      Transition(r.list, r.clean, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
      *buffer_state = D3D12_RESOURCE_STATE_COPY_DEST;
    }
    if (draw_smoke) {
      Transition(r.list, buffer, *buffer_state, D3D12_RESOURCE_STATE_RENDER_TARGET);
      r.list->OMSetRenderTargets(1, &target, FALSE, nullptr);
      r.list->SetPipelineState(r.pipelines.smoke);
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
      *buffer_state = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
    Transition2(r.list, buffer, *buffer_state, D3D12_RESOURCE_STATE_COPY_SOURCE,
                current, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    r.list->CopyResource(current, buffer);
    Transition(r.list, current, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
    *buffer_state = D3D12_RESOURCE_STATE_COPY_SOURCE;
  }
  plan->present = PresentCount();
  if (!plan->light_key || plan->light_key != r.light_key || plan->present != r.light_present + 1) r.light_history = 0;
  k[kGradeFloats + 3] = static_cast<float>(r.light_history);
  const auto graded = std::chrono::steady_clock::now();
  const double since = std::chrono::duration<double>(graded - r.last_grade).count();
  r.last_grade = graded;
  if (since > 0.5 || r.present_seconds <= 0) r.present_seconds = 1.0 / 60;   // the first of them
  else r.present_seconds += 0.1 * (since - r.present_seconds);
  r.list->SetDescriptorHeaps(1, &r.texture_heap);
  auto depth_srv = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  UINT depth_index = 11;  // typed null, including when the option is disabled
  UINT motion_index = kMotionSlot;
  bool in_passes = false, blurred = false, alone = false;
  auto reach_views = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
  reach_views.ptr += static_cast<SIZE_T>(kReachSlot) * r.texture_size;
  const bool lensed = scene_depth::requested.load(), shuts = EffectiveMotionBlur(grade) > 0.001f && scene_motion::Wanted() && r.pipelines.reach.spread &&
                                                             r.reach.Make(r.device, reach_views, r.texture_size);
  if (lensed || shuts) {
    std::lock_guard<std::mutex> lock(scene_depth::mutex);
    const auto& z = scene_depth::snapshot;
    if (scene_depth::texture && scene_depth::Available()) {
      depth_index = scene_depth::View(r);
      float* values = k + kGradeFloats + 12;
      values[0] = 1.f / (z.inverted ? z.far_plane : z.near_plane);
      values[1] = 1.f / (z.inverted ? z.near_plane : z.far_plane) - values[0];
      values[2] = static_cast<float>(z.width);
      values[3] = static_cast<float>(z.height);
    }
    if (shuts && scene_motion::texture && scene_motion::Available()) {
      motion_index = scene_motion::View(r);
      // A pixel's motion is what it does in one of the game's frames, in pixels of what it renders: as much of it as the video's shutter
      // is open for.
      const double frame_seconds = std::max(1e-3, r.present_seconds * game_clock::PicturesEachFrame());
      const float open = static_cast<float>(std::min(64.0, scene_motion::open_seconds.load() / frame_seconds));
      k[kGradeFloats + 34] = open / static_cast<float>(scene_motion::wide) * viewport.Width / viewport.Height;
      k[kGradeFloats + 35] = open / static_cast<float>(scene_motion::high);
      k[kGradeFloats + 36] = kFarthestSmear;
      k[kGradeFloats + 37] = static_cast<float>(std::clamp(scene_motion::preview_taps.load(std::memory_order_relaxed), 6, 32));
    }
    if (lensed && scene_depth::texture && scene_depth::Available()) {
      float* values = k + kGradeFloats + 12;
      const EditorLens lens = scene_depth::LensInPicture();
      const auto& s = lens.seen;
      // The pattern of the looks changes from frame to frame only where frames are averaged: a still pattern
      // does not crawl in a picture that is watched.
      const LookPattern pattern = LookPatternOf(lens.sample, lens.samples);
      const float looks = static_cast<float>(!lens.blurs || s.most <= 0 ? 0 : plan->finest ? EditorLens::kFinest : lens.looks);
      blurred = looks > 0;
      alone = lens.alone;
      in_passes = plan->small_passes && lens.passes && blurred;
      const float told[] = {s.most, s.power, s.scale, in_passes ? -looks : looks, s.axis[0], s.axis[1], s.axis[2], pattern.turn,
                            lens.highlights, static_cast<float>(lens.blades), pattern.inside, lens.shows_focus ? kFocusTintFrom : 0.f};
      g_focus_in_picture = lens.shows_focus && s.most > 0;
      std::copy_n(told, 12, values + 4);
      k[kGradeFloats + 3] = 0;  // never mix another frame's colour with this depth
    }
  }
  plan->depth_used = lensed && depth_index >= 12;
  depth_srv.ptr += static_cast<UINT64>(depth_index) * r.texture_size;
  r.list->SetGraphicsRootDescriptorTable(2, depth_srv);
  r.list->SetGraphicsRoot32BitConstants(0, kGradeNumbers, k, 0);
  D3D12_GPU_DESCRIPTOR_HANDLE source = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  source.ptr += static_cast<UINT64>(kGradeSlot + r.source_index) * r.texture_size;
  r.list->SetGraphicsRootDescriptorTable(1, source);
  auto layers = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  layers.ptr += static_cast<UINT64>(kBlurSlot) * r.texture_size;
  r.list->SetGraphicsRootDescriptorTable(3, layers);
  auto flare_cells = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  flare_cells.ptr += static_cast<UINT64>(kFlareSlot) * r.texture_size;
  r.list->SetGraphicsRootDescriptorTable(4, flare_cells);
  auto lut_table = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  lut_table.ptr += static_cast<UINT64>(kLutSlot) * r.texture_size;
  r.list->SetGraphicsRootDescriptorTable(5, lut_table);
  auto motion = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  motion.ptr += static_cast<UINT64>(motion_index) * r.texture_size;
  r.list->SetGraphicsRootDescriptorTable(6, motion);
  auto reach = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  reach.ptr += static_cast<UINT64>(kReachSlot) * r.texture_size;
  r.list->SetGraphicsRootDescriptorTable(7, reach);
  if (motion_index != kMotionSlot) r.reach.Draw(r.list, r.pipelines.reach);
  if (in_passes) r.blur.Draw(r.list, r.pipelines.blur, 3, layers, r.texture_size);
  if (plan->flare) r.flare.Draw(r.list, r.pipelines.flare);
  r.list->RSSetViewports(1, &viewport);
  r.list->RSSetScissorRects(1, &all);
  if (overlay_target) {
    Transition(r.list, overlay_target, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    r.list->OMSetRenderTargets(1, &overlay_rtv, FALSE, nullptr);
  } else {
    Transition(r.list, buffer, *buffer_state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    r.list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    *buffer_state = D3D12_RESOURCE_STATE_RENDER_TARGET;
  }
  r.list->SetPipelineState(r.pipelines.grade);
  r.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  r.list->DrawInstanced(3, 1, 0, 0);
  if (overlay_target) {
    Transition(r.list, overlay_target, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  }
  if (plan->timed) {
    r.list->EndQuery(r.stamps, D3D12_QUERY_TYPE_TIMESTAMP, index * 2 + 1);
    r.list->ResolveQueryData(r.stamps, D3D12_QUERY_TYPE_TIMESTAMP, index * 2, 2, r.stamps_read, index * 2 * sizeof(UINT64));
  }
  // The game is told to leave the blur to this one once this one is seen to be there; its pictures follow some presents
  // later (kMostPictureLag).
  if (!blurred || !alone) r.alone_at = 0;
  else if (r.alone_at == 0) r.alone_at = plan->present;
  r.blurs_twice = blurred && (!alone || plan->present <= r.alone_at + static_cast<uint64_t>(kMostPictureLag));
}

void CommitGrade(Renderer& r, FrameSlot& slot, const GradePlan& plan) {
  slot.card_timed = plan.timed;
  if (plan.depth_used) scene_depth::rendered.store(GetTickCount64());
  r.light_present = plan.present;
  r.light_key = plan.light_key;
  r.light_history = plan.light_key ? std::min(2u, r.light_history + 1) : 0;
  if (plan.have_history) r.source_index = (r.source_index + 2) % 3;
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
    if (!Drain(r)) return false;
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
                                               IID_PPV_ARGS(&r.portraits)))) {
    Release(r.portraits);
    r.portraits_failed = true;   // not tried again on every frame
    return false;
  }
  for (UINT i = 0; i < r.buffers && i < kMaxBuffers; ++i) {
    if (FAILED(r.device->CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                 nullptr, IID_PPV_ARGS(&r.portrait_upload[i])))) {
      Release(r.portraits);
      for (ID3D12Resource*& one : r.portrait_upload) Release(one);
      r.portraits_failed = true;
      return false;
    }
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

// One portrait that the sheet does not have yet goes into it with this frame's commands.
bool UploadPortrait(Renderer& r, UINT buffer) {
  if (g_portraits_waiting.load(std::memory_order_acquire) <= 0 || buffer >= kMaxBuffers || !EnsurePortraits(r)) return false;
  ID3D12Resource* const upload = r.portrait_upload[buffer];
  if (!upload) return false;
  void* mapped = nullptr;
  const D3D12_RANGE none{0, 0};
  if (FAILED(upload->Map(0, &none, &mapped)) || !mapped) return false;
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
  upload->Unmap(0, nullptr);
  int x = 0, y = 0;
  if (cell < 0 || !PortraitCellOrigin(cell, &x, &y)) return false;
  Transition(r.list, r.portraits, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
  D3D12_TEXTURE_COPY_LOCATION to{};
  to.pResource = r.portraits;
  to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  to.SubresourceIndex = 0;
  D3D12_TEXTURE_COPY_LOCATION from{};
  from.pResource = upload;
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
                                               IID_PPV_ARGS(&r.vehicle_previews)))) {
    Release(r.vehicle_previews);
    r.vehicle_previews_failed = true;
    return false;
  }
  for (UINT i = 0; i < r.buffers && i < kMaxBuffers; ++i) {
    if (FAILED(r.device->CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                 nullptr, IID_PPV_ARGS(&r.vehicle_preview_upload[i])))) {
      Release(r.vehicle_previews);
      for (ID3D12Resource*& one : r.vehicle_preview_upload) Release(one);
      r.vehicle_previews_failed = true;
      return false;
    }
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

ImTextureID BlocksId(const Renderer& r, Blocks which) {
  D3D12_GPU_DESCRIPTOR_HANDLE handle = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  handle.ptr += static_cast<UINT64>(kBlocksSlot[which]) * r.texture_size;
  return reinterpret_cast<ImTextureID>(handle.ptr);
}

bool EnsureBlocks(Renderer& r, Blocks which, UINT width, UINT height) {
  BlockPicture& picture = r.blocks[which];
  if (width == 0 || height == 0 || (width & 3u) != 0 || (height & 3u) != 0) return false;
  if (picture.texture && picture.width == width && picture.height == height) return true;
  D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
  srv.Format = DXGI_FORMAT_BC1_UNORM;
  srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  srv.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
      D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0, D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_1,
      D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_2, D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1);
  srv.Texture2D.MipLevels = 1;
  D3D12_CPU_DESCRIPTOR_HANDLE slot_cpu = r.texture_heap->GetCPUDescriptorHandleForHeapStart();
  slot_cpu.ptr += static_cast<SIZE_T>(kBlocksSlot[which]) * r.texture_size;
  if (picture.texture) {
    if (!Drain(r)) return false;
    // The view shows nothing until there is another texture: the editor may draw it in this very frame, and with little
    // memory left there may never be one.
    r.device->CreateShaderResourceView(nullptr, &srv, slot_cpu);
    picture.Drop();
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
                                               IID_PPV_ARGS(&picture.texture)))) {
    return false;
  }
  UINT num_rows = 0;
  UINT64 row_bytes = 0;
  UINT64 upload_bytes = 0;
  r.device->GetCopyableFootprints(&tex, 0, 1, 0, &picture.footprint, &num_rows, &row_bytes, &upload_bytes);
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
                                                 IID_PPV_ARGS(&picture.upload[i])))) {
      picture.Drop();
      return false;
    }
  }
  r.device->CreateShaderResourceView(picture.texture, &srv, slot_cpu);
  picture.rows = num_rows;
  picture.row_bytes = row_bytes;
  picture.width = width;
  picture.height = height;
  picture.tag = 0;
  return true;
}

void UploadBlocks(Renderer& r, Blocks which, UINT buffer) {
  PendingBlocks pending;
  {
    std::lock_guard<std::mutex> lock(g_blocks_mutex);
    pending = g_blocks_pending[which];
  }
  if (!pending.pixels || pending.width == 0 || pending.height == 0 || pending.tag == 0) return;
  const size_t expected = Bc1ByteSize(pending.width, pending.height);
  if (expected == 0 || pending.pixels->size() < expected) return;
  if (!EnsureBlocks(r, which, pending.width, pending.height) || buffer >= kMaxBuffers) return;
  BlockPicture& picture = r.blocks[which];
  ID3D12Resource* upload = picture.upload[buffer];
  if (!upload || pending.tag == picture.tag) return;

  void* mapped = nullptr;
  const D3D12_RANGE none{0, 0};
  if (FAILED(upload->Map(0, &none, &mapped)) || !mapped) return;
  const size_t src_row = static_cast<size_t>(picture.row_bytes);
  const uint8_t* from = pending.pixels->data();
  uint8_t* to = static_cast<uint8_t*>(mapped) + picture.footprint.Offset;
  const size_t dst_pitch = picture.footprint.Footprint.RowPitch;
  for (UINT y = 0; y < picture.rows; ++y) {
    std::memcpy(to + static_cast<size_t>(y) * dst_pitch, from + static_cast<size_t>(y) * src_row, src_row);
  }
  upload->Unmap(0, nullptr);

  Transition(r.list, picture.texture, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
  D3D12_TEXTURE_COPY_LOCATION dst_loc{};
  dst_loc.pResource = picture.texture;
  dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  dst_loc.SubresourceIndex = 0;
  D3D12_TEXTURE_COPY_LOCATION src_loc{};
  src_loc.pResource = upload;
  src_loc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  src_loc.PlacedFootprint = picture.footprint;
  r.list->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
  Transition(r.list, picture.texture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  picture.tag = pending.tag;
}

bool UploadVehiclePreview(Renderer& r, UINT buffer) {
  if (g_vehicle_previews_waiting.load(std::memory_order_acquire) <= 0 || buffer >= kMaxBuffers || !EnsureVehiclePreviews(r)) return false;
  ID3D12Resource* const upload = r.vehicle_preview_upload[buffer];
  if (!upload) return false;
  void* mapped = nullptr;
  const D3D12_RANGE none{0, 0};
  if (FAILED(upload->Map(0, &none, &mapped)) || !mapped) return false;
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
  upload->Unmap(0, nullptr);
  int x = 0, y = 0;
  if (cell < 0 || !VehiclePreviewCellOrigin(cell, &x, &y)) return false;
  Transition(r.list, r.vehicle_previews, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
  D3D12_TEXTURE_COPY_LOCATION to{};
  to.pResource = r.vehicle_previews;
  to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  to.SubresourceIndex = 0;
  D3D12_TEXTURE_COPY_LOCATION from{};
  from.pResource = upload;
  from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  from.PlacedFootprint = r.vehicle_preview_footprint;
  r.list->CopyTextureRegion(&to, static_cast<UINT>(x), static_cast<UINT>(y), 0, &from, nullptr);
  Transition(r.list, r.vehicle_previews, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  return true;
}

bool Down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

double Seconds() {
  LARGE_INTEGER now{};
  QueryPerformanceCounter(&now);
  return static_cast<double>(now.QuadPart) / static_cast<double>(CountsPerSecond());
}

// The character a key gives with the modifiers held now, in the keyboard layout of the
// game's window.
void TypeKey(const Renderer& r, ImGuiIO& io, int vk, const KeyTap* tap = nullptr) {
  BYTE state[256] = {};
  if (tap) {
    // Over already: with what was held as it went down.
    if (tap->shift) state[VK_SHIFT] = 0x80;
    if (tap->ctrl) state[VK_CONTROL] = 0x80;
    if (tap->alt) state[VK_MENU] = 0x80;
  } else {
    for (const int modifier : {VK_SHIFT, VK_LSHIFT, VK_RSHIFT, VK_CONTROL, VK_LCONTROL, VK_RCONTROL, VK_MENU, VK_LMENU, VK_RMENU}) {
      if (Down(modifier)) state[modifier] = 0x80;
    }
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
// modifiers by side, and every key that types. Pre-compacted so ReadInput never scans all 256 VKs.
struct ReadKeys {
  bool read[256] = {};
  uint8_t watched[256] = {};
  size_t watched_count = 0;
  uint8_t gui_vks[256] = {};
  ImGuiKey gui_keys[256] = {};
  size_t gui_count = 0;
  uint8_t typing[256] = {};
  size_t typing_count = 0;
  ReadKeys() {
    for (int vk = 1; vk < 256; ++vk) read[vk] = Types(vk) || ui::ImGuiKeyOfVk(vk) != ImGuiKey_None;
    read[VK_SHIFT] = false;
    read[VK_CONTROL] = false;
    read[VK_MENU] = false;
    for (int vk = 1; vk < 256; ++vk) {
      if (read[vk]) watched[watched_count++] = static_cast<uint8_t>(vk);
      const ImGuiKey key = ui::ImGuiKeyOfVk(vk);
      if (key != ImGuiKey_None) {
        gui_vks[gui_count] = static_cast<uint8_t>(vk);
        gui_keys[gui_count] = key;
        ++gui_count;
      }
      if (read[vk] && Types(vk)) typing[typing_count++] = static_cast<uint8_t>(vk);
    }
  }
};

const ReadKeys& KeysTable() {
  static const ReadKeys keys;
  return keys;
}

bool Watched(int vk) { return vk > 0 && vk < 256 && KeysTable().read[vk]; }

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
  return keys::WatcherTakes(chord) || chord == reshade::MenuKey();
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

// A point of the screen as one of the picture. False when the window has no size.
bool PictureAt(const Renderer& r, POINT screen, ImVec2* at) {
  RECT client{};
  PicturePoint picture;
  if (!ScreenToClient(r.window, &screen) || !GetClientRect(r.window, &client) ||
      !ClientToPicture(screen.x, screen.y, client.right, client.bottom, r.layout_width, r.height, &picture)) {
    return false;
  }
  *at = ImVec2(picture.x, picture.y);
  return true;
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
  return PictureAt(r, screen, at) ? PointerMode::Cursor : PointerMode::Away;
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
  const ReadKeys& keys = KeysTable();
  for (size_t i = 0; i < keys.gui_count; ++i) {
    if (r.down[keys.gui_vks[i]]) io.AddKeyEvent(keys.gui_keys[i], false);
  }
  io.AddKeyEvent(ImGuiKey_ModCtrl, false);
  io.AddKeyEvent(ImGuiKey_ModShift, false);
  io.AddKeyEvent(ImGuiKey_ModAlt, false);
  std::fill(std::begin(r.down), std::end(r.down), false);
  r.held_keys.Away();
  r.from_flight = false;
}

// The mouse, the buttons and the keys all let go of, for the editor: the pointer is away.
void LetGo(Renderer& r, ImGuiIO& io) {
  io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
  for (int b = 0; b < 5; ++b) io.AddMouseButtonEvent(b, false);
  LetGoOfKeys(r, io);
  fly::TakeWheel();
  fly::TakeTaps();
}

// The presses that were over before a frame looked (core/key_taps.h). Dear ImGui takes the events one frame at a time, so
// a press and its release are two frames of the editor's.
void GiveTaps(Renderer& r, ImGuiIO& io, bool text_field) {
  for (const KeyTap& tap : fly::TakeTaps()) {
    if (!r.seen_keys.Missed(tap)) continue;
    io.AddKeyEvent(ImGuiKey_ModCtrl, tap.ctrl);
    io.AddKeyEvent(ImGuiKey_ModShift, tap.shift);
    io.AddKeyEvent(ImGuiKey_ModAlt, tap.alt);
    if (tap.key == VK_LBUTTON) {
      const POINT screen{tap.x, tap.y};
      ImVec2 at;
      if (!OverGameWindow(r.window, screen) || !PictureAt(r, screen, &at)) continue;
      io.AddMousePosEvent(at.x, at.y);
      io.AddMouseButtonEvent(0, true);
      io.AddMouseButtonEvent(0, false);
      continue;
    }
    if (!Watched(tap.key)) continue;
    const ImGuiKey key = ui::ImGuiKeyOfVk(tap.key);
    if (key != ImGuiKey_None && !KeptFromEditor(tap.key, tap.ctrl, tap.shift, tap.alt, text_field)) {
      io.AddKeyEvent(key, true);
      io.AddKeyEvent(key, false);
    }
    if (Types(tap.key) && (!tap.ctrl || tap.alt)) TypeKey(r, io, tap.key, &tap);
  }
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
  const ReadKeys& keys = KeysTable();
  for (size_t i = 0; i < keys.gui_count; ++i) {
    const int vk = keys.gui_vks[i];
    if (r.hand_keys[vk] == r.down[vk]) continue;
    io.AddKeyEvent(keys.gui_keys[i], r.hand_keys[vk]);
    r.down[vk] = r.hand_keys[vk];
  }
  if (!typed.empty()) io.AddInputCharactersUTF8(typed.c_str());
}

// The editor gives way to ReShade's menu, which draws a pointer of its own.
void StandAside(Renderer& r) {
  if (r.aside) return;
  r.aside = true;
  g_pointer_mode.store(static_cast<int>(PointerMode::Away));
  native_cursor::Want(ImGuiMouseCursor_None);
}

// The menu is closed again. What was pressed for it, and what is still held, is not the editor's.
void ComeBack(Renderer& r) {
  if (!r.aside) return;
  r.aside = false;
  LetGo(r, ImGui::GetIO());
  g_showings.fetch_add(1, std::memory_order_acq_rel);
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
    r.from_flight = mode == PointerMode::Flying;
    return;
  }
  if (heard.buttons & 1u) r.seen_keys.Saw(VK_LBUTTON, GetTickCount());
  // One reading of the keyboard, so every key's edge is seen against the same moment.
  const ReadKeys& keys = KeysTable();
  bool now[256] = {};
  if (heard.keys) {
    const uint32_t looked = GetTickCount();
    for (size_t i = 0; i < keys.watched_count; ++i) {
      const int vk = keys.watched[i];
      if (Down(vk)) {
        now[vk] = true;
        r.seen_keys.Saw(vk, looked);
      }
    }
    GiveTaps(r, io, io.WantTextInput);
  }
  io.AddMousePosEvent(at.x, at.y);
  for (int b = 0; b < 5; ++b) io.AddMouseButtonEvent(b, (heard.buttons & (1u << b)) != 0);
  const float wheel = fly::TakeWheel();
  if (wheel != 0) io.AddMouseWheelEvent(0, wheel);
  if (!heard.keys) {
    // Behind another window: the pointer is the editor's, the keyboard that window's.
    LetGoOfKeys(r, io);
    fly::TakeTaps();
    return;
  }

  if (const uint64_t showing = g_showings.load(std::memory_order_acquire); r.keys_showing != showing) {
    r.keys_showing = showing;
    r.held_keys.Away();   // it was hidden
    r.from_flight = false;
  }
  const std::vector<int> fresh = std::exchange(r.from_flight, false) ? fly::FreshKeys() : std::vector<int>();
  for (const int vk : r.held_keys.Read(now, r.down, fresh)) {
    r.repeat_at[vk] = std::numeric_limits<double>::infinity();   // it types nothing either
    if (r.told_held[vk]) continue;
    r.told_held[vk] = true;
    Chord chord;
    chord.key = vk;
    log::Line("keys: %s was held already as the editor got the keyboard: not a press of it", ChordText(chord).c_str());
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
  for (size_t i = 0; i < keys.gui_count; ++i) {
    const int vk = keys.gui_vks[i];
    if (now[vk] == r.down[vk]) continue;
    if (now[vk] && KeptFromEditor(vk, ctrl, shift, alt, text_field)) continue;
    io.AddKeyEvent(keys.gui_keys[i], now[vk]);
  }
  // Characters, with a repeat of their own for a key held down. None while Ctrl is held
  // without Alt: those are shortcuts.
  const double seconds = Seconds();
  const bool typing = !ctrl || alt;
  for (size_t i = 0; i < keys.typing_count; ++i) {
    const int vk = keys.typing[i];
    if (!now[vk]) continue;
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

double Luma(const double c[3]) { return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]; }

bool CodingOf(DXGI_FORMAT format, FrameCoding* coding) {
  switch (format) {
    case DXGI_FORMAT_R10G10B10A2_UNORM: *coding = FrameCoding::kRgb10; return true;
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: *coding = FrameCoding::kRgba8; return true;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: *coding = FrameCoding::kBgra8; return true;
    default: return false;
  }
}

// How much a copy of the frame differs from one pixel to the next and from the frame compared before: only for who asks
// (Measure's `compare`), for it goes pixel by pixel.
void Compare(const uint8_t* data, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint, DXGI_FORMAT format, Stats* out) {
  const UINT width = footprint.Footprint.Width;
  const UINT height = footprint.Footprint.Height;
  double detail = 0;
  uint64_t count = 0;
  for (UINT y = 0; y < height; y += 2) {
    const uint8_t* row = data + static_cast<size_t>(y) * footprint.Footprint.RowPitch;
    for (UINT x = 0; x + 1 < width; x += 2, ++count) {
      double c[3] = {};
      double next[3] = {};
      Pixel(row, x, format, c);
      Pixel(row, x + 1, format, next);
      detail += std::fabs(Luma(c) - Luma(next));
    }
  }
  out->detail = count ? static_cast<float>(detail / static_cast<double>(count)) : 0.0f;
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
  if (!grid.empty() && g_last_width == width && g_last_height == height && g_last_grid.size() == grid.size()) {
    double change = 0;
    for (size_t i = 0; i < grid.size(); ++i) change += std::fabs(grid[i] - g_last_grid[i]);
    out->change = static_cast<float>(change / static_cast<double>(grid.size()));
  }
  g_last_grid = std::move(grid);
  g_last_width = width;
  g_last_height = height;
}

// Fused single-pass mean + RGB8/RGB16 conversion over the readback buffer, matching MeanOf / Rgb8Of / Rgb16Of bit-for-bit.
uint64_t ConvertAndMean(const FrameBytes& frame, float mean[3], uint8_t* out8, uint16_t* out16) {
  static const std::array<uint8_t, 1024> shade8 = [] {
    std::array<uint8_t, 1024> t{};
    for (uint32_t v = 0; v < 1024; ++v) t[v] = static_cast<uint8_t>(v / 1023.0 * 255.0 + 0.5);
    return t;
  }();
  static const std::array<uint16_t, 1024> shade16 = [] {
    std::array<uint16_t, 1024> t{};
    for (uint32_t v = 0; v < 1024; ++v) t[v] = Widen10(v);
    return t;
  }();
  uint64_t sum[3] = {};
  uint64_t count = 0;
  std::mutex mutex;
  const int red = frame.coding == FrameCoding::kBgra8 ? 2 : 0;
  const bool rgb10 = frame.coding == FrameCoding::kRgb10;
  OverRows(frame.height, [&](uint32_t first, uint32_t last) {
    uint64_t mine[3] = {}, n = 0;
    for (uint32_t y = first; y < last; ++y) {
      const uint8_t* row = frame.data + static_cast<size_t>(y) * frame.row_pitch;
      const bool sample_row = (y & 1u) == 0;
      const size_t row_off = static_cast<size_t>(y) * frame.width * 3;
      uint8_t* to8 = out8 ? out8 + row_off : nullptr;
      uint16_t* to16 = out16 ? out16 + row_off : nullptr;
      if (rgb10) {
        for (uint32_t x = 0; x < frame.width; ++x) {
          uint32_t v = 0;
          std::memcpy(&v, row + static_cast<size_t>(x) * 4, 4);
          const uint32_t r = v & 1023u;
          const uint32_t g = (v >> 10) & 1023u;
          const uint32_t b = (v >> 20) & 1023u;
          if (sample_row && (x & 1u) == 0 && x + 1 < frame.width) {
            mine[0] += r;
            mine[1] += g;
            mine[2] += b;
            ++n;
          }
          if (to8) {
            to8[0] = shade8[r];
            to8[1] = shade8[g];
            to8[2] = shade8[b];
            to8 += 3;
          }
          if (to16) {
            to16[0] = shade16[r];
            to16[1] = shade16[g];
            to16[2] = shade16[b];
            to16 += 3;
          }
        }
      } else {
        const uint8_t* p = row;
        for (uint32_t x = 0; x < frame.width; ++x, p += 4) {
          const uint8_t r = p[red];
          const uint8_t g = p[1];
          const uint8_t b = p[2 - red];
          if (sample_row && (x & 1u) == 0 && x + 1 < frame.width) {
            mine[0] += r;
            mine[1] += g;
            mine[2] += b;
            ++n;
          }
          if (to8) {
            to8[0] = r;
            to8[1] = g;
            to8[2] = b;
            to8 += 3;
          }
          if (to16) {
            to16[0] = Widen8(r);
            to16[1] = Widen8(g);
            to16[2] = Widen8(b);
            to16 += 3;
          }
        }
      }
    }
    std::lock_guard<std::mutex> lock(mutex);
    for (int i = 0; i < 3; ++i) sum[i] += mine[i];
    count += n;
  });
  const double whole = (rgb10 ? 1023.0 : 255.0) * static_cast<double>(count);
  for (int i = 0; i < 3; ++i) mean[i] = count ? static_cast<float>(static_cast<double>(sum[i]) / whole) : 0.0f;
  return count;
}

// Reads a copy of the frame: its mean colour and, where wanted, its pixels and how it compares.
bool ReadCopy(const uint8_t* data, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint, DXGI_FORMAT format, Stats* out,
              std::vector<uint8_t>* pixels, std::vector<uint16_t>* deep, std::string* error) {
  FrameBytes frame;
  frame.data = data;
  frame.row_pitch = footprint.Footprint.RowPitch;
  frame.width = footprint.Footprint.Width;
  frame.height = footprint.Footprint.Height;
  if (!CodingOf(format, &frame.coding)) {
    *error = "the picture's format " + std::to_string(static_cast<int>(format)) + " is not read";
    return false;
  }
  if (frame.width < 2 || frame.height == 0) {
    out->samples = 0;
    *error = "the picture is empty";
    return false;
  }
  if (!pixels && !deep) {
    out->samples = MeanOf(frame, out->mean);
  } else {
    const size_t values = static_cast<size_t>(frame.width) * frame.height * 3;
    if (pixels) pixels->resize(values);
    if (deep) deep->resize(values);
    out->samples = ConvertAndMean(frame, out->mean, pixels ? pixels->data() : nullptr, deep ? deep->data() : nullptr);
  }
  if (!out->samples) {
    *error = "the picture is empty";
    return false;
  }
  out->width = frame.width;
  out->height = frame.height;
  out->format = static_cast<uint32_t>(format);
  out->change = -1;
  if (g_measure_compare.load(std::memory_order_acquire)) Compare(data, footprint, format, out);
  return true;
}

// Copies the buffer (in COPY_SOURCE) to memory the processor can read, waits for it, and
// measures it. Runs on the presenting thread, once for each measurement asked for.
bool MeasureBuffer(Renderer& r, ID3D12Resource* buffer, FrameSlot& slot, Stats* out, std::vector<uint8_t>* pixels,
                   std::vector<uint16_t>* deep, std::string* error, DepthStats* depth = nullptr,
                   D3D12_RESOURCE_STATES rest = D3D12_RESOURCE_STATE_PRESENT) {
  const D3D12_RESOURCE_DESC desc = buffer->GetDesc();
  if (depth) rest = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
  // The depth's own numbers go out as they are, a float in two of the 16-bit values.
  if (depth && !RunWork([&] {
        const size_t count = static_cast<size_t>(depth->width) * depth->height;
        if (pixels) pixels->resize(count * 3);
        if (deep) deep->resize(count * 2);
      })) {
    *error = kNoMemory;
    return false;
  }
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
  UINT64 total = 0;
  r.device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
  // The last read's memory again: a video reads thousands of pictures of one size.
  if (r.readback_size < total) {
    Release(r.readback);
    r.readback_size = 0;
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
    if (FAILED(r.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bytes, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                 IID_PPV_ARGS(&r.readback)))) {
      r.readback = nullptr;
      *error = "Direct3D 12 gives no memory to read the picture back into";
      return false;
    }
    r.readback_size = total;
    g_readback_kept.store(true, std::memory_order_relaxed);
  }
  r.readback_used = GetTickCount64();
  ID3D12Resource* const readback = r.readback;
  bool ok = false, given = false;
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
      given = true;
      ok = Drain(r);
      slot.fence_value = r.fence_value;
    }
  }
  if (given && !ok) {
    // The card still copies into it, with the commands of this slot.
    slot.busy_until = r.fence_value;
    ReleaseLater(r, readback);
    r.readback = nullptr;
    r.readback_size = 0;
    *error = kCardStood;
    return false;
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
        depth->min = 1;
        depth->max = 0;
        size_t zeros = 0, ones = 0, valid = 0;
        for (UINT y = 0; y < depth->height; ++y) {
          const auto* row = reinterpret_cast<const float*>(static_cast<const uint8_t*>(mapped) + y * footprint.Footprint.RowPitch);
          if (deep) std::memcpy(deep->data() + static_cast<size_t>(y) * depth->width * 2, row, depth->width * sizeof(float));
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
        // One depth all over is a buffer nothing was drawn in yet, but to whoever wants its numbers it is the sky.
        ok = valid == count && (deep || depth->max > depth->min);
        if (!ok) *error = "Empty or invalid depth frame.";
      } else if (!RunWork([&] {
                   ok = ReadCopy(static_cast<const uint8_t*>(mapped), footprint, desc.Format, out, pixels, deep, error);
                 })) {
        ok = false;
        *error = kNoMemory;
      }
      const D3D12_RANGE none{0, 0};
      readback->Unmap(0, &none);
    }
  }
  return ok;
}

// The memory of the reads, tens of megabytes in 4K, is let go once nothing has been read for a while.
void ReleaseIdleReadback(Renderer& r) {
  constexpr ULONGLONG kIdleMs = 5000;
  if (!r.readback || GetTickCount64() - r.readback_used < kIdleMs) return;
  Release(r.readback);
  r.readback_size = 0;
  g_readback_kept.store(false, std::memory_order_relaxed);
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
  scene_depth::UpdateBarriersFastSkip();
  g_measure_done.notify_all();
}

// Measures the buffer as it is now and hands the result to the command waiting for it.
// `rest`: the state the buffer is in, and is left in.
void TakeMeasure(Renderer& r, ID3D12Resource* buffer, FrameSlot& slot, D3D12_RESOURCE_STATES rest = D3D12_RESOURCE_STATE_PRESENT) {
  Stats stats;
  std::string error;
  std::vector<uint8_t> pixels;
  std::vector<uint16_t> deep;
  {
    // The asker's own memory, of the last picture's size most of the time.
    std::lock_guard<std::mutex> lock(g_measure_mutex);
    pixels.swap(g_measure_pixels);
    deep.swap(g_measure_deep_pixels);
  }
  const bool keep = g_measure_keep.load(std::memory_order_acquire);
  const bool want_deep = g_measure_deep.load(std::memory_order_acquire);
  const uint64_t ticks = script_tick::Get().ticks;
  const bool ok = MeasureBuffer(r, buffer, slot, &stats, keep ? &pixels : nullptr, want_deep ? &deep : nullptr, &error, nullptr, rest);
  stats.ticks = ticks;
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

// --- the picture without ReShade's menu and texts -------------------------------------------

// The texture the picture is kept in, of the back buffer's size and format. False when there can be none: with several
// samples, or without an alpha channel, ReShade draws into a picture of its own first.
bool EnsureClean(Renderer& r, const D3D12_RESOURCE_DESC& desc) {
  if (r.clean_width == desc.Width && r.clean_height == desc.Height && r.clean_format == desc.Format) return r.clean != nullptr;
  if (r.clean) {
    if (!Drain(r)) return false;
    Release(r.clean);
  }
  r.clean_width = desc.Width;
  r.clean_height = desc.Height;
  r.clean_format = desc.Format;
  if (desc.SampleDesc.Count != 1 || desc.Format == DXGI_FORMAT_B8G8R8X8_UNORM) return false;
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
  if (FAILED(r.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                               IID_PPV_ARGS(&r.clean)))) {
    r.clean = nullptr;
    log::Line("ReShade: the graphics card has no room for a copy of the picture: its menu and texts stay in it");
    return false;
  }
  return true;
}

// ReShade is about to draw its effects or has drawn them, on the presenting thread and before the real present call: the
// picture is copied on its own list, which it gives to the same queue before that call. The back buffer is its target there.
bool CopyClean(uintptr_t swap_chain, ID3D12GraphicsCommandList* list) {
  const std::unique_lock<std::mutex> lock(g_draw, std::try_to_lock);
  Renderer& r = g_renderer;
  if (!lock.owns_lock() || !r.clean || r.swap_chain != swap_chain) return false;
  IDXGISwapChain3* swap = nullptr;
  if (FAILED(reinterpret_cast<IUnknown*>(swap_chain)->QueryInterface(IID_PPV_ARGS(&swap)))) return false;
  ID3D12Resource* buffer = nullptr;
  const bool got = SUCCEEDED(swap->GetBuffer(swap->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&buffer)));
  swap->Release();
  if (!got) return false;
  const D3D12_RESOURCE_DESC desc = buffer->GetDesc();
  const bool fits = desc.Width == r.clean_width && desc.Height == r.clean_height && desc.Format == r.clean_format;
  if (fits) {
    Transition(list, buffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyResource(r.clean, buffer);
    Transition(list, buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
  }
  buffer->Release();   // the swap chain keeps it
  return fits;
}

bool KeepClean(uintptr_t swap_chain, ID3D12GraphicsCommandList* list, bool* wanted) {
  if (g_closing.load(std::memory_order_acquire) || g_broken.load(std::memory_order_acquire)) return false;
  if (g_games_told.kept) return false;   // the one before the effects is wanted this time, and is in there
  *wanted = (g_measure_wanted.load(std::memory_order_acquire) && !g_measure_depth.load(std::memory_order_acquire)) ||
            frame_burst::Wanted() || (g_visible.load(std::memory_order_acquire) && !reshade::MenuOpen());
  return *wanted && list && CopyClean(swap_chain, list);
}

// Its effects come now. The game's own picture is asked for: it is kept as it is before them.
void KeepGames(uintptr_t swap_chain, ID3D12GraphicsCommandList* list) {
  g_games_told = {};
  if (g_closing.load(std::memory_order_acquire) || g_broken.load(std::memory_order_acquire) || !list) return;
  g_games_told.not_asked = !g_measure_wanted.load(std::memory_order_acquire) || !g_measure_plain.load(std::memory_order_acquire);
  if (g_games_told.not_asked || frame_burst::Wanted()) return;
  g_games_told.kept = CopyClean(swap_chain, list);
}

bool DrawFrame(IDXGISwapChain* swap) {
  // Pair the view with this back buffer before fence waits, readback and editor work.
  static_assert(kMaxBuffers <= OverlayPass::kSlots);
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
  ReleaseLate(r);
  ReleaseIdleReadback(r);
  HarvestScrubCapture(r, slot);
  if (FAILED(swap->GetBuffer(index, IID_PPV_ARGS(&r.back_buffer)))) return false;
  ID3D12Resource* const buffer = r.back_buffer;
  const D3D12_RESOURCE_DESC buffer_desc = buffer->GetDesc();

  // ReShade's menu is open and nobody reads this picture: it stays as it is, the menu over it.
  const bool reading = g_measure_wanted.load(std::memory_order_acquire);   // one asked for from here on has the next picture
  const bool want_burst = frame_burst::Wanted();
  const bool as_is = g_reshade.menu && !reading && !want_burst;
  // Not read. One asked for since ReShade's effects has the next picture too: this one was not copied for it.
  // The game's own, from before ReShade's effects, is read from its copy: this picture keeps the effects and the look.
  // One asked for while they were drawn has the next picture.
  const bool wants_games = reading && g_measure_plain.load(std::memory_order_acquire);
  const bool games_own = g_games_own.kept && wants_games;
  // Read from its copy, it has ReShade's menu and texts in it: the editor's monitor keeps the picture before.
  const bool not_clean = games_own && g_reshade.uncopied;
  bool held = as_is || (!games_own && (g_reshade.waits || (reading && g_reshade.uncopied) || (g_games_own.not_asked && wants_games)));
  bool want_clean = false;
  if (g_reshade.tells) {
    EnsureClean(r, buffer_desc);   // for the pictures from the next one on
    if (g_reshade.copied && !as_is) {
      if (r.clean) want_clean = true;
      else held = true;
    }
  }

  // The grade first of all (core/grade.h): whatever looks at the game's frame after this sees it graded.
  bool look_comes = false;   // later: this frame is not read, and no picture of it kept
  const bool plain = !games_own && wants_games;
  // The overlays go over the graded frame. Their pipeline is asked for as soon as the film has any.
  OverlayPicture over;
  bool overlays_come = false;
  const bool overlays_held = !plain && !as_is && g_overlays_held.load(std::memory_order_acquire);
  if (overlays_held) {
    const DXGI_FORMAT format = buffer_desc.Format;
    if (GradeFormat(format)) r.overlays.Ask(r.device, format);
    else r.overlays.Fail("the picture's format (" + std::to_string(static_cast<unsigned>(format)) + ") is not one they are drawn on");
    std::lock_guard<std::mutex> lock(g_grade_mutex);
    over.layers = g_overlays;
  }
  if (!over.empty() && !r.overlays.Ready()) {
    overlays_come = r.overlays.Coming();
    over = OverlayPicture();
  }
  g_focus_in_picture = false;
  const bool want_grade = !plain && !as_is && (g_grade_active.load(std::memory_order_acquire) ||
                                               (scene_depth::requested.load() && scene_depth::Available()));
  Grade grade;
  std::vector<SmokeSprite> smoke;
  int phone_seconds = -1;
  double export_time = -1;
  uint64_t light_key = 0;
  bool grade_portrait = false;
  GradePlan grade_plan;
  if (want_grade) {
    Trails trails;
    {
      std::lock_guard<std::mutex> lock(g_grade_mutex);
      grade = g_grade;
      g_smoke.Seen(static_cast<uint64_t>(MomentInPicture()), &trails);
      phone_seconds = g_phone_seconds;
      export_time = g_export_time;
      light_key = g_light_key;
      grade_portrait = g_portrait;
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
    if (!PrepareGrade(r, buffer, slot, index, grade, light_key, &grade_plan)) {
      look_comes = r.pipelines.Coming();
    }
  }
  // Prepare the overlay source texture (and RTV for direct Grade -> Overlays ping-pong) before opening the command list.
  ID3D12Resource* overlay_target = nullptr;
  D3D12_CPU_DESCRIPTOR_HANDLE overlay_rtv{};
  if (!over.empty()) {
    bool overlay_ready = false;
    const uint32_t fault = Guarded([&] {
      if (!r.overlays.Fits(buffer_desc) && !Drain(r)) return;
      if (grade_plan.ready) {
        overlay_target = r.overlays.SourceTarget(r.device, static_cast<UINT>(buffer_desc.Width), buffer_desc.Height, &overlay_rtv);
        if (!overlay_target) {
          r.overlays.Fail("the graphics card has no room for them");
          return;
        }
      }
      overlay_ready = true;
    });
    if (fault) r.overlays.Fail("drawing them faulted");
    if (!overlay_ready) {
      over = OverlayPicture();
      overlay_target = nullptr;
    }
  }

  // Consolidate PutClean + Grade + Overlays + ImGui into a single command list and single ExecuteCommandLists submit on
  // live frames. When readback, burst capture, hidden editor, or ReShade menu requires flushing before ImGui, record the
  // pre-editor passes on slot.grade_allocator so slot.allocator stays free for MeasureBuffer / ImGui.
  const bool visible_now = g_visible.load(std::memory_order_acquire);
  const bool split_before_imgui = reading || want_burst || !visible_now || g_reshade.menu ||
                                  (r.fence->GetCompletedValue() < slot.busy_until);
  bool list_open = false;
  bool grade_recorded = false;
  bool flushed_main_alloc = false;
  D3D12_RESOURCE_STATES buffer_state = D3D12_RESOURCE_STATE_PRESENT;
  ID3D12CommandAllocator* pre_alloc = nullptr;

  const auto flush_list = [&]() -> bool {
    if (!list_open) return true;
    if (buffer_state != D3D12_RESOURCE_STATE_PRESENT) {
      Transition(r.list, buffer, buffer_state, D3D12_RESOURCE_STATE_PRESENT);
      buffer_state = D3D12_RESOURCE_STATE_PRESENT;
    }
    list_open = false;
    if (FAILED(r.list->Close())) {
      if (grade_plan.lut_upload) r.lut.Lost();
      grade_recorded = false;
      return false;
    }
    if (grade_recorded) {
      CommitGrade(r, slot, grade_plan);
      grade_recorded = false;
    }
    ID3D12CommandList* lists[] = {r.list};
    r.queue->ExecuteCommandLists(1, lists);
    ++r.fence_value;
    r.queue->Signal(r.fence, r.fence_value);
    slot.fence_value = r.fence_value;
    if (pre_alloc == slot.allocator) flushed_main_alloc = true;
    return true;
  };

  if (want_clean || grade_plan.ready || !over.empty()) {
    if (split_before_imgui) {
      if (!slot.grade_allocator) {
        r.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&slot.grade_allocator));
      }
      pre_alloc = slot.grade_allocator;
    } else {
      pre_alloc = slot.allocator;
    }
    if (pre_alloc && SUCCEEDED(pre_alloc->Reset()) && SUCCEEDED(r.list->Reset(pre_alloc, nullptr))) {
      list_open = true;
    } else {
      if (want_clean) held = true;
      if (grade_plan.ready) look_comes = r.pipelines.Coming();
    }
  }

  bool graded_in_overlay = false;
  if (list_open) {
    if (grade_plan.ready) {
      RecordGrade(r, buffer, &buffer_state, slot, index, grade, smoke, phone_seconds, !over.empty(), grade_portrait,
                  export_time, want_clean, overlay_target, overlay_rtv, &grade_plan);
      grade_recorded = true;
      graded_in_overlay = overlay_target != nullptr;
      g_graded.fetch_add(1, std::memory_order_relaxed);
      GradeProblem("");
      look_comes = r.blurs_twice;
      over.portrait = grade_portrait;
      over.phone_seconds = phone_seconds;
      over.zoom = r.phone_zoom;
      over.badge = r.phone_badge;
    } else if (want_clean) {
      Transition2(r.list, r.clean, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE,
                  buffer, buffer_state, D3D12_RESOURCE_STATE_COPY_DEST);
      r.list->CopyResource(buffer, r.clean);
      Transition(r.list, r.clean, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
      buffer_state = D3D12_RESOURCE_STATE_COPY_DEST;
    }
    if (!over.empty()) {
      bool overlay_ok = false;
      const uint32_t fault = Guarded([&] {
        overlay_ok = r.overlays.RecordOn(r.device, r.list, buffer, buffer_state, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                         graded_in_overlay, index, over);
      });
      if (fault) {
        r.overlays.Fail("drawing them faulted");
        overlay_ok = false;
      }
      if (overlay_ok) {
        buffer_state = D3D12_RESOURCE_STATE_RENDER_TARGET;
        graded_in_overlay = false;
      } else if (graded_in_overlay && overlay_target) {
        // Fallback: copy the graded image from overlay_target into the backbuffer if overlays failed after grading.
        Transition2(r.list, overlay_target, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE,
                    buffer, buffer_state, D3D12_RESOURCE_STATE_COPY_DEST);
        r.list->CopyResource(buffer, overlay_target);
        Transition(r.list, overlay_target, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        buffer_state = D3D12_RESOURCE_STATE_COPY_DEST;
        graded_in_overlay = false;
      }
    }
  }
  if (overlays_held) SayOverlaysProblem(r.overlays.problem());
  if (overlays_come || held) look_comes = true;
  if (look_comes) g_without_look.fetch_add(1, std::memory_order_relaxed);

  const bool burst_now = want_burst || frame_burst::Wanted();
  if (list_open && (split_before_imgui || burst_now || !g_visible.load(std::memory_order_acquire) || g_reshade.menu)) {
    flush_list();
  }
  if (burst_now) frame_burst::Take(r.device, r.queue, buffer, PresentCount());
  // A measurement goes first: it reads the game's frame alone. One asked for with the editor
  // in it waits until the editor has been drawn (when the editor is up at all).
  const bool measure = !games_own && reading && (!look_comes || g_measure_depth.load()) &&
                       plain == g_measure_plain.load(std::memory_order_acquire);
  const bool after_editor = measure && !g_reshade.menu && g_measure_editor.load(std::memory_order_acquire) &&
                            g_visible.load(std::memory_order_acquire);
  bool measured_drained = false;
  if (games_own) {
    // Whoever asked may have given up, and somebody else have asked for something else since.
    if (r.clean && g_measure_wanted.load(std::memory_order_acquire) && g_measure_plain.load(std::memory_order_acquire)) {
      TakeMeasure(r, r.clean, slot, D3D12_RESOURCE_STATE_COPY_DEST);
      measured_drained = true;
    }
  } else if (measure && g_measure_depth.load()) {
    // The copy is held on to for the reading, not its lock: the game's thread that records it would wait for the card.
    ID3D12Resource* copy = nullptr;
    {
      std::lock_guard<std::mutex> depth_lock(scene_depth::mutex);
      if (scene_depth::texture && scene_depth::recorded != scene_depth::consumed &&
          scene_depth::last_copy.load() >= scene_depth::measure_after.load()) {
        scene_depth::consumed = scene_depth::recorded;
        g_depth_stats = scene_depth::snapshot;
        copy = scene_depth::texture;
        copy->AddRef();
      }
    }
    if (copy) {
      Stats stats;
      std::vector<uint8_t> pixels;
      std::vector<uint16_t> raw;
      std::string error;
      const bool ok = MeasureBuffer(r, copy, slot, &stats, g_measure_keep.load() ? &pixels : nullptr,
                                    g_measure_deep.load() ? &raw : nullptr, &error, &g_depth_stats);
      measured_drained = ok;
      if (r.fence->GetCompletedValue() >= slot.busy_until) copy->Release();
      else ReleaseLater(r, copy);
      FinishMeasure(ok, stats, std::move(pixels), error, std::move(raw));
    }
  } else if (measure && !after_editor) {
    TakeMeasure(r, buffer, slot);
    measured_drained = true;
  }
  if (!g_visible.load(std::memory_order_acquire) || g_reshade.menu) {
    flush_list();
    if (g_reshade.menu && g_visible.load(std::memory_order_acquire)) StandAside(r);
    Release(r.back_buffer);
    return true;
  }
  if (r.fence->GetCompletedValue() < slot.busy_until) {   // the editor's commands would be written over running ones
    flush_list();
    Release(r.back_buffer);
    return false;
  }

  LARGE_INTEGER now{};
  QueryPerformanceCounter(&now);
  const float dt = static_cast<float>(now.QuadPart - r.last_time.QuadPart) / static_cast<float>(CountsPerSecond());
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
  ComeBack(r);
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
    args.recording_count = free_camera::CountLeft();
    args.recording_seconds = args.recording_count > 0 ? 0.0 : record::Get().elapsed;
    args.recording_note = director::PathNote(args.recording_count, args.recording_seconds);
    if (args.recording_note.empty()) args.recording_note = body_capture::Note();
    if (args.recording_note.empty()) args.recording_note = population::Note(args.recording_seconds);
    args.recording_stop = StopKey();
  }
  args.picture_aspect = r.height ? static_cast<float>(r.width) / static_cast<float>(r.height) : 16.0f / 9.0f;
  args.portraits = r.portraits ? PortraitsId(r) : nullptr;
  args.vehicle_previews = r.vehicle_previews ? VehiclePreviewsId(r) : nullptr;
  args.ram_preview = r.texture_heap ? BlocksId(r, kPreviewBlocks) : nullptr;
  args.stills = r.texture_heap ? BlocksId(r, kStillsBlocks) : nullptr;
  args.marks_pass = picture && MarksReady(r) ? DrawMarks : nullptr;
  if (taking && !shown) {
    // The take's timer and the key that ends it, over the game's frame.
    ui::DrawRecordBadge(r.fonts, args.width, args.height, r.scale, args.recording_seconds, args.recording_stop,
                        args.recording_note, args.recording_count);
  } else if (const uint32_t fault = director::Frame(r.fonts, args)) {
    // Nothing of this frame is drawn; the game's frame goes out as it is, and is let go.
    flush_list();
    EditorFaulted(fault);
    if (after_editor) FinishMeasure(false, Stats{}, {}, "the editor faulted in that frame");
    Release(r.back_buffer);
    return false;
  }
  if (!taking) {
    const auto mode = static_cast<PointerMode>(g_pointer_mode.load());
    native_cursor::Want(mode == PointerMode::Flying ? ImGuiMouseCursor_None :
                        mode == PointerMode::Away ? ImGuiMouseCursor_Arrow : ImGui::GetMouseCursor());
  }
  if (not_clean) retain_picture = true;
  if (look_comes || not_clean) r.path_frames.Drop();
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
  if (!taking && scrub_req.want && picture && !look_comes && !retain_picture && args.picture &&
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
  if (!list_open) {
    ID3D12CommandAllocator* ui_alloc = slot.allocator;
    if (flushed_main_alloc && !measured_drained) {
      if (!slot.grade_allocator) {
        r.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&slot.grade_allocator));
      }
      ui_alloc = slot.grade_allocator;
    }
    if (ui_alloc && SUCCEEDED(ui_alloc->Reset()) && SUCCEEDED(r.list->Reset(ui_alloc, nullptr))) {
      list_open = true;
      buffer_state = D3D12_RESOURCE_STATE_PRESENT;
    }
  }
  if (list_open) {
    const D3D12_CPU_DESCRIPTOR_HANDLE target = SlotTarget(r, slot, index, buffer);
    r.back_target = target;
    // A soldier's portrait or vehicle preview new to its sheet goes in first, one each per frame.
    portrait = UploadPortrait(r, index);
    vehicle_preview = UploadVehiclePreview(r, index);
    for (const Blocks which : {kPreviewBlocks, kStillsBlocks}) UploadBlocks(r, which, index);
    // A frame that is being presented is in the PRESENT state, and has to be again after.
    // The game's picture is copied out first, for the editor's monitor.
    if (picture && (!retain_picture || !r.picture_ready)) {
      Transition(r.list, buffer, buffer_state, D3D12_RESOURCE_STATE_COPY_SOURCE);
      r.list->CopyResource(r.picture, buffer);
      r.picture_ready = true;
      Transition2(r.list, r.picture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                  buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    } else if (picture) {
      Transition2(r.list, r.picture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                  buffer, buffer_state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    } else {
      Transition(r.list, buffer, buffer_state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    buffer_state = D3D12_RESOURCE_STATE_RENDER_TARGET;
    r.list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    r.list->SetDescriptorHeaps(1, &r.texture_heap);
    const int64_t recording = Now();
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), r.list);
    r.scrub_active_slot = nullptr;
    scene_depth::UpdateBarriersFastSkip();
    render_ms += Milliseconds(recording, Now());
    if (picture) {
      Transition2(r.list, buffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT,
                  r.picture, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
      buffer_state = D3D12_RESOURCE_STATE_PRESENT;
    }
    if (flush_list()) {
      drawn = true;
      if (capture_armed) {
        slot.scrub_meta = capture_meta;
        slot.scrub_pending = true;
      }
    }
  }
  if (!drawn) {
    if (portrait) ForgetPortraitUploads();
    if (vehicle_preview) ForgetVehiclePreviewUploads();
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
  Release(r.back_buffer);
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
    const uint32_t format = static_cast<uint32_t>(desc.BufferDesc.Format);
    // Windows is only asked when it matters: an ordinary picture has eight bits.
    const bool hdr = IsHdrPicture(format, -1) && IsHdrPicture(format, ScreenShowsHdr(swap));
    if (g_hdr.exchange(hdr) != hdr) log::Line("the game's picture %s for an HDR screen (format %u)", hdr ? "is" : "is no longer", format);
    // Asked for now, so that they are there by the time a look is put on.
    if (GradeFormat(desc.BufferDesc.Format) && EnsureGradeRoot(r)) r.pipelines.Ask(r.device, r.grade_root, desc.BufferDesc.Format);
  }
  r.last_present = now;
  if (r.width != desc.BufferDesc.Width || r.height != desc.BufferDesc.Height) {
    for (FrameSlot& slot : r.slots) slot.rtv_resource = nullptr;
  }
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

// After a fault. On its own for the same reason.
void LetGoOfBackBuffer() {
  __try {
    Release(g_renderer.back_buffer);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
}

ShownFrame::Moment MomentNow() {
  const uint64_t at_tick = game_clock::FrameOfTick();
  LARGE_INTEGER now{};
  QueryPerformanceCounter(&now);
  return {at_tick, std::max<uint64_t>(at_tick, game_clock::FramesNow()),
          static_cast<double>(now.QuadPart) * 1000.0 / static_cast<double>(CountsPerSecond())};
}

bool GamePresentation(IDXGISwapChain* swap) {
  if (game_image::Layout() == HostLayout::Default) return true;
  DXGI_SWAP_CHAIN_DESC desc{};
  if (FAILED(swap->GetDesc(&desc)) || !desc.OutputWindow ||
      reinterpret_cast<uintptr_t>(desc.OutputWindow) != game_window::Handle()) return false;
  ID3D12Device* device = nullptr;
  if (FAILED(swap->GetDevice(IID_PPV_ARGS(&device)))) return false;
  device->Release();
  return true;
}

void OnFrame(IDXGISwapChain* swap) {
  // Keep HUD tracking, capture and editor drawing on the same game chain.
  if (!GamePresentation(swap)) return;
  g_presents.fetch_add(1, std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> shown(g_shown_mutex);
    g_picture_moment.store(g_shown_frame.Present(MomentNow(), g_host_thread.load() == GetCurrentThreadId()), std::memory_order_release);
    g_pictures_each.store(g_shown_frame.each(), std::memory_order_relaxed);
    g_by_host.store(g_shown_frame.by_host(), std::memory_order_relaxed);
  }
  g_thread.store(GetCurrentThreadId(), std::memory_order_relaxed);
  if (reshade::Loaded()) g_reshade = reshade::Presents(&KeepClean, &KeepGames);
  g_games_own = std::exchange(g_games_told, {});
  interface_layer::Presents(swap, g_visible.load(std::memory_order_acquire), fly::CameraOn());
  scene_depth::UpdateBarriersFastSkip();
  // The memory of a read made while the editor is hidden is let go too: nothing is drawn then that would.
  if (!g_visible.load(std::memory_order_acquire) && g_readback_kept.load(std::memory_order_relaxed)) {
    std::unique_lock<std::mutex> idle(g_draw, std::try_to_lock);
    if (idle.owns_lock() && !g_closing.load(std::memory_order_acquire) && !g_broken.load(std::memory_order_acquire)) ReleaseIdleReadback(g_renderer);
  }
  // Hidden, a frame costs the few lines above, unless the picture is to be measured.
  if ((!g_visible.load(std::memory_order_acquire) && !g_measure_wanted.load(std::memory_order_acquire) && !frame_burst::Wanted()) ||
      g_closing.load(std::memory_order_acquire) || g_broken.load(std::memory_order_acquire)) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_draw);
  if (g_closing.load(std::memory_order_acquire) || g_broken.load(std::memory_order_acquire)) return;
  DWORD fault = 0;
  if (!GuardedFrame(swap, &fault)) {
    // Whatever state that left behind is not touched again: no more frames, and nothing of
    // it is taken apart on the way out. But for the game's own buffer, which it needs back.
    g_broken.store(true, std::memory_order_release);
    LetGoOfBackBuffer();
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
  const bool ready = g_hooked.load(std::memory_order_acquire);
  const bool outer = ready && EnterThread();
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
  const bool ready = g_hooked.load(std::memory_order_acquire);
  const bool outer = ready && EnterThread();
  if (outer && !(flags & DXGI_PRESENT_TEST)) OnFrame(swap);
  const HRESULT result = g_present1_hook.Original<Present1Fn>()(swap, sync, flags, parameters);
  if (outer) LeaveThread();
  return result;
}

// The host's own present call, Streamline's: the frame is counted before Streamline shows any picture of it. Without frame
// generation that call presents the picture itself; with it another thread does, a little later.
bool HostEnters(UINT flags) {
  const uint32_t thread = GetCurrentThreadId();
  if ((flags & DXGI_PRESENT_TEST) || g_host_thread.load() == thread || InPresent()) return false;
  std::lock_guard<std::mutex> lock(g_shown_mutex);
  g_shown_frame.HostPresents(MomentNow());
  g_host_thread.store(thread);
  return true;
}

HRESULT STDMETHODCALLTYPE OnHostPresent(IDXGISwapChain* swap, UINT sync, UINT flags) {
  Inside inside;
  const auto admitted = g_host_hook.Rundown().TryEnter();
  if (!admitted) {
    WaitForOwnBytes();
    return reinterpret_cast<PresentFn>(g_host_target)(swap, sync, flags);
  }
  const bool outer = g_hooked.load(std::memory_order_acquire) && GamePresentation(swap) && HostEnters(flags);
  const HRESULT result = g_host_hook.Original<PresentFn>()(swap, sync, flags);
  if (outer) g_host_thread.store(0);
  return result;
}

HRESULT STDMETHODCALLTYPE OnHostPresent1(IDXGISwapChain1* swap, UINT sync, UINT flags,
                                         const DXGI_PRESENT_PARAMETERS* parameters) {
  Inside inside;
  const auto admitted = g_host1_hook.Rundown().TryEnter();
  if (!admitted) {
    WaitForOwnBytes();
    return reinterpret_cast<Present1Fn>(g_host1_target)(swap, sync, flags, parameters);
  }
  const bool outer = g_hooked.load(std::memory_order_acquire) && HostEnters(flags);
  const HRESULT result = g_host1_hook.Original<Present1Fn>()(swap, sync, flags, parameters);
  if (outer) g_host_thread.store(0);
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
  if (const BarriersFn skip = barriers_fast_skip.load(std::memory_order_relaxed)) {
    skip(list, count, barriers);
    return;
  }
  Inside inside;
  const auto admitted = barriers_hook.Rundown().TryEnter();
  if (!admitted) {
    WaitForOwnBytes();
    return barriers_fn(list, count, barriers);
  }
  const auto call = barriers_hook.Original<BarriersFn>();
  call(list, count, barriers);
  interface_layer::Barriers(list, count, barriers);
  if (!Wanted() || !barriers) return;
  const bool motion = scene_motion::Wanted();
  for (UINT i = 0; i < count; ++i) {
    const auto& group = barriers[i];
    if (group.Type != D3D12_BARRIER_TYPE_TEXTURE) continue;
    for (UINT j = 0; j < group.NumBarriers; ++j) {
      const auto& b = group.pTextureBarriers[j];
      if (motion && b.pResource && b.LayoutBefore != D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE) {
        const auto d = b.pResource->GetDesc();
        if (scene_motion::Fits(d)) scene_motion::Capture(list, b, d, call);
        continue;
      }
      if (b.LayoutBefore != D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE ||
          b.LayoutAfter != D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ ||
          b.SyncAfter == D3D12_BARRIER_SYNC_SPLIT || b.Subresources.FirstPlane ||
          b.Flags || !b.pResource || list->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) continue;
      const auto d = b.pResource->GetDesc();
      if (d.Format != DXGI_FORMAT_R32G8X24_TYPELESS || d.MipLevels != 1 || d.DepthOrArraySize != 1 ||
          d.SampleDesc.Count != 1 || d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
          !PictureShapeTaken(g_width.load(), g_height.load()) || !RenderedFor(d.Width, d.Height, g_width.load(), g_height.load())) continue;
      if (!DepthSizeTaken(d.Width, d.Height)) {
        if (DepthTooSmall(d.Width, d.Height)) NoteSmall(static_cast<uint32_t>(d.Width), d.Height);
        continue;
      }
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
  barriers_trampoline = barriers_hook.Original<BarriersFn>();
  enabled.store(true, std::memory_order_release);
  UpdateBarriersFastSkip();
  return true;
}
}  // namespace scene_depth

bool InstallHooks(std::string* error) {
  if (script_tick::GameStarts()) {   // FindPresentCalls makes a device
    *error = kGameStillStarts;
    return false;
  }
  reshade::Look();
  PresentCalls calls;
  if (!FindPresentCalls(&calls, error)) return false;
  if (reshade::Loaded()) {
    log::Line(calls.in_reshade ? "%s: the real present call behind it was not found: its effects come over the editor, and stills and videos are without them"
                               : "%s: drawing on the real swap chain behind it, after its effects: stills and videos have them",
              reshade::Name().c_str());
    if (calls.in_reshade) reshade::DrawnBefore();
  }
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
  // Only the marks' place over a generated picture hangs on these: without them it is less exact, and that is all.
  g_host_target = calls.host_present;
  g_host1_target = calls.host_present1;
  std::string uncounted;
  if (g_host_target && !InstallOne(&g_host_hook, "Streamline's Present", g_host_target, &OnHostPresent, &uncounted)) {
    log::Line("interface: %s", uncounted.c_str());
  }
  if (g_host1_target && g_host1_target != g_host_target &&
      !InstallOne(&g_host1_hook, "Streamline's Present1", g_host1_target, &OnHostPresent1, &uncounted)) {
    log::Line("interface: %s", uncounted.c_str());
  }
  if (!switched_off::Is(SwitchedPart::Hud)) interface_layer::Start(calls.older_barrier);
  if (!scene_depth::enabled.load()) {
    std::string problem;
    log::Off(health::part::kDepth, scene_depth::Start(&problem) ? std::string() : problem);
  }
  g_hooked.store(true, std::memory_order_release);
  return true;
}

}  // namespace

bool InPresent() { return g_tls != TLS_OUT_OF_INDEXES && TlsGetValue(g_tls) != nullptr; }

bool Prepare(std::string* error) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_hooked.load(std::memory_order_acquire)) return true;
  if (g_closing.load()) {
    *error = "the interface is being taken out";
    return false;
  }
  if (!InstallHooks(error)) {
    if (!script_tick::GameStarts()) SetProblem(*error);   // else it is only too early
    return false;
  }
  return true;
}

bool Show(bool visible, std::string* error) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (visible && !g_hooked.load(std::memory_order_acquire)) {
    if (g_closing.load()) {
      *error = "the interface is being taken out";
      return false;
    }
    if (!InstallHooks(error)) {
      if (!script_tick::GameStarts()) SetProblem(*error);   // else it is only too early
      return false;
    }
  }
  if (visible && !scene_depth::enabled.load()) {
    std::string problem;
    log::Off(health::part::kDepth, scene_depth::Start(&problem) ? std::string() : problem);
  }
  if (visible != g_visible.load()) log::Line(visible ? "interface: shown" : "interface: hidden");
  if (visible && !g_visible.load()) {
    g_showings.fetch_add(1, std::memory_order_acq_rel);
    fly::TakeTaps();   // pressed while it was hidden: not the editor's
  }
  if (!visible) g_pointer_mode.store(static_cast<int>(PointerMode::Away));
  g_visible.store(visible, std::memory_order_release);
  scene_depth::UpdateBarriersFastSkip();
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

// Until `done`: 3 s, and for as long as the frames go out without their look, which nobody reads (at most a minute).
template <class Done>
bool AwaitMeasure(std::unique_lock<std::mutex>& lock, Done done) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::minutes(1);
  for (;;) {
    const uint64_t without = g_without_look.load();
    if (g_measure_done.wait_for(lock, std::chrono::milliseconds(3000), done)) return true;
    if (g_without_look.load() == without || std::chrono::steady_clock::now() > end) return false;
  }
}

bool MeasureNext(Stats* out, std::string* error, std::vector<uint8_t>* pixels, bool with_editor, bool depth,
                 std::vector<uint16_t>* deep = nullptr, DepthStats* result = nullptr, bool plain = false, bool compare = false) {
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
  if (!AwaitMeasure(lock, [] { return g_measure_phase == 0; })) {
    *error = "a measurement is under way";
    return false;
  }
  // A reason of its own, for another try will not do: with the drawing off no frame is ever read again.
  constexpr char kSwitchedOff[] = "the editor's drawing was switched off after a fault: start the game again";
  if (g_broken.load(std::memory_order_acquire)) {
    *error = kSwitchedOff;
    g_measure_done.notify_all();
    return false;
  }
  g_measure_phase = 1;
  g_measure_pixels = pixels ? std::move(*pixels) : std::vector<uint8_t>{};
  g_measure_deep_pixels = deep ? std::move(*deep) : std::vector<uint16_t>{};
  g_measure_compare.store(compare, std::memory_order_release);
  g_measure_keep.store(pixels != nullptr, std::memory_order_release);
  g_measure_deep.store(deep != nullptr, std::memory_order_release);
  g_measure_editor.store(with_editor, std::memory_order_release);
  g_measure_plain.store(plain, std::memory_order_release);
  // During a seek an older command list can still be queued for presentation.
  if (depth) scene_depth::measure_after.store(PresentCount() + 1);
  g_measure_depth.store(depth, std::memory_order_release);
  g_measure_wanted.store(true, std::memory_order_release);
  if (depth) scene_depth::UpdateBarriersFastSkip();
  const bool answered = AwaitMeasure(lock, [] { return g_measure_phase != 1; });
  const int phase = g_measure_phase;
  g_measure_phase = 0;
  g_measure_wanted.store(false);
  if (depth) scene_depth::UpdateBarriersFastSkip();
  bool ok = false;
  if (!answered) {
    *error = g_broken.load(std::memory_order_acquire) ? kSwitchedOff : kNoFrameCame;
  } else if (phase != 2) {
    *error = g_measure_error;
  } else {
    *out = g_measure;
    if (result) *result = g_depth_stats;
    if (pixels) *pixels = std::move(g_measure_pixels);
    if (deep) *deep = std::move(g_measure_deep_pixels);
    ok = true;
  }
  g_measure_pixels = {};
  g_measure_deep_pixels = {};
  // The next reader waiting for its turn takes it once this lock is let go.
  g_measure_done.notify_all();
  return ok;
}

}  // namespace

bool Measure(Stats* out, std::string* error, std::vector<uint8_t>* pixels, bool with_editor, bool plain, bool compare) {
  return MeasureNext(out, error, pixels, with_editor, false, nullptr, nullptr, plain, compare);
}

bool MeasureDeep(Stats* out, std::string* error, std::vector<uint16_t>* rgb16) {
  return MeasureNext(out, error, nullptr, false, false, rgb16);
}

bool MeasureDepth(DepthStats* out, std::string* error, std::vector<uint8_t>* pixels, std::vector<float>* raw) {
  Stats ignored;
  std::vector<uint16_t> halves;
  if (MeasureNext(&ignored, error, pixels, false, true, raw ? &halves : nullptr, out)) {
    if (!raw) return true;
    if (RunWork([&] { raw->resize(halves.size() / 2); })) {
      std::memcpy(raw->data(), halves.data(), raw->size() * sizeof(float));
      return true;
    }
    *error = kNoMemory;
    return false;
  }
  if (*error == kNoFrameCame) {
    std::lock_guard<std::mutex> lock(scene_depth::mutex);
    *error = scene_depth::WhyNone();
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
  std::lock_guard<std::mutex> lock(g_blocks_mutex);
  g_blocks_pending[kPreviewBlocks] = PendingBlocks{std::move(bc1), width, height, tag};
}

void ClearRamPreviewFrame() {
  std::lock_guard<std::mutex> lock(g_blocks_mutex);
  g_blocks_pending[kPreviewBlocks] = PendingBlocks{};
}

void SetStillSheet(std::shared_ptr<const std::vector<uint8_t>> bc1, uint32_t width, uint32_t height, uint64_t tag) {
  std::lock_guard<std::mutex> lock(g_blocks_mutex);
  g_blocks_pending[kStillsBlocks] = PendingBlocks{std::move(bc1), width, height, tag};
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

double MomentInPicture() { return g_picture_moment.load(std::memory_order_acquire); }
int PicturesEach(bool* by_host) {
  if (by_host) *by_host = g_by_host.load(std::memory_order_relaxed);
  return g_pictures_each.load(std::memory_order_relaxed);
}
uint64_t PresentCount() { return g_presents.load(std::memory_order_relaxed); }
uint32_t PresentThread() { return g_thread.load(std::memory_order_relaxed); }

uintptr_t OutputWindow() { return g_output_window.load(std::memory_order_acquire); }

bool DepthLensReady() {
  const auto last = scene_depth::rendered.load();
  return last && scene_depth::requested.load() && GetTickCount64() - last < 250;
}

bool DepthLensLate() { return DepthIsLate(GetTickCount64(), scene_depth::asked.load(), scene_depth::rendered.load()); }

bool FocusInPicture() { return g_focus_in_picture; }

std::string WhyNoDepth() {
  std::lock_guard<std::mutex> lock(scene_depth::mutex);
  return scene_depth::WhyNone();
}

void SmallPasses(bool on) { g_small_passes.store(on, std::memory_order_relaxed); }
bool SmallPassesOn() { return g_small_passes.load(std::memory_order_relaxed); }

bool DepthLens(const EditorLens& lens) {
  using namespace scene_depth;
  const bool wanted = lens.seen.most > 0 && g_visible.load();
  if (!wanted) asked.store(0);
  else if (!asked.load()) asked.store(GetTickCount64());
  if (!wanted || !enabled.load()) {
    requested.store(false);
    rendered.store(0);
    UpdateBarriersFastSkip();
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(scene_depth::mutex);
    if (!requested.load()) lenses.Clear();
    scene_depth::lens = lens;
    lenses.Push(game_clock::FrameOfTick(), lens);
  }
  requested.store(true);
  UpdateBarriersFastSkip();
  return lens.blurs && DepthLensReady();
}

void OpenShutterFor(float seconds, int preview_taps) {
  scene_motion::preview_taps.store(std::clamp(preview_taps, 6, 32), std::memory_order_relaxed);
  if (scene_motion::open_seconds.exchange(seconds, std::memory_order_acq_rel) == seconds) return;
  scene_depth::UpdateBarriersFastSkip();
}

void SetGrade(const Grade& grade, std::vector<DriftTrail> smoke, int phone_seconds, bool portrait, double export_time, uint64_t light_key,
              const OverlayLayers* overlays) {
  std::lock_guard<std::mutex> lock(g_grade_mutex);
  g_grade = grade;
  g_overlays = overlays ? *overlays : OverlayLayers();
  if (!overlays) g_overlays_problem.clear();
  g_overlays_held.store(overlays != nullptr, std::memory_order_release);
  const uint64_t present = PresentCount();
  Trails trails;
  if (!smoke.empty()) {
    trails = std::make_shared<const std::vector<DriftTrail>>(std::move(smoke));
    g_last_smoke = present;
  }
  g_smoke.Push(game_clock::FrameOfTick(), trails);
  g_phone_seconds = phone_seconds;
  g_export_time = export_time;
  g_light_key = light_key;
  g_portrait = portrait;
  const bool visible = trails || (g_last_smoke && present <= g_last_smoke + kMostPictureLag);
  g_grade_active.store(light_key || GradeActive(grade) || visible || phone_seconds >= 0 || portrait, std::memory_order_release);
}

bool PictureIsHdr() { return g_hdr.load(); }

GradeNow GetGrade() {
  GradeNow now;
  std::lock_guard<std::mutex> lock(g_grade_mutex);
  now.grade = g_grade;
  now.active = g_grade_active.load(std::memory_order_acquire);
  now.frames = g_graded.load(std::memory_order_relaxed);
  now.problem = g_grade_problem;
  return now;
}

void PictureSize(uint32_t* width, uint32_t* height) {
  *width = g_width.load();
  *height = g_height.load();
}

std::string OverlaysProblem() {
  std::lock_guard<std::mutex> lock(g_grade_mutex);
  return g_overlays_problem;
}

namespace {
std::mutex g_laid_mutex;   // the two below
OverlaysOnPictures g_laid;
PhoneZoomUi g_laid_zoom;
}  // namespace

bool LayOverReady(std::string* why) {
  ID3D12Device* device = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_draw);
    if (!g_broken.load(std::memory_order_acquire)) device = g_renderer.device;
    if (device) device->AddRef();
  }
  if (!device) {
    *why = "the game's graphics device is not known";
    return false;
  }
  std::lock_guard<std::mutex> lock(g_laid_mutex);
  g_laid_zoom = PhoneZoomUi();
  bool ready = false;
  if (Guarded([&] { ready = g_laid.Open(device, why); })) {
    g_laid = OverlaysOnPictures();   // what it was at is not touched again
    *why = "making them ready faulted";
    ready = false;
  }
  device->Release();
  if (!ready) log::Line("overlays: none for this picture: %s", why->c_str());
  return ready;
}

bool LayOver(const OverlayLayers& overlays, int phone_seconds, bool portrait, double export_time, float phone_fov, Picture16* picture,
             std::string* why, bool* spoiled) {
  std::lock_guard<std::mutex> lock(g_laid_mutex);
  OverlayPicture what;
  what.layers = overlays;
  what.portrait = portrait;
  what.phone_seconds = phone_seconds;
  if (phone_seconds >= 0) {
    what.zoom = PhoneZoom(phone_fov > 0 ? phone_fov : fly::Seen().fov);
    what.badge = g_laid_zoom.Update(what.zoom, export_time, true);
  }
  bool laid = false;
  *spoiled = false;
  if (Guarded([&] { laid = g_laid.Lay(what, picture->rgb.data(), picture->width, picture->height, why, spoiled); })) {
    g_laid = OverlaysOnPictures();
    *why = "drawing them faulted";
    laid = false;
  }
  if (!laid) log::Line("overlays: none on this picture: %s", why->c_str());
  return laid;
}

void LayOverDone() {
  std::lock_guard<std::mutex> lock(g_laid_mutex);
  if (Guarded([] { g_laid.Close(); })) g_laid = OverlaysOnPictures();
}

bool Shown() { return g_visible.load(); }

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
  state.marks = MarksOnTheCard();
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
    state.card = TimingOf(g_costs[static_cast<size_t>(Cost::Card)], now);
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
  scene_depth::barriers_fast_skip.store(nullptr, std::memory_order_release);
  bool clean = true;
  if (g_hooked.load()) {
    // First of all: it is told on the presenting thread, by way of the present call.
    if (!reshade::Leave(kReShadeMs)) {
      log::Line("interface: no picture came for ReShade to forget the plugin: it may still call it");
      clean = false;
      std::lock_guard<std::mutex> draw(g_draw);
      g_renderer.clean = nullptr;   // a list of its own may have it
    }
    scene_depth::enabled.store(false);
    const bool layer = interface_layer::Stop();
    const bool barriers = RemoveOne(&scene_depth::barriers_hook, "ID3D12GraphicsCommandList7::Barrier");
    if (barriers) scene_depth::barriers_trampoline = nullptr;
    // The host's calls before the ones they end in: those still in have to come out first.
    const bool host = RemoveOne(&g_host_hook, "Streamline's Present");
    const bool host1 = RemoveOne(&g_host1_hook, "Streamline's Present1");
    const bool first = RemoveOne(&g_present_hook, "IDXGISwapChain::Present");
    const bool second = RemoveOne(&g_present1_hook, "IDXGISwapChain1::Present1");
    clean = clean && host && host1 && first && second && barriers && layer;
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
    if (clean && (scene_depth::texture || scene_motion::texture) && !g_broken.load() && g_renderer.queue && Drain(g_renderer)) {
      Release(scene_depth::texture);
      Release(scene_depth::retired);
      Release(scene_motion::texture);
      Release(scene_motion::retired);
    }
    if (!g_broken.load()) {
      ReleaseRenderer();
    } else {   // nothing else is taken apart, but none of our threads may outlive us
      g_renderer.pipelines.Finish();
      g_renderer.overlays.Finish();
      g_renderer.marks.Finish();
    }
  }
  if (clean && g_tls != TLS_OUT_OF_INDEXES) {
    TlsFree(g_tls);
    g_tls = TLS_OUT_OF_INDEXES;
  }
  if (clean) log::Line("interface: out, the host presents as before");
  return clean;
}

}  // namespace gta6d::overlay
