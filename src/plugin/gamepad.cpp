#include "plugin/gamepad.h"
#include "core/dualsense.h"

#include <windows.h>
#include <xinput.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>

#include "kinhook/core/types.hpp"
#include "kinhook/hooks/iat_hook.hpp"
#include "plugin/game.h"
#include "plugin/game_input.h"
#include "plugin/game_window.h"
#include "plugin/import_hooks.h"
#include "plugin/keys.h"
#include "core/health.h"
#include "plugin/log.h"
#include "plugin/switched_off.h"

namespace gta6d::gamepad {
namespace {

using ReadFn = DWORD(WINAPI*)(DWORD slot, XINPUT_STATE* state);

constexpr int kSlots = 4;               // XInput's
constexpr ULONGLONG kLookEveryMs = 500; // one slot at a time: a read of an empty one is slow
constexpr ULONGLONG kDevicesEveryMs = 3000;
constexpr DWORD kDrainMs = 3000;
constexpr DWORD kGraceMs = 50;
constexpr ULONGLONG kHeldForMs = 250;   // after the last frame that held the game's controls, the host has its own again

std::atomic<bool> g_can{false};
std::atomic<ReadFn> g_read{nullptr};    // Windows's own XInputGetState
HMODULE g_library = nullptr;            // the watcher's, and Shutdown's once the watcher has ended
bool g_tried = false;
std::atomic<int> g_slot{-1};
std::atomic<bool> g_other{false};
std::atomic<bool> g_present{false};     // a controller of any kind is there, and controllers are on
std::atomic<ULONGLONG> g_held_at{0};    // when the game's controls were last held; 0 while they are not
std::atomic<uint64_t> g_held_frames{0};

std::mutex g_text;
std::string g_problem;

// The watcher's own.
PadPresses g_presses;
ULONGLONG g_next_look = 0;
ULONGLONG g_next_devices = 0;
int g_look_at = 0;
bool g_on = true;
uint64_t g_settings_seen = 0;

// A controller made up for a test.
std::mutex g_pretend_mutex;
PadState g_pretend;
std::atomic<ULONGLONG> g_pretend_until{0};

// The host's own XInputGetState.
kinhook::hooks::IatHook g_host_read;
bool g_host_tried = false;
std::atomic<int> g_inside{0};
std::atomic<uint64_t> g_host_reads{0};
std::atomic<uint64_t> g_host_reads_kept{0};

void Problem(const std::string& text) {
  log::Off(health::part::kController, text);
  std::lock_guard<std::mutex> lock(g_text);
  g_problem = text;
}

// The game's controls are held frame by frame. When no frame comes, as while a notice of the game stops its scripts, they
// are not held any more, and then nothing else is kept from the game either.
bool HeldBack() {
  const ULONGLONG at = g_held_at.load(std::memory_order_acquire);
  return at != 0 && GetTickCount64() - at < kHeldForMs;
}

DWORD WINAPI OnHostRead(DWORD slot, XINPUT_STATE* state) {
  g_inside.fetch_add(1, std::memory_order_acq_rel);
  g_host_reads.fetch_add(1, std::memory_order_relaxed);
  // What the host called before, which need not be Windows's.
  ReadFn read = g_host_read.Original<ReadFn>();
  if (!read) read = g_read.load(std::memory_order_acquire);
  const DWORD result = read ? read(slot, state) : ERROR_DEVICE_NOT_CONNECTED;
  if (result == ERROR_SUCCESS && state && HeldBack()) {
    state->Gamepad = {};
    g_host_reads_kept.fetch_add(1, std::memory_order_relaxed);
  }
  g_inside.fetch_sub(1, std::memory_order_acq_rel);
  return result;
}

void RouteTheHost() {
  if (g_host_tried) return;
  g_host_tried = true;
  kinhook::hooks::IatHookConfig config;
  config.name = "the host's XInputGetState";
  config.module_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
  config.import_dll = "xinput1_4.dll";
  config.import_function = "XInputGetState";
  config.detour = reinterpret_cast<uintptr_t>(&OnHostRead);
  // Without it the game's own native is what keeps the controller still.
  if (const kinhook::Status status = import_hooks::Install(&g_host_read, config); !status) {
    log::Line("controller: the host's own XInput read is left as it is: %s", status.detail.c_str());
    return;
  }
  log::Line("controller: the host's own XInput read goes through the plugin");
}

bool TakeLibrary() {
  if (g_tried) return g_read.load() != nullptr;
  g_tried = true;
  g_library = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (g_library) g_read.store(reinterpret_cast<ReadFn>(GetProcAddress(g_library, "XInputGetState")), std::memory_order_release);
  if (!g_read.load()) log::Line("controller: XInput unavailable, looking for DualSense");
  return g_read.load() != nullptr;
}

// Only the key watcher owns the file and its pending read. The game thread
// takes a snapshot, never waiting for USB or Bluetooth.
HANDLE g_sony = INVALID_HANDLE_VALUE;
OVERLAPPED g_io{};
uint8_t g_report[78]{};
bool g_pending = false;
ULONGLONG g_last_report = 0;
std::atomic<bool> g_dualsense{false};
std::mutex g_sample_mutex;
PadState g_sample;

void CloseSony() {
  g_dualsense.store(false);
  if (g_sony == INVALID_HANDLE_VALUE) return;
  if (g_pending) {
    CancelIoEx(g_sony, &g_io);
    DWORD ignored = 0;
    GetOverlappedResult(g_sony, &g_io, &ignored, TRUE);
    g_pending = false;
  }
  CloseHandle(g_sony);
  g_sony = INVALID_HANDLE_VALUE;
}

void OpenSony(HANDLE device) {
  UINT length = 0;
  if (GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, nullptr, &length) != 0 || !length) return;
  std::vector<wchar_t> path(length + 1);
  if (GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, path.data(), &length) == UINT(-1)) return;
  g_sony = CreateFileW(path.data(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
  g_last_report = GetTickCount64();
}

void PollSony(ULONGLONG now) {
  if (g_sony == INVALID_HANDLE_VALUE) return;
  PadState latest;
  bool fresh = false;
  // Drain queued reports within a fixed budget, leaving one read outstanding.
  for (int i = 0; i < 32; ++i) {
    DWORD bytes = 0;
    if (!g_pending) {
      g_io = {};
      if (!ReadFile(g_sony, g_report, sizeof(g_report), nullptr, &g_io) && GetLastError() != ERROR_IO_PENDING) {
        CloseSony();
        return;
      }
      g_pending = true;
    }
    if (!GetOverlappedResult(g_sony, &g_io, &bytes, FALSE)) {
      if (GetLastError() == ERROR_IO_INCOMPLETE) break;
      g_pending = false;
      CloseSony();
      return;
    }
    g_pending = false;
    if (DecodeDualSense(g_report, bytes, &latest)) fresh = true;
  }
  if (fresh) {
    g_last_report = now;
    {
      std::lock_guard<std::mutex> lock(g_sample_mutex);
      g_sample = latest;
    }
    if (!g_dualsense.exchange(true)) {
      g_presses.Hold(latest.buttons);
      log::Line("controller: DualSense flies the camera");
    }
  } else if (now > g_last_report + 500) {
    CloseSony();
  }
}

bool SonySample(PadState* pad) {
  if (!g_dualsense.load()) return false;
  std::lock_guard<std::mutex> lock(g_sample_mutex);
  *pad = g_sample;
  return g_dualsense.load();
}

// Whether any gamepad or joystick is plugged in, XInput's or not.
bool AnyDevice() {
  UINT count = 0;
  if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || count == 0) return false;
  std::vector<RAWINPUTDEVICELIST> devices(count);
  const UINT got = GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST));
  if (got == static_cast<UINT>(-1)) return false;
  devices.resize(std::min<size_t>(got, devices.size()));
  bool found = false;
  for (const RAWINPUTDEVICELIST& device : devices) {
    if (device.dwType != RIM_TYPEHID) continue;
    RID_DEVICE_INFO info{};
    info.cbSize = sizeof(info);
    UINT size = sizeof(info);
    if (GetRawInputDeviceInfoW(device.hDevice, RIDI_DEVICEINFO, &info, &size) == static_cast<UINT>(-1)) continue;
    // Generic desktop controls: 4 a joystick, 5 a gamepad.
    const auto& hid = info.hid;
    if (hid.usUsagePage != 1 || (hid.usUsage != 4 && hid.usUsage != 5)) continue;
    found = true;
    if (g_sony == INVALID_HANDLE_VALUE && hid.dwVendorId == 0x054c &&
        (hid.dwProductId == 0x0ce6 || hid.dwProductId == 0x0df2)) OpenSony(device.hDevice);
  }
  return found;
}

float Stick(SHORT value) { return std::max(-1.0f, static_cast<float>(value) / 32767.0f); }

PadState StateOf(const XINPUT_GAMEPAD& pad) {
  PadState out;
  out.buttons = pad.wButtons;
  out.left_x = Stick(pad.sThumbLX);
  out.left_y = Stick(pad.sThumbLY);
  out.right_x = Stick(pad.sThumbRX);
  out.right_y = Stick(pad.sThumbRY);
  out.left_trigger = static_cast<float>(pad.bLeftTrigger) / 255.0f;
  out.right_trigger = static_cast<float>(pad.bRightTrigger) / 255.0f;
  return out;
}

bool Pretending(PadState* pad) {
  const ULONGLONG until = g_pretend_until.load(std::memory_order_acquire);
  if (until == 0 || GetTickCount64() >= until) return false;
  std::lock_guard<std::mutex> lock(g_pretend_mutex);
  *pad = g_pretend;
  return true;
}

bool ReadSlot(int slot, PadState* pad) {
  const ReadFn read = g_read.load(std::memory_order_acquire);
  XINPUT_STATE state{};
  if (slot < 0 || !read || read(static_cast<DWORD>(slot), &state) != ERROR_SUCCESS) return false;
  *pad = StateOf(state.Gamepad);
  return true;
}

void LetGo() {
  CloseSony();
  g_slot.store(-1, std::memory_order_release);
  g_other.store(false);
  g_present.store(false, std::memory_order_release);
  g_held_at.store(0, std::memory_order_release);
  g_next_look = g_next_devices = 0;
  g_look_at = 0;
}

// Looks for a controller: at one of XInput's places each time, so that the search takes about two seconds, and now and
// then for any other kind.
void Look(ULONGLONG now) {
  if (g_slot.load() < 0 && now >= g_next_look) {
    g_next_look = now + kLookEveryMs;
    PadState pad;
    if (ReadSlot(g_look_at, &pad)) {
      CloseSony();
      g_presses.Hold(pad.buttons);
      g_slot.store(g_look_at, std::memory_order_release);
      log::Line("controller: number %d flies the camera", g_look_at + 1);
    }
    g_look_at = (g_look_at + 1) % kSlots;
  }
  if (now >= g_next_devices) {
    g_next_devices = now + kDevicesEveryMs;
    g_other.store(g_slot.load() < 0 && AnyDevice());
  }
  PollSony(now);
  const bool present = g_slot.load() >= 0 || g_other.load();
  if (present) RouteTheHost();
  g_present.store(present, std::memory_order_release);
}

}  // namespace

void Init(bool supported_build) {
  if (!supported_build) return;
  if (switched_off::Is(SwitchedPart::PadHold)) {
    Problem("holding the game's controls is switched off: a controller stays the game's");
    return;
  }
  g_can.store(game::CanHoldControls());
  if (!g_can.load()) Problem("this build of the game does not let its controls be held: a controller stays the game's");
}

bool Shutdown() {
  LetGo();
  g_can.store(false);
  if (g_host_read.installed()) {
    // Someone who routed the call after the plugin goes on into it: then it stays, and with it the plugin.
    uintptr_t now = 0;
    std::memcpy(&now, reinterpret_cast<const void*>(g_host_read.slot_address()), sizeof(now));
    if (now != reinterpret_cast<uintptr_t>(&OnHostRead)) {
      log::Line("controller: the host's XInput read was routed again by someone else: leaving the way in");
      return false;
    }
    if (const kinhook::Status status = import_hooks::Remove(&g_host_read); !status) {
      log::Line("controller: the host's XInput read could not be given back: %s", status.detail.c_str());
      return false;
    }
    const ULONGLONG deadline = GetTickCount64() + kDrainMs;
    while (g_inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
    if (g_inside.load(std::memory_order_acquire) != 0) return false;
    Sleep(kGraceMs);   // a call on its way in has had time to reach the counter
  }
  g_read.store(nullptr);
  if (g_library) FreeLibrary(g_library);
  g_library = nullptr;
  return true;
}

std::vector<PadPress> Watch(bool flying) {
  if (const uint64_t revision = keys::Revision(); revision != g_settings_seen) {
    g_settings_seen = revision;
    g_on = keys::Get().flight.pad.on;
  }
  PadState pad;
  const bool pretend = flying && Pretending(&pad);
  if (!pretend && g_slot.load() < 0 && !g_dualsense.load()) g_presses.Hold(0);   // none is there: nothing of it is held
  if (!flying || !g_can.load() || !g_on) {
    if (g_present.load() || g_slot.load() >= 0 || g_sony != INVALID_HANDLE_VALUE) LetGo();
    if (!pretend) return {};
  }
  const ULONGLONG now = GetTickCount64();
  if (!pretend) {
    TakeLibrary();
    Look(now);
    const int slot = g_slot.load();
    if (slot < 0) {
      if (!SonySample(&pad)) return {};
    } else if (!ReadSlot(slot, &pad)) {
      log::Line("controller: number %d is gone", slot + 1);
      LetGo();
      return {};
    }
  }
  if (!pretend && !game_window::HasInputFocus()) {
    g_presses.Hold(pad.buttons);
    return {};
  }
  return g_presses.Step(pad.buttons, static_cast<double>(now) / 1000.0);
}

bool Read(bool in_front, PadState* pad) {
  if (g_pretend_until.load(std::memory_order_relaxed) != 0 && Pretending(pad)) return true;
  if (!in_front) return false;
  const int slot = g_slot.load(std::memory_order_acquire);
  return slot >= 0 ? ReadSlot(slot, pad) : SonySample(pad);
}

void HoldTheGames() {
  // A key pressed for the game by the director is for the game to hear.
  const bool pretend = g_pretend_until.load(std::memory_order_relaxed) != 0 &&
                       GetTickCount64() < g_pretend_until.load(std::memory_order_acquire);
  if ((!pretend && !g_present.load(std::memory_order_acquire)) || !g_can.load() || game_input::PressingNow()) {
    if (g_held_at.load(std::memory_order_relaxed)) g_held_at.store(0, std::memory_order_release);
    return;
  }
  for (const PadControl& control : PadControls()) {
    if (game::HoldControl(control.type, control.action)) continue;
    // It is there and did not work: never asked again.
    g_can.store(false);
    g_present.store(false);
    g_held_at.store(0);
    Problem("the game's controls could not be held: a controller stays the game's");
    return;
  }
  g_held_at.store(GetTickCount64(), std::memory_order_release);
  g_held_frames.fetch_add(1, std::memory_order_relaxed);
}

void Pretend(const PadState& pad, uint32_t milliseconds) {
  std::lock_guard<std::mutex> lock(g_pretend_mutex);
  g_pretend = pad;
  g_pretend_until.store(milliseconds ? GetTickCount64() + milliseconds : 0, std::memory_order_release);
}

State Get() {
  State state;
  state.can = g_can.load();
  PadState ignored;
  state.slot = g_slot.load();
  state.dualsense = g_dualsense.load();
  state.connected = state.slot >= 0 || state.dualsense || Pretending(&ignored);
  state.other = g_other.load() && !state.connected;
  state.held_back = HeldBack();
  state.held_frames = g_held_frames.load();
  state.host_reads = g_host_reads.load();
  state.host_reads_kept = g_host_reads_kept.load();
  std::lock_guard<std::mutex> lock(g_text);
  state.problem = g_problem;
  return state;
}

}  // namespace gta6d::gamepad
