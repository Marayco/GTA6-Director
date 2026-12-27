#pragma once

// The game's window, for the editor: its top bar is the window's title bar, its buttons at the far right
// minimise the window, fill the screen with it or give it back its size, and close the game, and the
// window's sides size it.
//
// Vodka makes the game's window (class sgaWindowClass) with no frame of its own, as large as its screen:
// there is no caption to drag and no button to press. So nothing here takes a frame off or puts one back,
// as BF6 Director's does; the window is only moved and sized, and its client is the whole window. The
// editor maps the pointer from the window's client to the game's picture whatever their sizes
// (plugin/overlay.cpp, ClientToPicture).
//
// The window belongs to Vodka's own thread. Moving or sizing it from another thread sends messages to
// that thread and waits for them, and the editor is drawn on the game's presenting thread, which must
// never wait so. So each call here only leaves a request and returns at once; a thread of this module's
// own carries the requests out, and nothing waits on it but Shutdown.

#include <cstdint>
#include <string>

#include "core/window_frame.h"

namespace gta6d::game_window {

uintptr_t Handle();
bool HasInputFocus();

// The top bar was pressed where there is no control (BeginDrag), is held (Drag, every frame), was let go
// (EndDrag): the window follows the system cursor. A drag that hears nothing for a moment ends.
void BeginDrag();
void Drag();
void EndDrag();
// A side or a corner of the window was pressed (core/window_frame.h, window_edge bits): those sides follow
// the cursor while Drag is called, until EndDrag; a new size goes out at most every few hundred
// milliseconds, and the game is given time to follow each (core/window_frame.h, MaySizeAgain).
void BeginResize(int edges);

void Minimise();
// Asks the game to close (WM_CLOSE): Vodka ends it. The editor asks the person first.
void Close();
// The window fills its screen's work area (the taskbar stays in view), or goes back to where and as large
// as it was before; a window that fills its screen with no smaller size before goes to 1280x720 around its middle
// (core/window_frame.h, ToggledFullScreen).
void ToggleFullScreen();

// The game's window has been found.
bool Found();

struct State {
  bool running = false;    // the thread is up
  bool found = false;
  uintptr_t window = 0;
  bool full_screen = false;   // it fills its screen: the work area, or all of it as Vodka makes it
  bool minimised = false;
  bool active = false;     // it is the foreground window
  bool dragging = false;
  bool resizing = false;
  PixelSize resize_to;     // while resizing: the size the window is being given
  PixelRect window_rect;   // on the screen, now
  PixelRect client;        // its client on the screen, now
  PixelRect monitor;       // the screen it is on
  PixelRect work;          // of it, the part without the taskbar
  PixelRect before;        // where it was before it filled the screen (no width: none)
  uint32_t style = 0;      // GWL_STYLE
  uint64_t moves = 0;      // positions given while dragging
  uint64_t sizes = 0;      // sizes given
  uint64_t age_ms = 0;     // since the thread last looked at the window
  std::string problem;     // the last thing that went wrong, if anything
};
State Get();

// Stops the thread. False when it did not end in time (the window's thread did not answer): its code is
// still running, so the plugin must stay mapped. May be called again; nothing starts after it.
bool Shutdown();

}  // namespace gta6d::game_window
