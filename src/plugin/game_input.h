#pragma once

// What the host itself reads from the mouse and the keyboard, held back while the director is
// on.
//
// The game runs inside Vodka (vodka.exe), which makes its window and reads the input for it.
// Besides the raw input the flight takes (plugin/fly.h), the host has other doors. While
// blocked:
// - its GetAsyncKeyState answers that no key and no button is down (its own hotkeys, F5 to
//   F10, then do nothing: the keys are the director's);
// - its GetCursorPos answers with the cursor standing still where it was when the block began
//   (or where the host last asked to put it);
// - its ClipCursor and SetCursorPos are kept from the cursor, so it moves freely and can leave
//   the window. The host's last wish for the clip is put back when the block ends.
// While locked (the camera is being flown), the cursor is held where it is.
//
// And whether blocked or not, while the flight holds the raw input (plugin/fly.h,
// HoldsInput), the host's RegisterRawInputDevices calls for the mouse and the keyboard are
// kept by the flight as the host's wish, to be carried out when it gives the input back, and
// succeed without changing the registration; a gamepad's go through.
//
// All of it through the import table of vodka.exe, in memory only; nothing of Vodka's or the
// game's is changed on disk. The key messages its window would get are held back by the flight
// (plugin/fly.h, KeyMessages).

#include <cstdint>
#include <string>

namespace gta6d::game_input {

struct State {
  bool supported = false;        // hooks may go in: the supported build
  bool installed = false;        // they went in (what could; see `problem`)
  bool blocked = false;
  bool locked = false;
  uint64_t key_reads = 0;        // the host's GetAsyncKeyState calls
  uint64_t key_reads_kept = 0;   // ... answered "up" because of the block
  uint64_t cursor_reads = 0;     // the host's GetCursorPos calls
  uint64_t cursor_reads_kept = 0;
  uint64_t clips = 0;            // the host's ClipCursor calls
  uint64_t clips_kept = 0;       // ... kept from the cursor
  uint64_t moves = 0;            // the host's SetCursorPos calls
  uint64_t moves_kept = 0;
  uint64_t registrations = 0;      // the host's RegisterRawInputDevices calls
  uint64_t registrations_kept = 0; // mouse and keyboard wishes in them kept by the flight
  uint64_t front_reads = 0;          // the host's GetForegroundWindow calls
  uint64_t front_reads_answered = 0; // ... answered with the game's window during a Press
  std::string problem;           // what could not go in
};

// Call once after the plugin has identified its host. In the supported build the hooks go
// in the first time the game is blocked, not before: a copy of the plugin being swapped in
// then finds the previous copy's hooks gone (its free camera, which blocks, comes on only
// once the previous copy has left the game view).
void Init(bool supported_build);
// Ends the block and takes the hooks out. False when one could not come out cleanly: the
// plugin must then stay mapped. Call after the free camera has shut down and before the
// table probes come out, so that the next copy's hooks cannot go in while these are still in.
bool Shutdown();
// Holds the game's input back, or gives it back. Safe to call at any time, also after
// Shutdown.
void Block(bool on);
// Presses a key for the game with nobody at the keyboard: for `milliseconds` the host's own key
// reads answer that this key is down, whether the game's input is held back or not, and its
// question for the window in front is answered with the game's own (it reads no key otherwise),
// while its cursor calls are kept from the cursor; any other key it asks about is up unless the game's
// window is really in front (the keyboard is then the person's, in another program: core/key_reads.h).
// The machine's keyboard and the window really in front are not touched. False with the reason when the reads cannot be
// routed. PressedReads: how many of the host's reads were answered so.
bool Press(int virtual_key, uint32_t milliseconds, std::string* error);
uint64_t PressedReads();
// A key pressed so is down, or was a moment ago.
bool PressingNow();
// Holds the cursor where it is (the camera is flown with the right button), or lets it go.
// Only while blocked, and only while a window of the game is in front.
void Lock(bool on);
State Get();

}  // namespace gta6d::game_input
