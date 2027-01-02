#include "plugin/game_window.h"
#include "plugin/game_image.h"
#include "plugin/game_input.h"
#include "plugin/overlay.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "core/key_reads.h"
#include "plugin/fly.h"
#include "plugin/import_hooks.h"
#include "core/health.h"
#include "plugin/log.h"
#include "kinhook/core/types.hpp"
#include "kinhook/hooks/iat_hook.hpp"

namespace gta6d::game_input {
namespace {

using ClipFn = BOOL(WINAPI*)(const RECT* rect);
using MoveFn = BOOL(WINAPI*)(int x, int y);
using WhereFn = BOOL(WINAPI*)(POINT* point);
using KeyFn = SHORT(WINAPI*)(int virtual_key);
using RegisterFn = BOOL(WINAPI*)(PCRAWINPUTDEVICE devices, UINT count, UINT size);
using FrontFn = HWND(WINAPI*)();

constexpr USHORT kUsagePageGeneric = 1;   // raw input: generic desktop controls
constexpr USHORT kUsageMouse = 2;
constexpr USHORT kUsageKeyboard = 6;

constexpr DWORD kDrainMs = 3000;
constexpr DWORD kGraceMs = 50;
constexpr DWORD kPressTailMs = 250;

// Calls inside any detour of this file, so that Shutdown can wait for them to leave.
std::atomic<int> g_inside{0};
struct Inside {
  Inside() { g_inside.fetch_add(1, std::memory_order_acq_rel); }
  ~Inside() { g_inside.fetch_sub(1, std::memory_order_acq_rel); }
};

// The imports patched, all of them the host's own: vodka.exe makes the game's window (class
// sgaWindowClass), registers its raw mouse, reads the keys for its own hotkeys and clips and moves
// the cursor. SDL3.dll imports the same functions but never called one of them in this game
// (2026-12-15: minutes of play, every count zero); the game's image imports none.
enum Import : int {
  kGameClip = 0,
  kGameMove,
  kGameWhere,
  kGameAsyncKey,
  kGameRegister,
  kGameFront,
  kImportCount
};
constexpr const char* kImportNames[kImportCount] = {"the host's ClipCursor", "the host's SetCursorPos",
                                                    "the host's GetCursorPos", "the host's GetAsyncKeyState",
                                                    "the host's RegisterRawInputDevices",
                                                    "the host's GetForegroundWindow"};
kinhook::hooks::IatHook g_import[kImportCount];
uintptr_t g_import_detour[kImportCount] = {};
std::atomic<uintptr_t> g_import_orig[kImportCount]{};

std::mutex g_control;                 // Block, Shutdown and putting the hooks in, one at a time
std::atomic<bool> g_supported{false};
bool g_tried = false;                 // under g_control: the hooks have been put in (once only)
std::mutex g_text;                    // g_problem
std::string g_problem;

std::atomic<bool> g_installed{false};
std::atomic<bool> g_stopping{false};
std::atomic<bool> g_capturing{false};
std::atomic<bool> g_blocked{false};
std::atomic<bool> g_locked{false};
std::atomic<uint64_t> g_key_reads{0};
std::atomic<uint64_t> g_key_reads_kept{0};
std::atomic<uint64_t> g_cursor_reads{0};
std::atomic<uint64_t> g_cursor_reads_kept{0};
std::atomic<uint64_t> g_clips{0};
std::atomic<uint64_t> g_clips_kept{0};
std::atomic<uint64_t> g_moves{0};
std::atomic<uint64_t> g_moves_kept{0};
std::atomic<uint64_t> g_registrations{0};
std::atomic<uint64_t> g_registrations_kept{0};
std::atomic<uint64_t> g_front_reads{0};
std::atomic<uint64_t> g_front_reads_answered{0};

// Until when (GetTickCount64) the director holds each key down for the game (Press), and until when
// the last of them is held. While one is, the host is told its own window is in front (it reads no
// key otherwise: measured 2026-12-15, no GetAsyncKeyState call at all with another program in front),
// and the cursor is kept from it as in a block, so that it does not take the pointer of whoever is
// really in front.
std::atomic<ULONGLONG> g_pressed_until[256];
std::atomic<ULONGLONG> g_pressing_until{0};
std::atomic<uint64_t> g_pressed_reads{0};

void UpdateCapturing() {
  const bool active = g_stopping.load(std::memory_order_acquire) ||
                      g_blocked.load(std::memory_order_acquire) ||
                      g_pressing_until.load(std::memory_order_acquire) != 0;
  if (g_capturing.load(std::memory_order_relaxed) != active) {
    g_capturing.store(active, std::memory_order_release);
  }
}

bool Pressing() {
  ULONGLONG until = g_pressing_until.load(std::memory_order_acquire);
  if (until == 0) return false;
  if (GetTickCount64() < until) return true;
  if (g_pressing_until.compare_exchange_strong(until, 0, std::memory_order_acq_rel)) UpdateCapturing();
  return false;
}

// The host's input is kept from the machine's cursor: the editor is up, or a key is being pressed
// for the game.
bool Kept() { return g_blocked.load(std::memory_order_acquire) || Pressing(); }

// The plugin's own changes to the cursor's clip (block, unblock, lock), one at a time, and
// the spot the lock holds the cursor on. A game thread never waits for it: changing the clip
// may wait on a low-level mouse hook, whose thread may wait on a game thread.
std::mutex g_cursor;
RECT g_lock_spot{};
// The game's own wish for the clip, put back when the block ends. Held only to copy it, never
// across a call. Taken after g_cursor when both are.
std::mutex g_wish;
bool g_game_clipped = false;
RECT g_game_clip{};
// Where the game is told the cursor is while blocked: x in the low half, y in the high.
std::atomic<uint64_t> g_still{0};

void StoreStill(int x, int y) {
  const uint64_t low = static_cast<uint32_t>(x);
  const uint64_t high = static_cast<uint32_t>(y);
  g_still.store(low | (high << 32), std::memory_order_release);
}

POINT Still() {
  const uint64_t packed = g_still.load(std::memory_order_acquire);
  POINT point;
  point.x = static_cast<LONG>(static_cast<int32_t>(static_cast<uint32_t>(packed)));
  point.y = static_cast<LONG>(static_cast<int32_t>(static_cast<uint32_t>(packed >> 32)));
  return point;
}

// One of the game's windows is in front. A clip on the cursor is then the game's; otherwise
// it belongs to whoever is in front, and is not touched.
bool GameInFront() { return game_window::HasInputFocus(); }

// --- the cursor and the keys --------------------------------------------------------------------

// Frees the cursor again for a block that began while the game was clipping it. On a game
// thread: it does not wait long for g_cursor, whose holder is changing the clip right now.
void KeepBlockFree() {
  std::unique_lock<std::mutex> lock(g_cursor, std::defer_lock);
  for (int i = 0; i < 64 && !lock.try_lock(); ++i) std::this_thread::yield();
  if (!lock.owns_lock() || !g_blocked.load(std::memory_order_acquire) || !GameInFront()) return;
  ClipCursor(g_locked.load() ? &g_lock_spot : nullptr);   // the plugin's own import: the real one
}

template <int I>
BOOL WINAPI OnClipCursor(const RECT* rect) {
  if (!g_capturing.load(std::memory_order_relaxed)) {
    if (const auto orig = reinterpret_cast<ClipFn>(g_import_orig[I].load(std::memory_order_relaxed))) {
      return orig(rect);
    }
  }
  Inside inside;
  g_clips.fetch_add(1, std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> lock(g_wish);
    g_game_clipped = rect != nullptr;
    if (rect) g_game_clip = *rect;
  }
  if (Kept()) {
    g_clips_kept.fetch_add(1, std::memory_order_relaxed);
    return TRUE;
  }
  const BOOL done = g_import[I].Original<ClipFn>()(rect);
  // A block that began during the call: the clip just made is not to stay.
  if (rect && g_blocked.load(std::memory_order_acquire)) KeepBlockFree();
  return done;
}

template <int I>
BOOL WINAPI OnSetCursorPos(int x, int y) {
  if (!g_capturing.load(std::memory_order_relaxed)) {
    if (const auto orig = reinterpret_cast<MoveFn>(g_import_orig[I].load(std::memory_order_relaxed))) {
      return orig(x, y);
    }
  }
  Inside inside;
  g_moves.fetch_add(1, std::memory_order_relaxed);
  if (Kept()) {
    // The game sees the cursor where it put it.
    StoreStill(x, y);
    g_moves_kept.fetch_add(1, std::memory_order_relaxed);
    return TRUE;
  }
  return g_import[I].Original<MoveFn>()(x, y);
}

BOOL WINAPI OnGetCursorPos(POINT* point) {
  if (!g_capturing.load(std::memory_order_relaxed)) {
    if (const auto orig = reinterpret_cast<WhereFn>(g_import_orig[kGameWhere].load(std::memory_order_relaxed))) {
      return orig(point);
    }
  }
  Inside inside;
  g_cursor_reads.fetch_add(1, std::memory_order_relaxed);
  if (point && Kept()) {
    *point = Still();
    g_cursor_reads_kept.fetch_add(1, std::memory_order_relaxed);
    return TRUE;
  }
  return g_import[kGameWhere].Original<WhereFn>()(point);
}

// Whether the game's window is really in front, asked at most every 50 ms during a press (the host
// reads a few hundred keys a frame): the low bit is the answer, the rest when it was asked.
std::atomic<ULONGLONG> g_front_known{0};

bool GameReallyInFront() {
  const ULONGLONG now = GetTickCount64();
  const ULONGLONG known = g_front_known.load(std::memory_order_acquire);
  if (known != 0 && now - (known >> 1) < 50) return (known & 1) != 0;
  const bool front = GameInFront();
  g_front_known.store((now << 1) | (front ? 1 : 0), std::memory_order_release);
  return front;
}

// GetAsyncKeyState (core/key_reads.h): a key the director presses for the game is down, block or no
// block; no key and no mouse button is down while blocked, nor while the director presses one and the
// game's window is not really in front (the machine's keys are then the person's, in another program).
template <int I>
SHORT WINAPI OnKeyState(int virtual_key) {
  if (!g_capturing.load(std::memory_order_relaxed)) {
    if (const auto orig = reinterpret_cast<KeyFn>(g_import_orig[I].load(std::memory_order_relaxed))) {
      return orig(virtual_key);
    }
  }
  Inside inside;
  g_key_reads.fetch_add(1, std::memory_order_relaxed);
  bool pressed = false;
  if (virtual_key > 0 && virtual_key < 256) {
    const ULONGLONG until = g_pressed_until[virtual_key].load(std::memory_order_acquire);
    if (until != 0) {
      if (GetTickCount64() < until) {
        pressed = true;
      } else {
        g_pressed_until[virtual_key].store(0, std::memory_order_release);
      }
    }
  }
  const bool blocked = g_blocked.load(std::memory_order_acquire);
  const bool pressing = !pressed && !blocked && Pressing();
  switch (AnswerKeyRead(pressed, blocked, pressing, pressing && GameReallyInFront())) {
    case KeyRead::kDown:
      g_pressed_reads.fetch_add(1, std::memory_order_relaxed);
      return static_cast<SHORT>(0x8000);
    case KeyRead::kUp:
      g_key_reads_kept.fetch_add(1, std::memory_order_relaxed);
      return 0;
    case KeyRead::kKeyboard:
      break;
  }
  return g_import[I].Original<KeyFn>()(virtual_key);
}

// The game's own window: prefer the DXGI swap chain's output window (visible "larp" or "sgaWindowClass").
HWND GameWindow() {
  if (game_image::Layout() != HostLayout::Default) return reinterpret_cast<HWND>(game_window::Handle());
  if (HWND output = reinterpret_cast<HWND>(overlay::OutputWindow()); output && IsWindow(output)) return output;
  static std::atomic<HWND> known{nullptr};
  HWND window = known.load(std::memory_order_acquire);
  if (window && IsWindow(window) && IsWindowVisible(window)) return window;
  struct Search {
    HWND visible = nullptr;
    HWND hidden = nullptr;
  } search;
  EnumWindows(
      [](HWND candidate, LPARAM param) -> BOOL {
        DWORD pid = 0;
        GetWindowThreadProcessId(candidate, &pid);
        if (pid != GetCurrentProcessId()) return TRUE;
        wchar_t name[64] = {};
        GetClassNameW(candidate, name, 64);
        if (wcscmp(name, L"larp") != 0 && wcscmp(name, L"sgaWindowClass") != 0) return TRUE;
        auto* s = reinterpret_cast<Search*>(param);
        if (IsWindowVisible(candidate)) {
          s->visible = candidate;
          return FALSE;
        }
        if (!s->hidden) s->hidden = candidate;
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&search));
  HWND found = search.visible ? search.visible : search.hidden;
  known.store(found, std::memory_order_release);
  return found;
}

// GetForegroundWindow: the truth, except while the director presses a key for the game: then the
// game's own window, so that the host reads its keys with another program in front.
HWND WINAPI OnForegroundWindow() {
  if (!g_capturing.load(std::memory_order_relaxed)) {
    if (const auto orig = reinterpret_cast<FrontFn>(g_import_orig[kGameFront].load(std::memory_order_relaxed))) {
      return orig();
    }
  }
  Inside inside;
  g_front_reads.fetch_add(1, std::memory_order_relaxed);
  if (Pressing()) {
    if (const HWND window = GameWindow()) {
      g_front_reads_answered.fetch_add(1, std::memory_order_relaxed);
      return window;
    }
  }
  const FrontFn original = g_import[kGameFront].Original<FrontFn>();
  return original ? original() : ::GetForegroundWindow();
}

// --- the raw input registrations ----------------------------------------------------------------

// While the flight holds the raw input, the game's wish for the mouse and the keyboard is kept
// by the flight, to be carried out when it gives the input back, and the call succeeds; any
// other device (a gamepad) is registered as asked. Whether the flight holds the input is asked
// under its lock, and the game's call is carried out under it, so the flight cannot take the
// input between the question and the call and then lose it to the call.
BOOL WINAPI OnRegisterRawInputDevices(PCRAWINPUTDEVICE devices, UINT count, UINT size) {
  if (!g_capturing.load(std::memory_order_relaxed) && !fly::HoldsInput()) {
    if (const auto orig = reinterpret_cast<RegisterFn>(g_import_orig[kGameRegister].load(std::memory_order_relaxed))) {
      return orig(devices, count, size);
    }
  }
  Inside inside;
  g_registrations.fetch_add(1, std::memory_order_relaxed);
  // The original is known once the hook is in; the plugin's own import leads to the same place.
  const RegisterFn original = g_import[kGameRegister].Original<RegisterFn>();
  const RegisterFn pass = original ? original : &::RegisterRawInputDevices;
  if (!devices || count == 0 || size != sizeof(RAWINPUTDEVICE)) return pass(devices, count, size);
  std::lock_guard<std::mutex> lock(fly::RegistrationLock());
  if (!fly::HoldsInput()) return pass(devices, count, size);
  std::vector<RAWINPUTDEVICE> others;
  for (UINT i = 0; i < count; ++i) {
    const RAWINPUTDEVICE& device = devices[i];
    const bool held = device.usUsagePage == kUsagePageGeneric &&
                      (device.usUsage == kUsageMouse || device.usUsage == kUsageKeyboard);
    if (!held) {
      others.push_back(device);
      continue;
    }
    fly::KeepHostWish(static_cast<uint16_t>(device.usUsage), static_cast<uint32_t>(device.dwFlags),
                      reinterpret_cast<uintptr_t>(device.hwndTarget));
    g_registrations_kept.fetch_add(1, std::memory_order_relaxed);
  }
  if (others.empty()) return TRUE;
  return pass(others.data(), static_cast<UINT>(others.size()), size);
}

// --- putting the hooks in and taking them out ---------------------------------------------------

std::string StatusText(const kinhook::Status& status) {
  return std::string(kinhook::StatusCodeName(status.code)) + (status.detail.empty() ? "" : " (" + status.detail + ")");
}

void Note(std::string* problems, const std::string& text) {
  if (!problems->empty()) *problems += "; ";
  *problems += text;
}

template <typename Fn>
void InstallImport(int index, HMODULE module, const char* function, Fn detour, std::string* problems) {
  kinhook::hooks::IatHookConfig config;
  config.name = kImportNames[index];
  config.module_base = reinterpret_cast<uintptr_t>(module);
  config.import_dll = "USER32.dll";
  config.import_function = function;
  config.detour = reinterpret_cast<uintptr_t>(detour);
  g_import_detour[index] = config.detour;
  const kinhook::Status status = import_hooks::Install(&g_import[index], config);
  if (!status) {
    Note(problems, std::string("cannot route ") + kImportNames[index] + " through the plugin: " + StatusText(status));
    return;
  }
  g_import_orig[index].store(reinterpret_cast<uintptr_t>(g_import[index].Original<Fn>()), std::memory_order_release);
  log::Line("game input: %s goes through the plugin", kImportNames[index]);
}

// Under g_control. Puts in what can go in; what cannot is noted and left out.
void InstallLocked() {
  g_tried = true;
  std::string problems;
  const HMODULE host = GetModuleHandleW(nullptr);
  InstallImport<ClipFn>(kGameClip, host, "ClipCursor", &OnClipCursor<kGameClip>, &problems);
  InstallImport<MoveFn>(kGameMove, host, "SetCursorPos", &OnSetCursorPos<kGameMove>, &problems);
  InstallImport<WhereFn>(kGameWhere, host, "GetCursorPos", &OnGetCursorPos, &problems);
  InstallImport<KeyFn>(kGameAsyncKey, host, "GetAsyncKeyState", &OnKeyState<kGameAsyncKey>, &problems);
  InstallImport<RegisterFn>(kGameRegister, host, "RegisterRawInputDevices", &OnRegisterRawInputDevices, &problems);
  InstallImport<FrontFn>(kGameFront, host, "GetForegroundWindow", &OnForegroundWindow, &problems);
  g_installed.store(true);
  log::Off(health::part::kInput, problems);
  std::lock_guard<std::mutex> lock(g_text);
  g_problem = problems;
}

// True when the import slot holds what it held before us again.
bool RemoveImport(int index) {
  kinhook::hooks::IatHook& hook = g_import[index];
  if (!hook.installed()) return true;
  // Someone who patched the slot after us calls on into our detour. Putting ours back would
  // cut them out and leave them calling into this copy once it is gone: it stays, and with it
  // the plugin.
  uintptr_t now = 0;
  std::memcpy(&now, reinterpret_cast<const void*>(hook.slot_address()), sizeof(now));
  if (now != g_import_detour[index]) {
    log::Line("game input: %s was patched again by someone else: leaving the detour in", kImportNames[index]);
    return false;
  }
  const kinhook::Status status = import_hooks::Remove(&hook);
  if (status) return true;
  log::Line("game input: %s could not be given back: %s", kImportNames[index], StatusText(status).c_str());
  return false;
}

// Under g_control.
void BlockLocked(bool on) {
  if (on && g_supported.load() && !g_tried) InstallLocked();
  std::lock_guard<std::mutex> lock(g_cursor);
  if (g_blocked.load() == on) return;
  if (on) {
    POINT here{};
    if (GetCursorPos(&here)) StoreStill(here.x, here.y);   // the plugin's own import: the real one
    if (GameInFront()) {
      RECT cur{};
      if (GetClipCursor(&cur)) {
        const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        const bool active_clip = cur.left > vx || cur.top > vy || cur.right < vx + vw || cur.bottom < vy + vh;
        std::lock_guard<std::mutex> wish(g_wish);
        g_game_clipped = active_clip;
        if (active_clip) g_game_clip = cur;
      }
    }
    g_blocked.store(true, std::memory_order_release);
    UpdateCapturing();
    if (GameInFront()) ClipCursor(nullptr);
    log::Line("game input: held back from the game; the cursor is free");
    return;
  }
  g_blocked.store(false, std::memory_order_release);
  UpdateCapturing();
  const bool was_locked = g_locked.exchange(false);
  bool clipped = false;
  RECT clip{};
  {
    std::lock_guard<std::mutex> wish(g_wish);
    clipped = g_game_clipped;
    clip = g_game_clip;
  }
  if (GameInFront()) {
    ClipCursor(clipped ? &clip : nullptr);
  } else if (was_locked) {
    ClipCursor(nullptr);
  }
  log::Line("game input: the game has its input and its cursor back");
}

}  // namespace

void Init(bool supported_build) { g_supported.store(supported_build); }

bool Shutdown() {
  std::lock_guard<std::mutex> lock(g_control);
  g_stopping.store(true, std::memory_order_release);
  UpdateCapturing();
  BlockLocked(false);
  if (!g_installed.load()) return true;
  bool clean = true;
  for (int i = 0; i < kImportCount; ++i) clean = RemoveImport(i) && clean;
  // A call that was already inside a detour finishes and leaves.
  const ULONGLONG deadline = GetTickCount64() + kDrainMs;
  while (g_inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
  if (g_inside.load(std::memory_order_acquire) != 0) {
    log::Line("game input: a call is still inside the plugin");
    clean = false;
  }
  if (!clean) return false;
  // A call that took the way in just before it closed has had time to reach the counter.
  Sleep(kGraceMs);
  g_installed.store(false);
  log::Line("game input: out, the game reads its input as before");
  return true;
}

bool Press(int virtual_key, uint32_t milliseconds, std::string* error) {
  if (virtual_key <= 0 || virtual_key >= 256 || milliseconds == 0 || milliseconds > 30000) {
    *error = "a key, for up to thirty seconds";
    return false;
  }
  std::lock_guard<std::mutex> lock(g_control);
  if (!g_supported.load()) {
    *error = "the game's key reads are only routed on the supported build";
    return false;
  }
  if (!g_tried) InstallLocked();
  if (!g_import[kGameAsyncKey].installed()) {
    *error = "the game's key reads do not go through the plugin";
    return false;
  }
  const ULONGLONG until = GetTickCount64() + milliseconds;
  if (!g_blocked.load(std::memory_order_acquire) && !Pressing()) {
    POINT here{};
    if (GetCursorPos(&here)) StoreStill(here.x, here.y);   // the plugin's own import: the real one
  }
  g_pressed_until[virtual_key].store(until, std::memory_order_release);
  // A little longer than the key: the host sees the key come up before it stops reading.
  ULONGLONG last = g_pressing_until.load(std::memory_order_acquire);
  while (last < until + kPressTailMs && !g_pressing_until.compare_exchange_weak(last, until + kPressTailMs)) {
  }
  UpdateCapturing();
  return true;
}

uint64_t PressedReads() { return g_pressed_reads.load(); }

bool PressingNow() { return Pressing(); }

void Block(bool on) {
  std::lock_guard<std::mutex> lock(g_control);
  BlockLocked(on);
}

void Lock(bool on) {
  // Called on every step of the flight: nothing to do is decided without the lock.
  if (on ? (g_locked.load() || !g_blocked.load(std::memory_order_acquire)) : !g_locked.load()) return;
  std::lock_guard<std::mutex> lock(g_cursor);
  if (!on) {
    if (g_locked.exchange(false)) ClipCursor(nullptr);
    return;
  }
  if (!g_blocked.load(std::memory_order_acquire) || g_locked.load() || !GameInFront()) return;
  POINT here{};
  if (!GetCursorPos(&here)) return;
  g_lock_spot = RECT{here.x, here.y, here.x + 1, here.y + 1};
  if (ClipCursor(&g_lock_spot)) g_locked.store(true);
}

State Get() {
  State state;
  state.supported = g_supported.load();
  state.installed = g_installed.load();
  state.blocked = g_blocked.load();
  state.locked = g_locked.load();
  state.key_reads = g_key_reads.load();
  state.key_reads_kept = g_key_reads_kept.load();
  state.cursor_reads = g_cursor_reads.load();
  state.cursor_reads_kept = g_cursor_reads_kept.load();
  state.clips = g_clips.load();
  state.clips_kept = g_clips_kept.load();
  state.moves = g_moves.load();
  state.moves_kept = g_moves_kept.load();
  state.registrations = g_registrations.load();
  state.registrations_kept = g_registrations_kept.load();
  state.front_reads = g_front_reads.load();
  state.front_reads_answered = g_front_reads_answered.load();
  std::lock_guard<std::mutex> lock(g_text);
  state.problem = g_problem;
  return state;
}

}  // namespace gta6d::game_input
