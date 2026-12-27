#include "plugin/reshade.h"

#include <windows.h>

#include <unknwn.h>

#include <atomic>
#include <mutex>

#include "core/guarded_call.h"
#include "core/reshade_module.h"
#include "plugin/log.h"
#include "plugin/switched_off.h"

namespace gta6d::reshade {
namespace {

// Of ReShade's interface for add-ons, what is used here: its version with ReShade 6.0, and the numbers of its events,
// which have stayed the same since.
constexpr uint32_t kInterface = 10;
enum Event : uint32_t {
  kBegins = 74,      // its present call
  kEnds = 75,        // its part of it is done
  kEffects = 76,     // the effects are drawn from here on
  kFinished = 77,    // the effects are drawn
  kDrew = 83,        // one of them is
  kMenu = 86,        // the menu opens or closes
  kSwitched = 94,    // all effects on or off; since 6.2
};
using Register = bool (*)(void* module, uint32_t version);
using Unregister = void (*)(void* module);
using Listen = void (*)(uint32_t event, void* callback);
using Setting = bool (*)(void* module, void* runtime, const char* section, const char* key, char* value, size_t* size);

constexpr int kMostSaid = 5;   // times the log says that it has fallen silent

std::mutex g_mutex;   // g_name
std::string g_name;
std::atomic<uintptr_t> g_base{0};

std::mutex g_joins;   // while it is told of the plugin, or told to forget it
Unregister g_unregister = nullptr;
Setting g_setting = nullptr;
std::atomic<bool> g_joined{false};
std::atomic<bool> g_leaves{false};
bool g_tried = false;
Copy g_copy = nullptr;
Before g_before = nullptr;

std::mutex g_state;   // g_picture
ReShadePicture g_picture;
std::atomic<uint32_t> g_thread{0};    // the presenting one
std::atomic<uint32_t> g_drawing{0};   // the one in ReShade's present call
std::atomic<bool> g_tells{false}, g_effects{false}, g_menu{false};
// The presenting thread's.
Chord g_menu_key;
bool g_said_effects = false;
int g_said = 0, g_said_loading = 0;

HMODULE Own() {
  HMODULE own = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&Own), &own);
  return own;
}

template <typename Fn>
Fn Exported(const char* name) {
  return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(g_base.load()), name)));
}

// What one of its interface's objects stands for: the first call of each.
uintptr_t Native(void* object) {
  using GetNative = uint64_t (*)(void* object);
  return object ? static_cast<uintptr_t>((**static_cast<GetNative**>(object))(object)) : 0;
}

// The events of the picture the presenting thread is at.
bool Heard() { return !g_leaves.load(std::memory_order_acquire) && GetCurrentThreadId() == g_thread.load(std::memory_order_relaxed); }

void OnBegins(void*, void*, const void*, const void*, uint32_t, const void*) {
  g_drawing.store(GetCurrentThreadId(), std::memory_order_relaxed);
}

void OnEnds(void*) {
  if (!Heard()) return;
  std::lock_guard<std::mutex> lock(g_state);
  g_picture.Ended();
}

void OnDrew(void*, uint64_t, void*, uint64_t, uint64_t) {
  if (!Heard()) return;
  std::lock_guard<std::mutex> lock(g_state);
  g_picture.Drew();
}

void OnEffects(void* runtime, void* list, uint64_t, uint64_t) {
  static bool broken = false;
  if (!Heard() || !Drawing() || !g_before || broken) return;
  const uint32_t fault = Guarded([&] { g_before(Native(runtime), reinterpret_cast<ID3D12GraphicsCommandList*>(Native(list))); });
  if (!fault) return;
  broken = true;
  log::Line("ReShade: copying the game's own picture faulted (0x%08X): the game's notices are looked for with its effects over them", fault);
}

void OnFinished(void* runtime, void* list, uint64_t, uint64_t) {
  if (!Heard()) return;
  // Another add-on may have them drawn earlier, on a list of the game's and into another target: nothing is copied there.
  if (!Drawing()) {
    std::lock_guard<std::mutex> lock(g_state);
    g_picture.FinishedElsewhere();
    return;
  }
  bool copied = false, wanted = false;
  static bool broken = false;
  if (g_copy && !broken) {
    const uint32_t fault = Guarded([&] {
      copied = g_copy(Native(runtime), reinterpret_cast<ID3D12GraphicsCommandList*>(Native(list)), &wanted);
    });
    if (fault) {
      broken = true;
      copied = wanted = false;
      log::Line("ReShade: copying the picture faulted (0x%08X): its menu and texts stay in it", fault);
    }
  }
  std::lock_guard<std::mutex> lock(g_state);
  g_picture.Finished(copied, wanted);
}

// These two are asked whether they are to be kept from happening.
bool OnMenu(void*, bool open, uint32_t) {
  if (!Heard()) return false;
  std::lock_guard<std::mutex> lock(g_state);
  g_picture.Menu(open);
  return false;
}

bool OnSwitched(void*, bool on) {
  if (!Heard()) return false;
  std::lock_guard<std::mutex> lock(g_state);
  g_picture.Switched(on);
  return false;
}

void ReadMenuKey() {
  char text[64] = "";
  size_t size = sizeof(text);
  bool there = false;
  if (g_setting) Guarded([&] { there = g_setting(nullptr, nullptr, "INPUT", "KeyOverlay", text, &size); });
  g_menu_key = ReShadeMenuKey(there && size < sizeof(text) ? std::string_view(text, size) : std::string_view());
}

// Its lists of who listens have no lock: they are changed on the thread that goes through them, when it does not.
void Join(Copy copy, Before before) {
  std::lock_guard<std::mutex> lock(g_joins);
  if (g_leaves.load(std::memory_order_acquire)) return;
  constexpr char kWithout[] = "its menu and texts are in stills and videos when they are on screen, its menu lies under the editor, and "
                              "the game's own interface stays in the picture";
  if (switched_off::Is(SwitchedPart::ReShadeEvents)) {
    log::Line("ReShade: it is not listened to (switched off): %s", kWithout);
    return;
  }
  const auto join = Exported<Register>("ReShadeRegisterAddon");
  const auto listen = Exported<Listen>("ReShadeRegisterEvent");
  g_unregister = Exported<Unregister>("ReShadeUnregisterAddon");
  g_setting = Exported<Setting>("ReShadeGetConfigValue");
  bool joined = false;
  uint32_t fault = 0;
  if (join && listen && g_unregister) {
    fault = Guarded([&] {
      joined = join(Own(), kInterface);
      if (!joined) return;
      g_copy = copy;
      g_before = before;
      listen(kBegins, reinterpret_cast<void*>(&OnBegins));
      listen(kEnds, reinterpret_cast<void*>(&OnEnds));
      listen(kEffects, reinterpret_cast<void*>(&OnEffects));
      listen(kFinished, reinterpret_cast<void*>(&OnFinished));
      listen(kDrew, reinterpret_cast<void*>(&OnDrew));
      listen(kMenu, reinterpret_cast<void*>(&OnMenu));
      listen(kSwitched, reinterpret_cast<void*>(&OnSwitched));
    });
  }
  g_joined.store(joined, std::memory_order_release);
  if (joined) ReadMenuKey();
  if (joined && !fault) log::Line("ReShade: it tells what it draws");
  else log::Line("ReShade: it does not tell what it draws (%s): %s", !join ? "no support for add-ons" : fault ? "a fault" : "refused", kWithout);
}

void Forget() {
  std::lock_guard<std::mutex> lock(g_joins);
  if (!g_joined.load(std::memory_order_acquire)) return;
  // Gone itself, it calls nobody.
  if (FindReShade().base == g_base.load()) Guarded([] { g_unregister(Own()); });
  g_joined.store(false, std::memory_order_release);
}

}  // namespace

void Look() {
  const ReShadeModule found = FindReShade();
  std::lock_guard<std::mutex> lock(g_mutex);
  g_name = "ReShade " + (found.version.empty() ? std::string("of an unknown version") : found.version) + " (" + found.file + ")";
  g_base.store(found.base, std::memory_order_release);
}

bool Loaded() { return g_base.load(std::memory_order_acquire) != 0; }

std::string Name() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_name;
}

bool Inside(uintptr_t address) { return InsideModule(g_base.load(std::memory_order_acquire), address); }

IUnknown* Behind(IUnknown* object, const GUID& kind) { return BehindReShade(g_base.load(std::memory_order_acquire), object, kind); }

void DrawnBefore() { g_leaves.store(true, std::memory_order_release); }

bool Tells() { return g_tells.load(std::memory_order_acquire); }

bool Effects() { return Loaded() && !g_leaves.load(std::memory_order_acquire) && (!Tells() || g_effects.load(std::memory_order_acquire)); }

bool MenuOpen() { return g_menu.load(std::memory_order_acquire); }

bool Drawing() { return g_drawing.load(std::memory_order_relaxed) == GetCurrentThreadId(); }

bool Leave(uint32_t ms) {
  g_leaves.store(true, std::memory_order_release);
  { std::lock_guard<std::mutex> lock(g_joins); }   // it may be joining
  const ULONGLONG until = GetTickCount64() + ms;
  while (g_joined.load(std::memory_order_acquire) && GetTickCount64() < until) Sleep(2);
  g_tells.store(false);
  g_menu.store(false);
  return !g_joined.load(std::memory_order_acquire);
}

ReShadePicture::Frame Presents(Copy copy, Before before) {
  const uint32_t thread = GetCurrentThreadId();
  g_thread.store(thread, std::memory_order_relaxed);
  if (g_drawing.load(std::memory_order_relaxed) == thread) g_drawing.store(0, std::memory_order_relaxed);
  if (g_leaves.load(std::memory_order_acquire)) {
    if (g_joined.load(std::memory_order_acquire)) Forget();
    return {};
  }
  if (!g_tried) {
    g_tried = true;
    Join(copy, before);
  }
  if (!g_joined.load(std::memory_order_acquire)) return {};
  ReShadePicture::Frame frame;
  {
    std::lock_guard<std::mutex> lock(g_state);
    frame = g_picture.Presented(GetTickCount64());
  }
  g_effects.store(frame.effects, std::memory_order_release);
  if (g_menu.exchange(frame.menu) && !frame.menu) ReadMenuKey();   // it may have been changed there
  if (g_tells.exchange(frame.tells) != frame.tells && !frame.tells && g_said < kMostSaid) {
    ++g_said;
    log::Line("ReShade: it has stopped telling what it draws: its menu and texts can be in stills and videos until it does again");
  }
  if (frame.gave_up && g_said_loading < kMostSaid) {
    ++g_said_loading;
    log::Line("ReShade: its effects load for more than %d s: stills and videos are made without them until they are there",
              static_cast<int>(ReShadePicture::kLoadMs / 1000));
  }
  if (frame.effects && !g_said_effects) {
    g_said_effects = true;
    log::Line("ReShade: its effects are in the picture");
  }
  return frame;
}

Chord MenuKey() { return Tells() ? g_menu_key : Chord(); }

}  // namespace gta6d::reshade
