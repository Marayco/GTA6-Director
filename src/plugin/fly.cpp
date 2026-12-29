#include "plugin/game_window.h"
#include "plugin/fly.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>
#include <vector>

#include "core/cut_told.h"
#include "core/fly_camera.h"
#include "core/handheld.h"
#include "core/flight_keys.h"
#include "core/guarded_work.h"
#include "core/key_taps.h"
#include "core/keymap.h"
#include "core/shown_frame.h"
#include "plugin/director.h"
#include "plugin/exposure.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/game_input.h"
#include "plugin/gamepad.h"
#include "plugin/keys.h"
#include "plugin/light_hands.h"
#include "plugin/log.h"
#include "plugin/overlay.h"
#include "plugin/reshade.h"
#include "plugin/script_tick.h"
#include "kinhook/core/types.hpp"

namespace gta6d::fly {
namespace {

constexpr USHORT kUsagePageGeneric = 1;
constexpr USHORT kUsageMouse = 2;
constexpr USHORT kUsageKeyboard = 6;
constexpr float kNoRequest = -1.0f;
constexpr float kPadZoom = 7.0f;       // notches of the wheel a second, while a controller zooms
constexpr float kPadFast = 4.0f;       // as Shift
constexpr float kLookRate = 18.0f, kGentleLookRate = 9.0f, kPhoneLookRate = 12.5f;   // LookMotion's, a second

std::mutex g_control;            // Start and Stop, one at a time
std::thread g_thread;
HANDLE g_stop = nullptr;
std::atomic<bool> g_flying{false};

std::mutex g_state_mutex;
State g_state;
std::atomic<float> g_speed{6.0f};
std::atomic<uint32_t> g_speed_keyed{0};   // changes of the speed by its keys
std::atomic<float> g_fov_request{kNoRequest};   // a field of view asked for by command
std::atomic<bool> g_has_fov{false};
std::atomic<bool> g_hold{false};                // the hands on the mouse and keys do not steer
std::atomic<uint64_t> g_steps{0};               // steps taken and published, over all flights

constexpr float kLensWithoutOne = 55.0f;        // degrees, for a key placed on a flight that cannot zoom

std::mutex g_path_mutex;         // a move waiting to be taken
bool g_move_pending = false;
bool g_move_angles = false;
FlyPose g_move;
bool g_place_pending = false;    // a Place for the next step
FlyPose g_place;
float g_place_fov = 0;
bool g_place_cuts = false;       // one of the places asked for since the last step was a cut
bool g_place_opens = false;      // ... or the first view of a video's picture
bool g_roll_pending = false;     // a SetRoll for the next step, asked for after any place or turn that waits with it
float g_roll = 0;
// The order the move and the place were asked in: a step takes them in that order.
unsigned long long g_asked = 0, g_move_asked = 0, g_place_asked = 0;

std::atomic<Tick> g_tick{nullptr};
std::atomic<bool> g_with_the_film{false};   // GoesWithTheFilm
std::atomic<bool> g_world_stands{false};    // WorldStands ...
std::atomic<float> g_world_ran{0.0f};       // ... and what it ran all the same, in the last tick
std::atomic<bool> g_view_changed{false};    // ViewChanged
std::atomic<bool> g_picture_taken{false};   // WorldStands
std::atomic<uint64_t> g_light_begun_at{0};  // GetTickCount64 when the light was begun anew last, by a cut too
std::atomic<bool> g_tells_cuts{kTellsCuts};
std::atomic<uint64_t> g_cuts_told{0}, g_lights_begun{0};
std::atomic<float> g_held_wheel{0.0f};
std::atomic<bool> g_steering{false};
std::atomic<bool> g_by_pad{false};          // a controller moves the camera this moment
std::atomic<int> g_pad_steps{0};            // the presses of its buttons for the next step: the speed's,
std::atomic<bool> g_pad_level{false};       // and levelling the camera
// The mouse buttons as the raw input reports them: left, right, middle. Read from the raw
// input rather than the system's key state, which legacy-free input may leave behind.
std::atomic<bool> g_button[3] = {};
// Whether the mouse is taken without legacy messages (`fly legacy off`). It is not by
// default: without them a click on the game's window does not bring it to the front (seen
// in the game, 2026-12-06: the editor stayed out of reach after clicking back into it), and
// the game reads the mouse through raw input and its polling calls, which are held back
// (plugin/game_input.h), not through the messages.
std::atomic<bool> g_no_legacy{false};
// Asks the flight to register its raw input again at once (the legacy switch changed), and
// how many such asks it has carried out.
std::atomic<uint64_t> g_retake_asked{0};
std::atomic<uint64_t> g_retake_done{0};

// Whether the keyboard is taken without legacy messages. It is, in this game: Vodka reads the keys
// for the game from its window's key messages, so while the director flies they must not
// arrive, or W A S D walk the player and Esc opens the game's menu under the editor. The plugin
// itself reads the keys from the raw input and the system's key state, which both go on.
std::atomic<bool> g_keys_no_legacy{true};

DWORD MouseFlags() { return RIDEV_INPUTSINK | (g_no_legacy.load() ? RIDEV_NOLEGACY : 0); }
DWORD KeyboardFlags() { return RIDEV_INPUTSINK | (g_keys_no_legacy.load() ? RIDEV_NOLEGACY : 0); }

// The raw input registrations, one change at a time: the flight taking the mouse and the
// keyboard and giving them back, and the host's own RegisterRawInputDevices calls, which
// plugin/game_input.h carries out or keeps under this lock. Its holders call nothing that
// waits for a window's thread, so a window's thread may wait for it.
std::mutex g_registration;
// Changed under g_registration: the flight's window is registered for the raw mouse and
// keyboard, from the moment it took them to the moment it begins to give them back.
std::atomic<bool> g_holds{false};
// Under g_registration: what the host last asked for its raw mouse ([0]) and keyboard ([1]),
// found registered when the flight took them or asked for since. Carried out when the flight
// gives them back, then forgotten.
struct HostWish {
  bool registered = false;
  RAWINPUTDEVICE device{};
};
HostWish g_host[2];
std::atomic<uint32_t> g_host_count{0};   // of g_host, those registered: for the state and the log
std::atomic<uint64_t> g_taken_back{0};
std::atomic<uint64_t> g_raw_messages{0};   // WM_INPUT messages the flight's window got, over all flights
std::atomic<uint64_t> g_raw_unread{0};     // ... whose data could not be read
std::atomic<uint64_t> g_raw_registered{0}; // times the flight registered its raw input   // times the flight had to take its raw input back from the host

// What came in through the flight's window, between the input thread and the step.
std::mutex g_input;

int HostIndex(USHORT usage) { return usage == kUsageKeyboard ? 1 : 0; }

// Under g_registration.
void CountHost() {
  uint32_t count = 0;
  for (const HostWish& wish : g_host) count += wish.registered ? 1u : 0u;
  g_host_count.store(count);
}

// The host's wishes, in the log: copied under the lock, written outside it.
void LogHostWish() {
  HostWish copy[2];
  {
    std::lock_guard<std::mutex> lock(g_registration);
    for (int i = 0; i < 2; ++i) copy[i] = g_host[i];
  }
  for (const HostWish& wish : copy) {
    if (!wish.registered) continue;
    log::Line("fly: the host's own registration: usage %u, flags 0x%lX, window %s", wish.device.usUsage,
              wish.device.dwFlags, kinhook::HexAddress(reinterpret_cast<uintptr_t>(wish.device.hwndTarget)).c_str());
  }
}

void AddTo(std::atomic<float>& total, float amount) {
  float now = total.load();
  while (!total.compare_exchange_weak(now, now + amount)) {
  }
}

// The flight's hands and its view. The window and the raw input belong to the input thread; what
// came in through them (the keys held, the mouse's way, the wheel, the presses) is written there
// and taken by the step on the game's script thread, both under g_input. The pose is the step's.
struct Session {
  PhoneLensMotion zoom;
  RollMotion roll;
  LookMotion look;
  WalkMotion walk;
  GlideMotion glide;
  CutsTold cuts;
  double walk_time = 0;
  float walk_mix = 0;
  bool floor_known = false;
  float floor_y = 0;
  FlyPose shown;
  uint64_t cuts_taken = 0;
  float fov = 0;
  HWND window = nullptr;
  bool input = false;                  // the raw mouse and keyboard were taken (the host's are in g_host)
  bool keys[256] = {};
  float mouse_x = 0;
  float mouse_y = 0;
  float wheel = 0;
  // Keys pressed since the last step, with the modifiers held at the time, in order: the step
  // asks the keymap what each one does (level, faster, slower).
  static constexpr int kMaxPresses = 16;
  Chord presses[kMaxPresses];
  int press_count = 0;
  // The person's keys (Settings > Keys, plugin/keys.h), taken again whenever they change.
  Keymap keymap;
  FlightHeldKeys held = HeldKeysOf(keymap);
  FlightSettings flight;
  uint64_t keys_revision = 0;
  uint64_t mouse_events = 0;
  uint64_t key_events = 0;
  FlyPose pose;
};

// A key or a mouse button went down: noted as held, and as a press (not the repeats of a key held
// down) with the modifiers held at the time. Raw input names Shift, Ctrl and Alt by their generic
// codes, as the keymap keeps them.
void KeyDown(Session* session, int key) {
  if (key <= 0 || key > 255) return;
  if (!session->keys[key] && session->press_count < Session::kMaxPresses) {
    Chord& chord = session->presses[session->press_count++];
    chord.key = key;
    chord.ctrl = session->keys[VK_CONTROL];
    chord.shift = session->keys[VK_SHIFT];
    chord.alt = session->keys[VK_MENU];
  }
  session->keys[key] = true;
}

// The middle and side buttons are keys too, for the flight's keys bound to them (Settings > Keys).
struct ButtonKey {
  USHORT down;
  USHORT up;
  int key;
};
constexpr ButtonKey kButtonKeys[] = {
    {RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_UP, VK_MBUTTON},
    {RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_4_UP, VK_XBUTTON1},
    {RI_MOUSE_BUTTON_5_DOWN, RI_MOUSE_BUTTON_5_UP, VK_XBUTTON2},
};

// While ReShade's menu is open the mouse and the keys are its own.
bool InFront() { return game_window::HasInputFocus() && !reshade::MenuOpen(); }

// The presses the editor may have missed (TakeTaps). Not those made while the right button steers: they are the flight's.
std::mutex g_taps_mutex;
KeyTaps g_taps;

void TapDown(const Session& session, int key) {
  if (g_button[1].load()) return;
  KeyTap tap;
  tap.key = key;
  tap.down_ms = static_cast<uint32_t>(GetMessageTime());
  tap.ctrl = session.keys[VK_CONTROL];
  tap.shift = session.keys[VK_SHIFT];
  tap.alt = session.keys[VK_MENU];
  POINT at{};
  if (GetCursorPos(&at)) {
    tap.x = at.x;
    tap.y = at.y;
  }
  std::lock_guard<std::mutex> lock(g_taps_mutex);
  g_taps.Down(tap);
}

void TapUp(int key) {
  std::lock_guard<std::mutex> lock(g_taps_mutex);
  g_taps.Up(key);
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
  if (message == WM_INPUT) {
    auto* session = reinterpret_cast<Session*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    std::lock_guard<std::mutex> hands(g_input);
    RAWINPUT input{};
    UINT size = sizeof(input);
    g_raw_messages.fetch_add(1, std::memory_order_relaxed);
    const bool read =
        GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER)) !=
        static_cast<UINT>(-1);
    if (!read) g_raw_unread.fetch_add(1, std::memory_order_relaxed);
    if (session && read && !InFront()) {
      for (auto& button : g_button) button.store(false);
      std::fill(std::begin(session->keys), std::end(session->keys), false);
      session->press_count = 0;
      session->wheel = session->mouse_x = session->mouse_y = 0;
      std::lock_guard<std::mutex> lock(g_taps_mutex);
      g_taps.Clear();
    } else if (session && read) {
      if (input.header.dwType == RIM_TYPEMOUSE) {
        const RAWMOUSE& mouse = input.data.mouse;
        if (!(mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) {
          session->mouse_x += static_cast<float>(mouse.lLastX);
          session->mouse_y += static_cast<float>(mouse.lLastY);
        }
        const USHORT b = mouse.usButtonFlags;
        if (b & RI_MOUSE_LEFT_BUTTON_DOWN) g_button[0].store(true);
        if (b & RI_MOUSE_LEFT_BUTTON_UP) g_button[0].store(false);
        if (b & RI_MOUSE_LEFT_BUTTON_DOWN) TapDown(*session, VK_LBUTTON);
        if (b & RI_MOUSE_LEFT_BUTTON_UP) TapUp(VK_LBUTTON);
        if (b & RI_MOUSE_RIGHT_BUTTON_DOWN) {
          g_button[1].store(true);
          std::lock_guard<std::mutex> lock(g_taps_mutex);
          g_taps.ForgetHeld();
        }
        if (b & RI_MOUSE_RIGHT_BUTTON_UP) g_button[1].store(false);
        if (b & RI_MOUSE_MIDDLE_BUTTON_DOWN) g_button[2].store(true);
        if (b & RI_MOUSE_MIDDLE_BUTTON_UP) g_button[2].store(false);
        for (const ButtonKey& button : kButtonKeys) {
          if (b & button.down) KeyDown(session, button.key);
          if (b & button.up) session->keys[button.key] = false;
        }
        if (mouse.usButtonFlags & RI_MOUSE_WHEEL) {
          session->wheel += static_cast<float>(static_cast<SHORT>(mouse.usButtonData)) / static_cast<float>(WHEEL_DELTA);
        }
        ++session->mouse_events;
      } else if (input.header.dwType == RIM_TYPEKEYBOARD) {
        const RAWKEYBOARD& key = input.data.keyboard;
        if (key.VKey < 256) {
          if (key.Flags & RI_KEY_BREAK) {
            session->keys[key.VKey] = false;
            TapUp(key.VKey);
          } else {
            // A key held through the flight repeats after it: no press.
            const bool repeat = session->keys[key.VKey];
            KeyDown(session, key.VKey);
            if (!repeat) TapDown(*session, key.VKey);
          }
        }
        ++session->key_events;
      }
    }
    // Falls through: the system cleans up after a raw input message in DefWindowProc.
  }
  return DefWindowProcW(window, message, wparam, lparam);
}

// The process's raw mouse and keyboard registrations as they are now.
bool Registered(std::vector<RAWINPUTDEVICE>* out) {
  UINT count = 0;
  GetRegisteredRawInputDevices(nullptr, &count, sizeof(RAWINPUTDEVICE));
  std::vector<RAWINPUTDEVICE> all(count);
  if (count) {
    const UINT got = GetRegisteredRawInputDevices(all.data(), &count, sizeof(RAWINPUTDEVICE));
    if (got == static_cast<UINT>(-1)) return false;
    all.resize(got);
  }
  out->clear();
  for (const RAWINPUTDEVICE& device : all) {
    if (device.usUsagePage == kUsagePageGeneric && (device.usUsage == kUsageMouse || device.usUsage == kUsageKeyboard)) {
      out->push_back(device);
    }
  }
  return true;
}

// Points the process's raw mouse and keyboard at `session->window`, keeping the host's
// registrations found there as its wish (g_host). Called again while flying (every half second,
// and when the legacy switch changes), it takes them back from a host that registered itself
// anew past plugin/game_input.h (before its hook went in, or by another way), and keeps that
// newer registration as the wish. A mouse taken back has its buttons forgotten: their releases
// may have gone to the host, and a button left down here holds the editor's drag.
bool TakeInput(Session* session) {
  bool ours[2] = {};    // registered to the flight's window: mouse, keyboard
  bool right[2] = {};   // ... and with the flags the flight wants now
  bool mouse_back = false;
  bool keyboard_back = false;
  bool done = false;
  DWORD error = 0;
  {
    std::lock_guard<std::mutex> lock(g_registration);
    std::vector<RAWINPUTDEVICE> now;
    if (!Registered(&now)) return false;
    // A flight starts with no wish of the host's: what it has is found now.
    if (!session->input) {
      for (HostWish& wish : g_host) wish = HostWish{};
    }
    for (const RAWINPUTDEVICE& device : now) {
      const int i = HostIndex(device.usUsage);
      if (device.hwndTarget == session->window) {
        const DWORD wanted = device.usUsage == kUsageMouse ? MouseFlags() : KeyboardFlags();
        ours[i] = true;
        right[i] = device.dwFlags == wanted;
        continue;
      }
      g_host[i].registered = true;
      g_host[i].device = device;
    }
    CountHost();
    if (right[0] && right[1]) return true;
    mouse_back = session->input && !ours[0];
    keyboard_back = session->input && !ours[1];
    RAWINPUTDEVICE mine[2] = {};
    mine[0].usUsagePage = kUsagePageGeneric;
    mine[0].usUsage = kUsageMouse;
    mine[0].dwFlags = MouseFlags();
    mine[0].hwndTarget = session->window;
    mine[1] = mine[0];
    mine[1].usUsage = kUsageKeyboard;
    mine[1].dwFlags = KeyboardFlags();
    done = RegisterRawInputDevices(mine, 2, sizeof(RAWINPUTDEVICE)) != FALSE;
    g_raw_registered.fetch_add(1, std::memory_order_relaxed);
    if (done) {
      session->input = true;
      g_holds.store(true, std::memory_order_release);
    } else {
      error = GetLastError();
    }
  }
  // On the flight's own thread, which also handles its raw input: no release lands in between.
  if (mouse_back) {
    for (std::atomic<bool>& button : g_button) button.store(false);
  }
  if (mouse_back || keyboard_back) {
    g_taken_back.fetch_add(1);
    log::Line("fly: the host had registered its raw %s anew; %s",
              mouse_back ? (keyboard_back ? "mouse and keyboard" : "mouse") : "keyboard",
              done ? (mouse_back ? "taken back, the mouse buttons forgotten" : "taken back") : "could not take it back");
  }
  if (!done) {
    SetLastError(error);   // for the caller's message
    return false;
  }
  return true;
}

// Gives the raw mouse and keyboard back: the flight's registrations come out, and the host's
// wishes (what it had when the flight took them, or asked for since) are carried out.
void ReturnInput(Session* session) {
  if (!session->input) return;
  bool failed[2] = {};
  DWORD errors[2] = {};
  {
    std::lock_guard<std::mutex> lock(g_registration);
    g_holds.store(false, std::memory_order_release);
    RAWINPUTDEVICE remove[2] = {};
    remove[0].usUsagePage = kUsagePageGeneric;
    remove[0].usUsage = kUsageMouse;
    remove[0].dwFlags = RIDEV_REMOVE;
    remove[1] = remove[0];
    remove[1].usUsage = kUsageKeyboard;
    RegisterRawInputDevices(remove, 2, sizeof(RAWINPUTDEVICE));
    // One at a time, so that a wish the system refuses does not keep the other from it.
    for (int i = 0; i < 2; ++i) {
      if (!g_host[i].registered) continue;
      if (g_host[i].device.hwndTarget && !IsWindow(g_host[i].device.hwndTarget)) continue;   // its start window, gone since
      if (!RegisterRawInputDevices(&g_host[i].device, 1, sizeof(RAWINPUTDEVICE))) {
        failed[i] = true;
        errors[i] = GetLastError();
      }
    }
    for (HostWish& wish : g_host) wish = HostWish{};
    CountHost();
  }
  session->input = false;
  for (int i = 0; i < 2; ++i) {
    if (failed[i]) {
      log::Line("fly: could not give the raw %s back to the host (%lu)", i == 0 ? "mouse" : "keyboard", errors[i]);
    }
  }
}

// The poses the flight gave the game, each with the game's frame it was given in: the editor's
// marks in the picture are drawn with the one the picture was drawn from (Seen; core/seen_pose.h). Under
// g_state_mutex.
struct Presented {
  State base;
  FlyPose shown;
  double ms = 0;   // the performance counter's time
};
PoseHistory<Presented> g_given;
FlyPose g_shown;
// Script thread only. The unshifted session pose remains the basis for
// navigation, keys, and the next export sample.
struct Phone {
  float pace = 0;
  uint32_t seed = 0;
  double time = 0;
  float stride = -1;
  bool phone = false;
  float rattle = 0;
};
Phone g_phone;

struct ExhaustPulse {
  float position[3] = {};
  float strength = 0;
  double time = -10.0;
  uint32_t seed = 0;
};
constexpr int kMaxPulses = 8;
ExhaustPulse g_pulses[kMaxPulses];
int g_pulse_next = 0;
uint32_t g_pulse_seq = 0;
float g_burnout_pos[3] = {};
float g_burnout_slip = 0.0f;
uint64_t g_burnout_tick = 0;
uint64_t g_fly_tick = 0;
float g_last_flash_stimulus = 0.0f;
float g_last_smoke_stimulus = 0.0f;
std::atomic<int> g_seen_lag{-1};         // `fly lag`: so many frames behind the newest pose; -1 the frame in the picture
std::atomic<float> g_seen_shift{kNoShift};   // `fly shift`
// A sweep asked for by command (`fly sweep`): the camera turns at a steady rate, to measure the lag above.
std::atomic<float> g_sweep_rate{0};      // radians a second
std::atomic<ULONGLONG> g_sweep_until{0};

void Publish(const Session& session, bool flying, bool stepped = false) {
  std::lock_guard<std::mutex> lock(g_state_mutex);
  g_state.flying = flying;
  g_state.input = session.input;
  g_state.matrix = 0;
  for (int i = 0; i < 3; ++i) g_state.position[i] = session.pose.position[i];
  g_state.yaw = session.pose.yaw;
  g_state.pitch = session.pose.pitch;
  g_state.roll = session.pose.roll;
  g_state.fov = session.fov;
  g_state.cuts = session.cuts_taken;
  g_state.speed = g_speed.load();
  g_state.mouse_events = session.mouse_events;
  g_state.key_events = session.key_events;
  g_state.restored = g_host_count.load();
  g_shown = stepped ? session.shown : session.pose;
  LARGE_INTEGER now, hz;
  QueryPerformanceCounter(&now);
  QueryPerformanceFrequency(&hz);
  g_given.Push(game_clock::FrameOfTick(),
               {g_state, g_shown, static_cast<double>(now.QuadPart) * 1000.0 / static_cast<double>(hz.QuadPart)});
}

// The flight under way, for the step on the game's script thread: set by the input thread once it
// has the mouse and the keys, taken away before it gives them back. Under g_session_mutex.
std::mutex g_session_mutex;
Session* g_session = nullptr;
// The view has been read and the game draws from the director's camera (Start's job).
std::atomic<bool> g_camera_on{false};
// The character the flight holds where it is (Step). The script thread's own, as the game may have the person in another by
// the time it is let go.
natives::Entity g_frozen;
void LetTheFrozenGo() {
  if (game::Exists(g_frozen)) game::Freeze(g_frozen, false);
  g_frozen = {};
}

// What waits for the next step. Under g_path_mutex.
FlyAsked Asked() {
  FlyAsked asked;
  asked.move = g_move_pending;
  asked.move_angles = g_move_angles;
  asked.move_pose = g_move;
  asked.move_order = g_move_asked;
  asked.place = g_place_pending;
  asked.place_pose = g_place;
  asked.place_fov = g_place_fov;
  asked.place_cuts = g_place_cuts;
  asked.place_order = g_place_asked;
  return asked;
}

// One step, on the game's script thread: turn what was pressed and moved since the last step into a
// new pose, and place the director's camera there.
void Step(Session* session, float seconds) {
  // A move asked for by command, or a place, decides this step's pose;
  // the hands on the mouse and keys do not steer on a step that is placed.
  bool on_path = false, put = false;
  float path_fov = 0;
  CutsTold::Given given;
  {
    std::lock_guard<std::mutex> lock(g_path_mutex);
    if (g_move_pending || g_place_pending) {
      // In the order they were asked: a scrub's place used to undo a `fly to` asked after it.
      const FlyAsked asked = Asked();
      const FlyTaken taken = TakeAsked(session->pose, asked);
      session->pose = taken.pose;
      if (taken.placed || asked.move_angles) {
        session->roll.Reset();
        session->look.Reset();
      }
      put = taken.placed || asked.move;
      given.cut = taken.cuts;
      session->cuts_taken += taken.cuts ? 1 : 0;
      given.opens = g_place_opens;
      if (put) {
        session->walk.Reset();
        session->glide.Reset();
      }
      if (taken.placed) {
        path_fov = taken.fov;
        on_path = true;
      }
      g_move_pending = false;
      g_place_pending = g_place_cuts = g_place_opens = false;
    }
    if (g_roll_pending) {
      session->pose.roll = g_roll;
      session->roll.Reset();
      g_roll_pending = false;
    }
  }

  if (keys::Revision() != session->keys_revision) {
    session->keys_revision = keys::Revision();
    const Settings settings = keys::Get();
    session->keymap = settings.keys;
    session->held = HeldKeysOf(session->keymap);
    session->flight = settings.flight;
  }
  FlyInput input;
  float wheel = 0;
  const bool front = InFront();
  const bool right = front && g_button[1].load();
  const bool editor = g_hold.load(std::memory_order_acquire);
  const FlyRoute route = RouteFlyInput(front, right, editor);
  g_steering.store(route.steer, std::memory_order_release);
  // While the camera is flown the cursor stands still, so the editor's pointer is where it
  // was when the button comes up. It is let go of the moment the game is not in front, so the
  // cursor is never held for another window.
  game_input::Lock(route.steer);
  int speed_steps = 0;
  {
    std::lock_guard<std::mutex> hands(g_input);
    if (route.steer) {
      ReadHeldKeys(session->held, session->keys, &input);
      input.turn = session->mouse_x;
      input.look_up = session->flight.invert_mouse ? session->mouse_y : -session->mouse_y;   // raw y grows towards the user
    }
    // The flight's own presses since the last step (level the camera, fly faster or slower),
    // where the keymap says they are the flight's. None while Settings > Keys waits for a key.
    if (front && !keys::Capturing()) {
      for (int i = 0; i < session->press_count; ++i) {
        switch (FlightPressOf(session->keymap, session->presses[i], route.steer, editor)) {
          case FlightPress::Level:
            input.level = true;
            break;
          case FlightPress::Faster:
            ++speed_steps;
            break;
          case FlightPress::Slower:
            --speed_steps;
            break;
          default:
            break;
        }
      }
    }
    session->press_count = 0;
    if (route.lens) {
      wheel = session->wheel;
    } else if (front && session->wheel != 0) {
      AddTo(g_held_wheel, session->wheel);   // the editor's
    }
    // Away from the game, forget the keys held: their releases go elsewhere and nothing must be
    // stuck when it comes back. In front, the raw input keeps them right, so a key held before
    // the right button is pressed flies at once.
    if (!front) std::fill(std::begin(session->keys), std::end(session->keys), false);
    session->mouse_x = 0;
    session->mouse_y = 0;
    session->wheel = 0;
  }
  // A controller flies beside the mouse and the keys, over the editor too, and needs no button held for it. Not on a step
  // that is placed: what its sticks ask for is then left alone, as the mouse's is.
  PadFlight pad;
  if (PadState now; gamepad::Read(front, &now)) pad = FlightOf(now, session->flight.pad);
  // While the editor moves a light with them, nothing of all this steers the camera.
  const bool light = light_hands::Step(&input, &pad, &wheel, seconds, session->pose, session->fov, g_speed.load(), session->flight);
  if (on_path) pad = {};
  g_by_pad.store(!pad.idle(), std::memory_order_release);
  if (!pad.idle()) {
    input.forward += pad.forward;
    input.ahead = pad.ahead;
    input.right += pad.right;
    input.up += pad.up;
    input.roll = std::clamp(input.roll + pad.roll, -1.0f, 1.0f);
    if (pad.fast && input.speed_scale == 1.0f) input.speed_scale = kPadFast;
    wheel += pad.zoom * kPadZoom * std::clamp(seconds, 0.0f, 0.1f);
  }
  if (g_pad_level.exchange(false) && !light) input.level = true;
  const int pad_steps = g_pad_steps.exchange(0);
  // Minus and plus change the speed whenever the flight is in front, over the editor too, as in MGSV
  // Director, but not while a field of the editor takes the keys. The editor says the new speed
  // (SpeedKeyed).
  if (editor && director::Typing()) speed_steps = 0;
  speed_steps += pad_steps;
  if (speed_steps != 0) {
    g_speed.store(StepFlySpeed(g_speed.load(), speed_steps));
    g_speed_keyed.fetch_add(1, std::memory_order_release);
  }

  // The field of view is the flight's own: the wheel, a command or the film changes it.
  {
    const float asked = g_fov_request.exchange(kNoRequest);
    if (on_path || !g_phone.phone) session->zoom = {};
    float wanted = session->fov;
    if (on_path) {
      // A field of view asked for after the place was (SetFov) is the newer word.
      if (path_fov > 0) {
        wanted = StepFlyFov(path_fov, 0);
      } else if (asked != kNoRequest) {
        wanted = StepFlyFov(asked, 0);
      }
    } else {
      if (asked != kNoRequest) wanted = StepFlyFov(asked, 0);
      if (g_phone.phone) {
        if (asked != kNoRequest) session->zoom.target = std::clamp(PhoneZoom(wanted), .5f, 8.f);
        wanted = session->zoom.Step(session->fov, wheel, seconds);
      } else if (wheel != 0) {
        wanted = StepFlyFov(wanted, wheel);
      }
    }
    session->fov = wanted;
  }

  if (!on_path && GetTickCount64() < g_sweep_until.load(std::memory_order_relaxed)) {
    session->pose.yaw += g_sweep_rate.load(std::memory_order_relaxed) * seconds;
    session->look.Reset();
  }
  if (!on_path) {
    const float previous_y = session->pose.position[1];
    FlyTuning tuning;
    tuning.speed = g_speed.load();
    tuning.radians_per_count *= FlyLookScale(session->fov);
    const float roll_input = input.roll;
    const bool level_input = input.level;
    // In radians: the mouse's counts, and what a controller's stick turns in this step.
    const float pad_look = std::clamp(seconds, 0.0f, 0.1f) * FlyLookScale(session->fov);
    const float turn_input = input.turn * tuning.radians_per_count * session->flight.mouse + pad.turn * pad_look;
    const float look_up_input = input.look_up * tuning.radians_per_count * session->flight.mouse + pad.look_up * pad_look;
    input.roll = 0;
    input.level = false;
    input.turn = 0;
    input.look_up = 0;
    // Smooth mouse look first so WASD moves along the smoothed heading.
    const bool gentle = session->flight.gentle;
    const float look_rate = g_phone.phone ? kPhoneLookRate : gentle ? kGentleLookRate : kLookRate;
    session->look.Step(&session->pose.yaw, &session->pose.pitch, turn_input, look_up_input, seconds, 1.0f,
                       tuning.pitch_limit, look_rate);
    if (g_phone.pace > 0) {
      session->walk_mix = session->walk.Step(&session->pose, input, seconds, 1.4f * g_phone.pace);
      session->glide.Reset();
    } else {
      session->walk.Reset();
      const FlyPose before = session->pose;
      session->pose = StepFly(before, input, seconds, tuning);
      if (gentle) {
        session->glide.Step(before, &session->pose, seconds);
      } else {
        session->glide.Reset();
      }
    }
    session->pose.roll = session->roll.Step(session->pose.roll, roll_input, level_input, seconds, tuning.roll_rate);
    if (g_phone.phone) {
      // Probe locally so a garage roof or bridge above us is not the floor.
      float floor = 0;
      if (game::Ground(session->pose.position, &floor, previous_y + 0.65f)) {
        session->floor_y = floor;
        session->floor_known = true;
      }
      const float limit = session->floor_known ? session->floor_y + 0.32f : previous_y;
      session->pose.position[1] = std::max(session->pose.position[1], limit);
    } else {
      session->floor_known = false;
    }
  } else {
    session->roll.Reset();
    session->look.Reset();
    session->walk.Reset();
    session->glide.Reset();
    session->floor_known = false;
  }

  session->shown = session->pose;
  if (g_phone.pace > 0) {
    float stride = g_phone.stride;
    double time = g_phone.time;
    if (stride < 0) {
      if (session->walk_mix < 0.01f) session->walk_time = time;
      session->walk_time += seconds;
      time = session->walk_time;
      stride = session->walk_mix;
    } else {
      session->walk_mix = 0;
    }
    HandheldMove move = PhoneWalkAt(time, g_phone.pace, g_phone.seed, stride);
    const auto grip = PhoneGripAt(g_phone.time, session->fov, g_phone.seed, stride);
    move.yaw += grip.yaw;
    move.pitch += grip.pitch;
    move.roll += grip.roll;
    session->shown = WithHandheld(session->pose, move);
  } else {
    session->walk_mix = 0;
  }
  // Exhaust pop shockwave & burnout rumble (distance-attenuated at the camera).
  ++g_fly_tick;
  {
    const double now = g_phone.time;
    const bool burnout_fresh = g_burnout_slip > 0.01f && g_fly_tick <= g_burnout_tick + 2;
    float flash_stim = 0.0f;
    HandheldMove shock;
    for (const auto& pulse : g_pulses) {
      if (!(pulse.strength > 0.0f)) continue;
      const double age = now - pulse.time;
      if (age < 0.0 || age >= 0.34) continue;
      const float falloff = AcousticFalloff(session->shown.position, pulse.position);
      if (age < 0.20) {
        const float env = std::exp(-12.0f * static_cast<float>(age));
        flash_stim = std::max(flash_stim, std::clamp(pulse.strength * falloff * env * 1.4f, 0.0f, 1.0f));
      }
      if (g_phone.rattle > 0.001f) {
        const HandheldMove m = ShockwaveAt(age, session->shown.position, pulse.position, pulse.strength, g_phone.rattle,
                                           pulse.seed);
        shock.yaw += m.yaw;
        shock.pitch += m.pitch;
        shock.roll += m.roll;
        for (int i = 0; i < 3; ++i) shock.position[i] += m.position[i];
      }
    }
    float smoke_stim = 0.0f;
    if (burnout_fresh) {
      const float falloff = AcousticFalloff(session->shown.position, g_burnout_pos);
      smoke_stim = std::clamp(g_burnout_slip * falloff * 1.3f, 0.0f, 1.0f);
      if (g_phone.rattle > 0.001f) {
        const HandheldMove r = BurnoutRumbleAt(now, session->shown.position, g_burnout_pos, g_burnout_slip,
                                               g_phone.rattle, g_phone.seed);
        shock.yaw += r.yaw;
        shock.pitch += r.pitch;
        shock.roll += r.roll;
        for (int i = 0; i < 3; ++i) shock.position[i] += r.position[i];
      }
    }
    g_last_flash_stimulus = flash_stim;
    g_last_smoke_stimulus = smoke_stim;
    if (g_phone.rattle > 0.001f) session->shown = WithHandheld(session->shown, shock);
  }
  game::View view;
  for (int i = 0; i < 3; ++i) view.position[i] = session->shown.position[i];
  view.yaw = session->shown.yaw;
  view.pitch = session->shown.pitch;
  view.roll = session->shown.roll;
  view.fov = session->fov;
  given.pose = session->pose;
  given.placed = put;
  given.stands = g_world_stands.load(std::memory_order_acquire);
  given.ran = g_world_ran.exchange(0.0f, std::memory_order_relaxed);   // once: a tick that cannot have the film says nothing
  given.changed = g_view_changed.exchange(false, std::memory_order_relaxed);
  given.taken = g_picture_taken.load(std::memory_order_relaxed);
  const CutsTold::Told told = session->cuts.Step(given);
  const bool tells = g_tells_cuts.load(std::memory_order_relaxed);
  const bool begun = tells && told.anew && exposure::BeginAnew();
  // Where the game's order is not known a cut does it, for a camera that moves: of one that rests the game takes it back.
  const bool cut = tells && (told.cut || (told.anew && !begun));
  if (cut) g_cuts_told.fetch_add(1, std::memory_order_relaxed);
  if (begun) g_lights_begun.fetch_add(1, std::memory_order_relaxed);
  if (cut || begun) g_light_begun_at.store(GetTickCount64(), std::memory_order_relaxed);
  game::camera::Set(view, cut);
  game::camera::KeepUp(view);
  // The world is loaded around the camera, and the player stays where the flight found him.
  game::Focus(view.position);
  // While the game has nobody for the person, as between two characters, the one held before is still to be let go.
  if (const natives::Entity player = game::Player(); player.valid()) {
    g_frozen = player;
    game::Freeze(g_frozen, true);
  }
}

// Every frame of the game, on its script thread (script_tick): the film's tick, then the flight's
// step. Nothing while no flight is under way.
void FrameStep(float seconds) {
  if (!g_camera_on.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(g_session_mutex);
  if (!g_session) return;
  gamepad::HoldTheGames();
  // Before the director's tick: that may hide the one the game went away from, and hold it itself.
  if (const natives::Entity player = game::Player(); player.valid() && !(player == g_frozen)) LetTheFrozenGo();
  if (const Tick tick = g_tick.load(std::memory_order_acquire)) tick(seconds);
  Step(g_session, g_with_the_film.load(std::memory_order_acquire) ? static_cast<float>(game_clock::Last().frame) : seconds);
  Publish(*g_session, true, true);
  g_steps.fetch_add(1);
}

// The input thread: a window of its own that the process's raw mouse and keyboard are pointed at.
void Run(HANDLE ready, bool* started, std::string* error) {
  Session session;
  bool ok = true;
  wchar_t class_name[64];
  swprintf_s(class_name, L"Gta6dFly-%lu-%p", GetCurrentProcessId(), static_cast<void*>(&session));
  WNDCLASSW cls{};
  cls.lpfnWndProc = WindowProc;
  cls.hInstance = GetModuleHandleW(nullptr);
  cls.lpszClassName = class_name;
  {
    // What the last flight heard and no frame took is not this one's.
    std::lock_guard<std::mutex> lock(g_taps_mutex);
    g_taps.Clear();
  }
  char why[kWhyRoom] = "";
  const bool tried = RunWork([&] {
  if (!RegisterClassW(&cls)) {
    ok = false;
    *error = "cannot register a window class (" + std::to_string(GetLastError()) + ")";
  }
  if (ok) {
    session.window = CreateWindowExW(0, class_name, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, cls.hInstance, nullptr);
    if (!session.window) {
      ok = false;
      *error = "cannot create the input window (" + std::to_string(GetLastError()) + ")";
      UnregisterClassW(class_name, cls.hInstance);
    }
  }
  if (ok) {
    SetWindowLongPtrW(session.window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&session));
    if (!TakeInput(&session)) {
      ok = false;
      *error = "cannot take the mouse and keyboard (" + std::to_string(GetLastError()) + ")";
      DestroyWindow(session.window);
      UnregisterClassW(class_name, cls.hInstance);
    }
  }
  }, why);
  if (!tried) {
    if (session.window) DestroyWindow(session.window);
    UnregisterClassW(class_name, cls.hInstance);
    ok = false;
    *error = why;
  }
  *started = ok;
  if (ok) {
    g_fov_request.store(kNoRequest);
    g_has_fov.store(true);
    std::lock_guard<std::mutex> lock(g_session_mutex);
    g_session = &session;
  }
  SetEvent(ready);   // `started` and `error` belong to the caller again from here
  if (!ok) return;

  log::Line("fly: the mouse and the keys are the flight's; %u raw input registrations of the host set aside",
            static_cast<unsigned>(g_host_count.load()));
  RunWork([] { LogHostWish(); });
  uint64_t retakes = g_retake_asked.load();
  ULONGLONG next_check = GetTickCount64() + 500;
  for (;;) {
    const DWORD woke = MsgWaitForMultipleObjects(1, &g_stop, FALSE, 50, QS_ALLINPUT);
    if (woke == WAIT_OBJECT_0) break;
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    const uint64_t asked = g_retake_asked.load();
    if (GetTickCount64() >= next_check || asked != retakes) {
      next_check = GetTickCount64() + 500;
      RunWork([&] { TakeInput(&session); });   // no memory to look: the next look is in half a second
      retakes = asked;
      g_retake_done.store(asked);
    }
  }
  {
    // No step is inside the session after this.
    std::lock_guard<std::mutex> lock(g_session_mutex);
    g_session = nullptr;
  }
  // The cursor first: whatever happens to the rest, it is never left held.
  game_input::Lock(false);
  ReturnInput(&session);
  DestroyWindow(session.window);
  UnregisterClassW(class_name, cls.hInstance);
  g_flying.store(false);
  g_has_fov.store(false);
  {
    // A move belonged to this flight.
    std::lock_guard<std::mutex> lock(g_path_mutex);
    g_move_pending = false;
    g_place_pending = g_place_cuts = g_place_opens = false;
    g_roll_pending = false;
  }
  g_held_wheel.store(0.0f);
  g_steering.store(false);
  g_by_pad.store(false);
  g_pad_steps.store(0);
  g_pad_level.store(false);
  for (std::atomic<bool>& button : g_button) button.store(false);
  Publish(session, false);
  log::Line("fly: stopped and gave the input back");
}

// Stops the input thread. Under g_control.
void StopInput() {
  if (!g_thread.joinable()) return;
  SetEvent(g_stop);
  g_thread.join();
}

}  // namespace

void Init() {
  g_speed.store(keys::Get().flight.speed);
  script_tick::AddFrame(&FrameStep, "the flight and the director");
}

bool Start(std::string* error) {
  std::lock_guard<std::mutex> lock(g_control);
  if (g_flying.load()) {
    *error = "already flying";
    return false;
  }
  if (g_thread.joinable()) g_thread.join();   // a flight that ended by itself
  g_hold.store(false);                        // a new flight starts with the hands on
  if (!g_stop) g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  const HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!g_stop || !ready) {
    *error = "cannot create an event";
    if (ready) CloseHandle(ready);
    return false;
  }
  ResetEvent(g_stop);
  bool started = false;
  char why[kWhyRoom] = "";
  if (!RunWork([&] { g_thread = std::thread(Run, ready, &started, error); }, why)) {
    CloseHandle(ready);
    *error = why;
    return false;
  }
  WaitForSingleObject(ready, INFINITE);
  CloseHandle(ready);
  if (!started) {
    g_thread.join();
    return false;
  }
  // The view the game draws now becomes the director's camera, on the game's script thread.
  std::string failed;
  std::string waited;
  const bool ran = script_tick::Run(
      [&failed] {
        game::View view;
        if (!game::RenderedView(&view)) {
          failed = "the game's view cannot be read";
          return;
        }
        if (!(view.fov >= 1.0f && view.fov <= 179.0f)) view.fov = kLensWithoutOne;
        // The director's camera flies level: the game's own may be tipped a little.
        view.roll = 0;
        if (!game::camera::On(view, &failed)) {
          if (failed.empty()) failed = "the game made no camera";
          return;
        }
        std::lock_guard<std::mutex> session_lock(g_session_mutex);
        if (!g_session) {
          failed = "the flight's input went away";
          return;
        }
        for (int i = 0; i < 3; ++i) g_session->pose.position[i] = view.position[i];
        g_session->pose.yaw = view.yaw;
        g_session->pose.pitch = view.pitch;
        g_session->pose.roll = 0;
        g_session->fov = view.fov;
        {
          std::lock_guard<std::mutex> state_lock(g_state_mutex);
          g_given.Clear();   // the last flight's: this one's marks are not drawn from where that one ended
        }
        Publish(*g_session, true);
        log::Line("fly: flying the director's camera from (%.2f, %.2f, %.2f), field of view %.1f", view.position[0],
                  view.position[1], view.position[2], view.fov);
      },
      3000, &waited);
  if (!ran || !failed.empty()) {
    *error = ran ? failed : waited;
    StopInput();
    return false;
  }
  g_flying.store(true);
  g_camera_on.store(true, std::memory_order_release);
  return true;
}

void Stop() {
  std::lock_guard<std::mutex> lock(g_control);
  if (!g_thread.joinable()) return;
  // The game draws from its own camera again and the player may move; then the hands are let go.
  g_camera_on.store(false, std::memory_order_release);
  const auto give_back = [] {
    game::camera::Off();
    game::ClearFocus();
    LetTheFrozenGo();
    game::Freeze(game::Player(), false);
    // The world's floor as the game has it: the director's ticks have ended, none lowers it again.
    game::SmallestStep(-1.0f);
  };
  std::string waited;
  const bool ran = script_tick::Run(give_back, 3000, &waited);
  if (!ran) {
    // As soon as the scripts run again. A flight begun by then has its camera made by a job after this one.
    log::Line("fly: the director's camera goes later: %s", waited.c_str());
    script_tick::Post(give_back);
  }
  StopInput();
}

void PhoneWalk(float pace, uint32_t seed, double film_seconds, float stride, bool phone, float rattle) {
  g_phone = {pace, seed, film_seconds, stride, phone, std::clamp(rattle, 0.0f, 1.0f)};
}

void PulseExhaust(const float position[3], float strength) {
  ExhaustPulse& p = g_pulses[g_pulse_next];
  g_pulse_next = (g_pulse_next + 1) % kMaxPulses;
  for (int i = 0; i < 3; ++i) p.position[i] = position[i];
  p.strength = std::clamp(strength, 0.0f, 1.5f);
  p.time = g_phone.time;
  p.seed = ++g_pulse_seq;
}

void ReportBurnout(const float position[3], float slip_strength) {
  if (!(slip_strength > 0.01f)) return;
  if (g_fly_tick > g_burnout_tick + 1 || slip_strength >= g_burnout_slip) {
    for (int i = 0; i < 3; ++i) g_burnout_pos[i] = position[i];
    g_burnout_slip = std::clamp(slip_strength, 0.0f, 1.0f);
    g_burnout_tick = g_fly_tick;
  }
}

void OpticsStimulus(float* flash_pulse, float* smoke_near) {
  if (flash_pulse) *flash_pulse = g_last_flash_stimulus;
  if (smoke_near) *smoke_near = g_last_smoke_stimulus;
}

bool CameraOn() { return g_camera_on.load(std::memory_order_acquire); }

double SeenMoment() {
  const int lag = g_seen_lag.load(std::memory_order_relaxed);
  if (lag < 0) return std::max(0.0, overlay::MomentInPicture() + (SeenShift() != kNoShift ? SeenShift() : overlay::PicturesEach() > 1 ? kGeneratedShift : 0.0));
  const uint64_t newest = game_clock::FrameOfTick();
  return static_cast<double>(newest - std::min(newest, static_cast<uint64_t>(lag)));
}
uint64_t SeenFrame() { return static_cast<uint64_t>(SeenMoment()); }

State Seen(bool without_phone) {
  State state = Get();
  std::lock_guard<std::mutex> lock(g_state_mutex);
  Presented given{g_state, g_shown};
  if (without_phone) {
    g_given.Seen(SeenFrame(), &given);
    std::copy_n(given.base.position, 3, state.position);
    state.yaw = given.base.yaw;
    state.pitch = given.base.pitch;
    state.roll = given.base.roll;
    state.fov = given.base.fov;
    return state;
  }
  Presented next = given;
  float part = 0;
  g_given.Around(SeenMoment(), &given, &next, &part);
  const FlyPose pose = PoseBetween(given.shown, next.shown, part);
  std::copy_n(pose.position, 3, state.position);
  state.yaw = pose.yaw;
  state.pitch = pose.pitch;
  state.roll = pose.roll;
  // Another lens from one frame to the next is a cut, as in PoseBetween: the nearer one then.
  const float wider = next.base.fov - given.base.fov;
  state.fov = std::fabs(wider) > 3.0f ? (part < 0.5f ? given.base.fov : next.base.fov) : given.base.fov + wider * part;
  return state;
}

void SetSeenLag(int frames) { g_seen_lag.store(std::clamp(frames, -1, 8), std::memory_order_relaxed); }
int GivenLately(GivenPose* out, int most) {
  std::lock_guard<std::mutex> lock(g_state_mutex);
  int n = 0;
  for (Presented given; n < most && g_given.Back(static_cast<size_t>(n), &given, &out[n].frame); ++n) {
    out[n].yaw = given.shown.yaw;
    out[n].ms = given.ms;
  }
  return n;
}
int SeenLag() { return g_seen_lag.load(std::memory_order_relaxed); }
void SetSeenShift(float frames) { g_seen_shift.store(frames == kNoShift ? kNoShift : std::clamp(frames, -4.0f, 4.0f), std::memory_order_relaxed); }
float SeenShift() { return g_seen_shift.load(std::memory_order_relaxed); }

void Sweep(float degrees_a_second, float seconds) {
  g_sweep_rate.store(degrees_a_second * 3.14159265f / 180.0f, std::memory_order_relaxed);
  g_sweep_until.store(GetTickCount64() + static_cast<ULONGLONG>(std::max(0.0f, seconds) * 1000.0f), std::memory_order_relaxed);
}

State Get() {
  std::lock_guard<std::mutex> lock(g_state_mutex);
  State state = g_state;
  state.flying = g_flying.load();
  state.speed = g_speed.load();
  state.held = g_hold.load();
  state.steering = g_steering.load() && !light_hands::On();   // a light has the hands: the camera stands still
  state.by_pad = g_by_pad.load();
  uint32_t buttons = 0;
  for (int i = 0; i < 3; ++i) {
    if (g_button[i].load()) buttons |= 1u << i;
  }
  state.buttons = buttons;
  state.retakes = g_taken_back.load();
  return state;
}

State Coming() {
  State state = Get();
  std::lock_guard<std::mutex> lock(g_path_mutex);
  FlyPose pose;
  std::copy_n(state.position, 3, pose.position);
  pose.yaw = state.yaw;
  pose.pitch = state.pitch;
  pose.roll = state.roll;
  const FlyTaken taken = TakeAsked(pose, Asked());
  std::copy_n(taken.pose.position, 3, state.position);
  state.yaw = taken.pose.yaw;
  state.pitch = taken.pose.pitch;
  state.roll = g_roll_pending ? g_roll : taken.pose.roll;
  state.cuts += taken.cuts ? 1 : 0;
  if (const float fov = taken.fov > 0 ? taken.fov : g_fov_request.load(); fov > 0) state.fov = StepFlyFov(fov, 0);
  return state;
}

RawState Raw() {
  RawState raw;
  raw.messages = g_raw_messages.load();
  raw.unread = g_raw_unread.load();
  raw.registered = g_raw_registered.load();
  UINT count = 0;
  GetRegisteredRawInputDevices(nullptr, &count, sizeof(RAWINPUTDEVICE));
  std::vector<RAWINPUTDEVICE> all(count);
  if (count) {
    const UINT got = GetRegisteredRawInputDevices(all.data(), &count, sizeof(RAWINPUTDEVICE));
    all.resize(got == static_cast<UINT>(-1) ? 0 : got);
  }
  for (const RAWINPUTDEVICE& device : all) {
    RawState::Device one;
    one.page = device.usUsagePage;
    one.usage = device.usUsage;
    one.flags = device.dwFlags;
    one.window = reinterpret_cast<uintptr_t>(device.hwndTarget);
    if (device.hwndTarget) {
      DWORD pid = 0;
      one.thread = GetWindowThreadProcessId(device.hwndTarget, &pid);
      char name[128] = {};
      GetClassNameA(device.hwndTarget, name, sizeof(name));
      one.window_class = name;
    }
    raw.devices.push_back(one);
  }
  return raw;
}

bool Steering() { return g_steering.load(std::memory_order_acquire); }

void StepSpeed(int steps) { g_pad_steps.fetch_add(steps); }
void Level() { g_pad_level.store(true); }

bool ButtonDown(int button) { return button >= 0 && button < 3 && g_flying.load() && g_button[button].load(); }

std::mutex& RegistrationLock() { return g_registration; }

bool HoldsInput() { return g_holds.load(std::memory_order_acquire); }

void KeepHostWish(uint16_t usage, uint32_t flags, uintptr_t window) {
  if (usage != kUsageMouse && usage != kUsageKeyboard) return;
  HostWish& wish = g_host[HostIndex(usage)];
  if (flags & RIDEV_REMOVE) {
    wish = HostWish{};
  } else {
    wish.registered = true;
    wish.device.usUsagePage = kUsagePageGeneric;
    wish.device.usUsage = usage;
    wish.device.dwFlags = flags;
    wish.device.hwndTarget = reinterpret_cast<HWND>(window);
  }
  CountHost();
}

bool SetLegacy(bool legacy) {
  g_no_legacy.store(!legacy);
  if (!g_flying.load()) return false;
  // The flight registers its raw input again on its next step; wait for that.
  const uint64_t asked = g_retake_asked.fetch_add(1) + 1;
  for (int i = 0; i < 250 && g_flying.load() && g_retake_done.load() < asked; ++i) Sleep(2);
  return g_retake_done.load() >= asked;
}

bool Legacy() { return !g_no_legacy.load(); }

bool SetKeyMessages(bool legacy) {
  g_keys_no_legacy.store(!legacy);
  if (!g_flying.load()) return false;
  const uint64_t asked = g_retake_asked.fetch_add(1) + 1;
  for (int i = 0; i < 250 && g_flying.load() && g_retake_done.load() < asked; ++i) Sleep(2);
  return g_retake_done.load() >= asked;
}

bool KeyMessages() { return !g_keys_no_legacy.load(); }

void Hold(bool hold) { g_hold.store(hold, std::memory_order_release); }

void SetSpeed(float metres_per_second) {
  if (!std::isfinite(metres_per_second)) return;
  g_speed.store(StepFlySpeed(metres_per_second, 0));
}

uint32_t SpeedKeyed() { return g_speed_keyed.load(std::memory_order_acquire); }

float Speed() { return g_speed.load(); }

bool SetFov(float degrees) {
  if (!std::isfinite(degrees) || !g_flying.load() || !g_has_fov.load()) return false;
  // The later word wins: a place still waiting for the flight's next step keeps its pose and
  // leaves the field of view to this (it used to take this request with it and drop it, which
  // lost a zoom asked for right after a key was set).
  std::lock_guard<std::mutex> lock(g_path_mutex);
  if (g_place_pending) g_place_fov = 0.0f;
  g_fov_request.store(StepFlyFov(degrees, 0));
  return true;
}

void SetRoll(float radians) {
  if (!std::isfinite(radians) || !g_flying.load()) return;
  std::lock_guard<std::mutex> lock(g_path_mutex);
  g_roll = radians;
  g_roll_pending = true;
}

bool MoveTo(const float position[3], const float* angles, std::string* error) {
  if (!g_flying.load()) {
    *error = "not flying: there is no camera to move";
    return false;
  }
  uint64_t before = 0;
  {
    std::lock_guard<std::mutex> lock(g_path_mutex);
    for (int i = 0; i < 3; ++i) g_move.position[i] = position[i];
    g_move_angles = angles != nullptr;
    if (angles) {
      const float limit = FlyTuning().pitch_limit;
      g_move.yaw = angles[0];
      g_move.pitch = std::max(-limit, std::min(limit, angles[1]));
      g_move.roll = angles[2];
      g_roll_pending = false;   // the later word
    }
    g_move_pending = true;
    g_move_asked = ++g_asked;
    before = g_steps.load();
  }
  // A step that was under way when the move was asked for may publish without it; the one
  // after has taken it.
  // Up to five seconds: the frame after a far move can take long (the game loads what the camera now
  // sees), and half a second said "the flight ended" of moves that were taken (2026-12-16).
  const DWORD started = GetTickCount();
  while (g_flying.load() && g_steps.load() < before + 2 && GetTickCount() - started < 5000) Sleep(2);
  std::lock_guard<std::mutex> lock(g_path_mutex);
  if (g_move_pending) {
    g_move_pending = false;
    *error = g_flying.load() ? "the flight did not take the move in five seconds: the game stands" : "the flight ended before it took the move";
    return false;
  }
  return true;
}

void Place(const float position[3], const float angles[3], float fov, bool cuts, bool opens) {
  if (!g_flying.load()) return;
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(position[i]) || !std::isfinite(angles[i])) return;
  }
  std::lock_guard<std::mutex> lock(g_path_mutex);
  for (int i = 0; i < 3; ++i) g_place.position[i] = position[i];
  // Not the hands' limit, which is a little less: a view a little aside of one that looks straight down is past it.
  constexpr float limit = 1.5707963f;
  g_place.yaw = angles[0];
  g_place.pitch = std::max(-limit, std::min(limit, angles[1]));
  g_place.roll = angles[2];
  if (!(fov < 0) || !g_place_pending) g_place_fov = std::isfinite(fov) && fov > 0 ? fov : 0.0f;
  if (g_place_fov > 0) g_fov_request.store(kNoRequest);   // and a place's field of view over one asked before it
  g_place_pending = true;
  g_place_cuts = g_place_cuts || cuts;   // the last picture was of before any of them
  g_place_opens = g_place_opens || opens;
  g_roll_pending = false;   // its roll is the later word
  g_place_asked = ++g_asked;
}

void SetTick(Tick tick) { g_tick.store(tick, std::memory_order_release); }
void GoesWithTheFilm(bool on) { g_with_the_film.store(on, std::memory_order_release); }
void WorldStands(bool on, float ran, bool taken) {
  g_world_ran.store(ran, std::memory_order_relaxed);
  g_picture_taken.store(taken, std::memory_order_relaxed);
  g_world_stands.store(on, std::memory_order_release);
}
void ViewChanged() { g_view_changed.store(true, std::memory_order_relaxed); }
bool BeginsLight() { return TellsCuts() && exposure::Known(); }
bool BeginLight() {
  if (!TellsCuts() || !exposure::BeginAnew()) return false;
  g_lights_begun.fetch_add(1, std::memory_order_relaxed);
  g_light_begun_at.store(GetTickCount64(), std::memory_order_relaxed);
  return true;
}
double LightAge() { return static_cast<double>(GetTickCount64() - g_light_begun_at.load(std::memory_order_relaxed)) / 1000.0; }

void TellCuts(bool on) { g_tells_cuts.store(on, std::memory_order_relaxed); }
bool TellsCuts() { return g_tells_cuts.load(std::memory_order_relaxed); }
uint64_t CutsToldSoFar() { return g_cuts_told.load(std::memory_order_relaxed); }
uint64_t LightsBegunSoFar() { return g_lights_begun.load(std::memory_order_relaxed); }

float TakeWheel() { return g_held_wheel.exchange(0.0f); }

std::vector<KeyTap> TakeTaps() {
  std::lock_guard<std::mutex> lock(g_taps_mutex);
  return g_taps.Take();
}

std::vector<int> FreshKeys() {
  std::lock_guard<std::mutex> lock(g_taps_mutex);
  return g_taps.Held();
}

}  // namespace gta6d::fly
