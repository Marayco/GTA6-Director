#include "ui/dialog_input.h"
#include "plugin/game_window.h"
#include "plugin/game_image.h"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <functional>
#include <mutex>
#include <thread>

#include "core/guarded_work.h"
#include "plugin/log.h"
#include "plugin/native_cursor.h"
#include "plugin/overlay.h"

namespace gta6d::game_window {
namespace {

static_assert(sizeof(uintptr_t) == sizeof(HWND), "a window is kept as a number");

// A drag the editor has said nothing of for this long ended (the editor went down while it was held).
constexpr DWORD kQuietMs = 700;
// While a side is dragged, a new size goes out at most this often: each costs the game a moment.
constexpr DWORD kSizeEveryMs = 300;
// The smallest picture a side can drag the window to.
constexpr int kLeastWidth = 640;
constexpr int kLeastHeight = 360;
// The same correction of the window's place, and a move from outside, are written in the log at most this often.
constexpr DWORD kSayEveryMs = 5000;

enum class Hold { None, Move, Size };

struct Wish {
  Hold hold = Hold::None;
  int edges = 0;
  PixelPoint press;           // the cursor when the bar or the side was pressed
  PixelRect window_at_press;  // the window then
  PixelRect client_at_press;  // and its client
  PixelPoint cursor;          // the cursor now
  DWORD heard = 0;            // when the editor last said it was held
  bool let_go = false;        // it was let go: once more where it is, then it ends
  bool minimise = false;
  bool toggle = false;
  bool close = false;
};

std::mutex g_mutex;
std::condition_variable g_wake;
std::thread g_thread;
bool g_stopping = false;
bool g_stopped = false;    // Shutdown ran: nothing starts again
std::atomic<bool> g_done{false};
Wish g_wish;
State g_state;
std::atomic<uintptr_t> g_window{0};
uint64_t g_asked = 0;   // requests left so far: the thread wakes for a new one
bool g_refresh = false; // explicit State refresh requested via Get() while hidden

PixelRect RectOf(const RECT& r) { return PixelRect{r.left, r.top, r.right, r.bottom}; }

bool Same(const PixelRect& a, const PixelRect& b) {
  return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

// The game's window: prefer the DXGI swap chain's output window (the real visible rendering window,
// e.g. class "larp" when launched via Vodka CLI, or "sgaWindowClass"). Fall back to enumerating this
// process's visible top-level windows before the swap chain binds.
HWND FindTheWindow() {
  if (HWND output = reinterpret_cast<HWND>(overlay::OutputWindow()); output && IsWindow(output)) {
    g_window.store(reinterpret_cast<uintptr_t>(output), std::memory_order_release);
    return output;
  }
  HWND known = reinterpret_cast<HWND>(g_window.load(std::memory_order_acquire));
  if (known && IsWindow(known) && IsWindowVisible(known)) return known;
  struct Search {
    HWND visible = nullptr;
    HWND hidden = nullptr;
    HostLayout layout = game_image::Layout();
    int64_t area = 0;
  } search;
  EnumWindows(
      [](HWND candidate, LPARAM param) -> BOOL {
        DWORD pid = 0;
        GetWindowThreadProcessId(candidate, &pid);
        if (pid != GetCurrentProcessId()) return TRUE;
        auto* s = reinterpret_cast<Search*>(param);
        wchar_t name[64] = {};
        GetClassNameW(candidate, name, 64);
        if (s->layout != HostLayout::Default) {
          RECT rect{};
          if (GetWindow(candidate, GW_OWNER) || !IsWindowVisible(candidate) ||
              (GetWindowLongPtrW(candidate, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) || !GetClientRect(candidate, &rect)) return TRUE;
          const int64_t area = static_cast<int64_t>(rect.right) * rect.bottom;
          const wchar_t* preferred = s->layout == HostLayout::TequilaNative ? L"sgaWindowClass" : L"larp";
          if (area > 0 && !wcscmp(name, preferred)) {
            s->visible = candidate;
            return FALSE;
          }
          if (area > s->area) {
            s->area = area;
            s->visible = candidate;
          }
          return TRUE;
        }
        if (wcscmp(name, L"larp") != 0 && wcscmp(name, L"sgaWindowClass") != 0) return TRUE;
        if (IsWindowVisible(candidate)) {
          s->visible = candidate;
          return FALSE;
        }
        if (!s->hidden) s->hidden = candidate;
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&search));
  HWND found = search.visible ? search.visible : search.hidden;
  g_window.store(reinterpret_cast<uintptr_t>(found), std::memory_order_release);
  return found;
}

bool ClientOnScreen(HWND window, PixelRect* client) {
  RECT r{};
  if (!GetClientRect(window, &r)) return false;
  POINT a{r.left, r.top};
  POINT b{r.right, r.bottom};
  if (!ClientToScreen(window, &a) || !ClientToScreen(window, &b)) return false;
  *client = PixelRect{a.x, a.y, b.x, b.y};
  return true;
}

PixelPoint CursorNow() {
  POINT p{};
  GetCursorPos(&p);
  return PixelPoint{p.x, p.y};
}

void Problem(const char* format, ...) {
  char text[256];
  va_list args;
  va_start(args, format);
  std::vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_state.problem = text;
  }
  log::Line("window: %s", text);
}

// A line for a change of the window's place, with its reason.
void SayPlace(const char* why, const PixelRect& from, const PixelRect& to) {
  log::Line("window: %s: %dx%d at (%d, %d), it was %dx%d at (%d, %d)", why, to.width(), to.height(), to.left, to.top,
            from.width(), from.height(), from.left, from.top);
}

// Puts the window's client at `client`, the frame (none, as Vodka makes it) around it. On this module's
// thread only: it waits on the window's.
bool PlaceClient(HWND window, const PixelRect& client, const FrameInsets& insets, bool sized) {
  const PixelRect to = WindowAround(client, insets);
  const UINT flags = SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | (sized ? 0u : static_cast<UINT>(SWP_NOSIZE));
  if (!SetWindowPos(window, nullptr, to.left, to.top, to.width(), to.height(), flags)) {
    Problem("SetWindowPos failed (%lu)", GetLastError());
    return false;
  }
  return true;
}

// Director supplies the title bar while visible. Keep the native resize frame
// and restore only the caption bits we removed, preserving later style changes.
void SetCaption(HWND window, LONG style) {
  if (!SetWindowLongW(window, GWL_STYLE, style)) {
    Problem("Could not change the window caption (%lu)", GetLastError());
    return;
  }
  SetWindowPos(window, nullptr, 0, 0, 0, 0,
               SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void Run() {
  HWND caption_removed = nullptr;
  auto restore_caption = [&] {
    DWORD pid = 0;
    if (caption_removed && GetWindowThreadProcessId(caption_removed, &pid) && pid == GetCurrentProcessId())
      SetCaption(caption_removed, GetWindowLongW(caption_removed, GWL_STYLE) | WS_CAPTION);
    caption_removed = nullptr;
  };
  log::Line("window: the thread is up");
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_state.running = true;
  }
  SizeSettle settle;
  DWORD sized_at = 0;
  PixelRect before{};   // where the window was before it filled its screen
  PixelRect left_at{};  // where it was when this thread last let go of it, with the editor on it (no width: unknown)
  PlaceWhy said = PlaceWhy::Stays;
  DWORD said_at = 0, outside_at = 0;
  char why[kWhyRoom] = "";
  // Ended by a lack of memory it goes on where it was: the window has its bar back only when this thread ends.
  while (!RunWork([&] {
  for (;;) {
    Wish wish;
    bool refresh = false;
    {
      std::unique_lock<std::mutex> lock(g_mutex);
      const uint64_t seen = g_asked;
      // Awake at once for a new request; while something is held or waits, soon again anyway.
      g_wake.wait_for(lock, std::chrono::milliseconds(g_wish.hold != Hold::None || g_wish.toggle ? 30 : 250),
                      [seen] { return g_stopping || g_asked != seen; });
      if (g_stopping) break;
      wish = g_wish;
      refresh = g_refresh;
      g_refresh = false;
      g_wish.minimise = false;
      g_wish.close = false;
      if (wish.let_go) {
        g_wish.hold = Hold::None;
        g_wish.let_go = false;
      }
    }
    const bool shown = overlay::Shown();
    if (!shown && !refresh && wish.hold == Hold::None && !wish.let_go && !wish.minimise && !wish.toggle && !wish.close) {
      native_cursor::Give();
      if (caption_removed) restore_caption();
      left_at = {};
      continue;
    }
    const DWORD now = GetTickCount();
    HWND window = FindTheWindow();
    const overlay::State picture = shown ? overlay::Get() : overlay::State{};
    const bool editor = shown && picture.visible;
    if (editor && window && !picture.recording && !ui::folder_open.load() && !IsIconic(window))
      native_cursor::Take(reinterpret_cast<uintptr_t>(window));
    else
      native_cursor::Give();
    if (caption_removed && (!editor || caption_removed != window)) restore_caption();
    if (window && editor) {
      const LONG style = GetWindowLongW(window, GWL_STYLE);
      if ((style & WS_CAPTION) == WS_CAPTION) {
        SetCaption(window, style & ~WS_CAPTION);
        left_at = {};
        if (!(GetWindowLongW(window, GWL_STYLE) & WS_CAPTION)) caption_removed = window;
      }
    }
    State state;
    state.running = true;
    state.found = window != nullptr;
    state.window = reinterpret_cast<uintptr_t>(window);
    if (!window) {
      left_at = {};
      std::lock_guard<std::mutex> lock(g_mutex);
      const std::string problem = g_state.problem;
      g_state = state;
      g_state.problem = problem;
      continue;
    }
    const bool maximised = editor && IsZoomed(window) && !IsIconic(window) && picture.width && picture.height;
    if (maximised) ShowWindow(window, SW_SHOWNOACTIVATE);
    RECT window_rect{};
    PixelRect client{};
    GetWindowRect(window, &window_rect);
    const bool have_client = ClientOnScreen(window, &client);
    const FrameInsets insets = InsetsOf(RectOf(window_rect), client);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    const bool have_monitor = GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info) != 0;
    const PixelRect monitor = RectOf(info.rcMonitor);
    const PixelRect work = RectOf(info.rcWork);
    const bool minimised = IsIconic(window) != 0;
    uint64_t moves = 0;
    uint64_t sizes = 0;
    const PixelRect fullscreen = work;
    if (editor && have_client && !minimised && !maximised && left_at.width() > 0 && !Same(client, left_at) &&
        (outside_at == 0 || now - outside_at >= kSayEveryMs)) {
      SayPlace("moved from outside", left_at, client);
      outside_at = now;
    }
    if (editor && have_client && have_monitor && !minimised && picture.width && picture.height && !wish.toggle &&
        wish.hold == Hold::None) {
      const EditorPlace place = PlaceForEditor(client, monitor, work, maximised);
      if (!Same(place.client, client)) {
        if (place.why != said || now - said_at >= kSayEveryMs) {
          SayPlace(place.why == PlaceWhy::Maximised ? "it was maximised, onto the work area" : "it covered the taskbar, onto the work area",
                   client, place.client);
          said = place.why;
          said_at = now;
        }
        if (PlaceClient(window, place.client, insets, true)) {
          ++sizes;
          settle = SizeSettle{now, overlay::PresentCount()};
        }
      }
    }

    if (wish.close) {
      log::Line("window: the game is asked to close");
      PostMessageW(window, WM_CLOSE, 0, 0);
    }
    if (wish.minimise && !minimised) {
      log::Line("window: minimised");
      ShowWindow(window, SW_MINIMIZE);
    }
    if (wish.toggle && have_client && have_monitor && !minimised) {
      if (MaySizeAgain(settle, now, true, overlay::PresentCount())) {
        FullScreenMove move = ToggledFullScreen(client, insets, monitor, fullscreen, before);
        if (move.entering) before = move.before;
        SayPlace(move.entering ? "full screen asked for" : "back from full screen asked for", client, move.client);
        if (PlaceClient(window, move.client, insets, true)) ++sizes;
        settle = SizeSettle{now, overlay::PresentCount()};
        std::lock_guard<std::mutex> lock(g_mutex);
        g_wish.toggle = false;
      }
    } else if (wish.toggle) {
      std::lock_guard<std::mutex> lock(g_mutex);
      g_wish.toggle = false;   // nothing to fill the screen with now
    }
    bool resizing = false;
    PixelSize resize_to;
    if (wish.hold != Hold::None && !wish.let_go && now - wish.heard > kQuietMs) {
      // The editor stopped saying it was held: it ends where it is.
      std::lock_guard<std::mutex> lock(g_mutex);
      if (g_wish.hold == wish.hold && g_wish.heard == wish.heard) g_wish.hold = Hold::None;
      wish.hold = Hold::None;
    }
    if (wish.hold == Hold::Move && !minimised) {
      const PixelPoint at = DragPosition(PixelPoint{wish.window_at_press.left, wish.window_at_press.top}, wish.press, wish.cursor);
      if (at.x != window_rect.left || at.y != window_rect.top) {
        const PixelRect moved{at.x + insets.left, at.y + insets.top, at.x + insets.left + client.width(), at.y + insets.top + client.height()};
        if (PlaceClient(window, moved, insets, false)) ++moves;
      }
      if (wish.let_go && (at.x != wish.window_at_press.left || at.y != wish.window_at_press.top)) {
        const int left = at.x + insets.left, top = at.y + insets.top;
        SayPlace("dragged", wish.client_at_press, PixelRect{left, top, left + client.width(), top + client.height()});
      }
    } else if (wish.hold == Hold::Size && !minimised) {
      // The game's picture keeps its size in any window: the window keeps its shape (KeptShape).
      const overlay::State drawn = overlay::Get();
      const PixelRect wanted =
          KeptShape(DraggedClient(wish.client_at_press, wish.edges, wish.press, wish.cursor, kLeastWidth, kLeastHeight), wish.client_at_press,
                    wish.edges, static_cast<int>(drawn.width), static_cast<int>(drawn.height));
      resizing = !wish.let_go;
      resize_to = PixelSize{wanted.width(), wanted.height()};
      if (!Same(wanted, client) && (wish.let_go || now - sized_at >= kSizeEveryMs) && MaySizeAgain(settle, now, true, overlay::PresentCount())) {
        if (wish.let_go) SayPlace("sized by its sides", wish.client_at_press, wanted);
        if (PlaceClient(window, wanted, insets, true)) ++sizes;
        sized_at = now;
        settle = SizeSettle{now, overlay::PresentCount()};
      } else if (wish.let_go && !Same(wanted, client)) {
        // Let go before the game could take the last size: it goes out once the game has.
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_wish.hold == Hold::None) {
          g_wish.hold = Hold::Size;
          g_wish.edges = wish.edges;
          g_wish.press = wish.press;
          g_wish.cursor = wish.cursor;
          g_wish.window_at_press = wish.window_at_press;
          g_wish.client_at_press = wish.client_at_press;
          g_wish.heard = now;
          g_wish.let_go = true;
        }
      } else if (wish.let_go) {
        SayPlace("sized by its sides", wish.client_at_press, wanted);
      }
    }
    // As it is now.
    GetWindowRect(window, &window_rect);
    ClientOnScreen(window, &client);
    state.window_rect = RectOf(window_rect);
    state.client = client;
    state.monitor = monitor;
    state.work = work;
    state.before = before;
    state.full_screen = have_monitor && FillsScreen(client, monitor, fullscreen);
    state.minimised = IsIconic(window) != 0;
    left_at = editor && have_client && !state.minimised ? client : PixelRect{};
    state.active = GetForegroundWindow() == window;
    state.style = static_cast<uint32_t>(GetWindowLongW(window, GWL_STYLE));
    state.dragging = wish.hold == Hold::Move && !wish.let_go;
    state.resizing = resizing;
    state.resize_to = resize_to;
    std::lock_guard<std::mutex> lock(g_mutex);
    state.moves = g_state.moves + moves;
    state.sizes = g_state.sizes + sizes;
    state.problem = g_state.problem;
    state.age_ms = 0;
    g_state = state;
  }
  }, why)) {
    log::Line("window: %s; it goes on", why);
    Sleep(250);
  }
  restore_caption();
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_state.running = false;
  }
  log::Line("window: the thread is down");
  g_done.store(true, std::memory_order_release);
}

// Starts the thread the first time anything is asked; false once Shutdown ran.
bool Start(std::unique_lock<std::mutex>& lock) {
  (void)lock;
  if (g_stopped) return false;
  if (!g_thread.joinable()) {
    g_done.store(false, std::memory_order_release);
    RunWork([] { g_thread = std::thread(Run); });   // not made: tried again when the next thing is asked
  }
  return g_thread.joinable();
}

void Ask(const std::function<void(Wish&)>& change) {
  std::unique_lock<std::mutex> lock(g_mutex);
  if (!Start(lock)) return;
  change(g_wish);
  ++g_asked;
  lock.unlock();
  g_wake.notify_one();
}

}  // namespace

uintptr_t Handle() { return reinterpret_cast<uintptr_t>(FindTheWindow()); }

bool HasInputFocus() {
  // Same-process shell dialogs have their own HWND. PID alone lets their
  // keystrokes and pointer events through to the game.
  if (ui::folder_open.load()) return false;
  const auto closed = ui::folder_closed_at.load();
  if (closed && GetTickCount64() - closed < 180) return false;
  const HWND front = GetForegroundWindow();
  if (!front) return false;
  DWORD pid = 0;
  GetWindowThreadProcessId(front, &pid);
  return pid == GetCurrentProcessId() && IsWindowEnabled(front) && front == FindTheWindow();
}

void BeginDrag() {
  const PixelPoint cursor = CursorNow();
  HWND window = FindTheWindow();
  RECT r{};
  PixelRect client{};
  if (!window || !GetWindowRect(window, &r) || !ClientOnScreen(window, &client)) return;
  Ask([&](Wish& wish) {
    wish.hold = Hold::Move;
    wish.press = cursor;
    wish.cursor = cursor;
    wish.window_at_press = RectOf(r);
    wish.client_at_press = client;
    wish.heard = GetTickCount();
    wish.let_go = false;
  });
}

void BeginResize(int edges) {
  const PixelPoint cursor = CursorNow();
  HWND window = FindTheWindow();
  RECT r{};
  PixelRect client{};
  if (edges == 0 || !window || !GetWindowRect(window, &r) || !ClientOnScreen(window, &client)) return;
  Ask([&](Wish& wish) {
    wish.hold = Hold::Size;
    wish.edges = edges;
    wish.press = cursor;
    wish.cursor = cursor;
    wish.window_at_press = RectOf(r);
    wish.client_at_press = client;
    wish.heard = GetTickCount();
    wish.let_go = false;
  });
}

void Drag() {
  const PixelPoint cursor = CursorNow();
  Ask([&](Wish& wish) {
    if (wish.hold == Hold::None || wish.let_go) return;
    wish.cursor = cursor;
    wish.heard = GetTickCount();
  });
}

void EndDrag() {
  const PixelPoint cursor = CursorNow();
  Ask([&](Wish& wish) {
    if (wish.hold == Hold::None) return;
    wish.cursor = cursor;
    wish.let_go = true;
  });
}

void Minimise() {
  Ask([](Wish& wish) { wish.minimise = true; });
}

void Close() {
  Ask([](Wish& wish) { wish.close = true; });
}

void ToggleFullScreen() {
  Ask([](Wish& wish) { wish.toggle = true; });
}

bool Found() { return FindTheWindow() != nullptr; }

State Get() {
  {
    std::unique_lock<std::mutex> lock(g_mutex);
    Start(lock);
    g_refresh = true;
  }
  g_wake.notify_one();
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_state;
}

bool Shutdown() {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_stopped = true;
    g_stopping = true;
  }
  g_wake.notify_all();
  if (!g_thread.joinable()) return true;
  // The thread waits on the game's window while it places it, and that one stands for seconds when the game does. Not
  // waited for, the plugin would stay in the game for good.
  const ULONGLONG deadline = GetTickCount64() + 15000;
  while (!g_done.load(std::memory_order_acquire) && GetTickCount64() < deadline) Sleep(10);
  if (!g_done.load(std::memory_order_acquire)) {
    log::Line("window: the thread did not end in time");
    g_thread.detach();
    return false;
  }
  g_thread.join();
  return native_cursor::Shutdown();
}

}  // namespace gta6d::game_window
