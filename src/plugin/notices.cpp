#include "plugin/notices.h"

#include <windows.h>

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

#include "core/game_notice.h"
#include "core/guarded_work.h"
#include "plugin/game_input.h"
#include "plugin/interface_layer.h"
#include "plugin/keys.h"
#include "plugin/log.h"
#include "plugin/overlay.h"
#include "plugin/script_tick.h"

namespace gta6d::notices {
namespace {

constexpr DWORD kWatchEveryMs = 250;
// A key's time is over a little before the watch has looked again: "answering" lasts this much longer.
constexpr uint64_t kLooksWithinMs = 1000;

std::mutex g_mutex;
NoticeWatch g_watch;         // guarded by g_mutex
std::string g_last_key;      // guarded by g_mutex
uint64_t g_busy_until = 0;   // guarded by g_mutex: until when a key is held or the game has its time
std::atomic<uint64_t> g_looks{0};
std::atomic<uint64_t> g_seen{0};
std::atomic<bool> g_watching{false};
HANDLE g_stop = nullptr;
std::thread g_thread;
uint64_t g_began = 0;        // when the watch began (GetTickCount64)

const char* Name(int key) { return key == 0x52 ? "R" : key == kNoticeShift ? "Shift" : key == 0x20 ? "Space" : "a key"; }

// By itself unless the person switched it off, with the editor up or not: a notice that came before the
// editor was opened keeps the free camera, and so the editor's hold on the keys, from coming at all (its
// scripts stand), and nobody may be at the keyboard. Only a picture that is a notice gets a key: the
// game's pause menu and its start screens are none (game_notice.h).
bool May() { return keys::Get().answer_notices; }

void Step() {
  const script_tick::State tick = script_tick::Get();
  if (!tick.hooked) return;
  if (script_tick::GameStarts()) return;   // its first pictures are no notice, and are not to be looked at yet
  const uint64_t now = GetTickCount64();
  // No tick since the plugin came in: the scripts stand since then at least (NoticeStood).
  const double age = NoticeStood(tick.age_ms, now - g_began);
  bool was_up = false;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    was_up = g_watch.up;
    const int tried = g_watch.tried;
    const bool look = NoticeLookNow(&g_watch, age, now);
    if (was_up && !g_watch.up) log::Line("notice: gone after %d key%s, the scripts run", tried, tried == 1 ? "" : "s");
    if (!look) return;
  }
  // The frame is taken through the editor's place in the picture, which goes in for it if it was not
  // in yet (a plugin swapped in during a notice, with nobody to open the editor).
  overlay::Stats stats;
  std::vector<uint8_t> pixels;
  std::string error;
  // As the game drew it: a film's own colours over it (a strong grade) hid the notice's from the watch.
  const bool taken = overlay::Measure(&stats, &error, &pixels, false, true) &&
                     pixels.size() >= static_cast<size_t>(stats.width) * stats.height * 3;
  g_looks.fetch_add(1, std::memory_order_relaxed);
  if (!taken) {
    std::lock_guard<std::mutex> lock(g_mutex);
    NoticeNotRead(&g_watch, GetTickCount64());
    return;
  }
  const bool notice = LooksLikeANotice(pixels.data(), stats.width, stats.height);
  const int first = notice ? NoticeFirstKey(pixels.data(), stats.width, stats.height) : 0;
  if (notice) g_seen.fetch_add(1, std::memory_order_relaxed);
  const bool may = May();
  NoticeKey key;
  bool press = false;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const bool had_given_up = g_watch.gave_up;
    // The scripts may have run meanwhile (the frame took its time): the next step sees it.
    if (const NoticeKey* next = NoticeSeen(&g_watch, notice, first, may, GetTickCount64())) {
      key = *next;
      press = true;
      g_last_key = Name(key.key);
      g_busy_until = g_watch.wait_until + kLooksWithinMs;
    }
    if (notice && !was_up) {
      log::Line("notice: the game shows one, its scripts stood for %.0f ms (%s)", age,
                press ? "answered" : may ? "left alone" : "the person's: answering is off");
    }
    if (g_watch.gave_up && !had_given_up) log::Line("notice: it stands after %d keys: left to the person", g_watch.tried);
  }
  if (!press) return;
  if (game_input::Press(key.key, key.held_ms, &error)) {
    log::Line("notice: %s held for %u ms", Name(key.key), key.held_ms);
  } else {
    log::Line("notice: %s could not be pressed: %s", Name(key.key), error.c_str());
  }
}

void Watch() {
  // A look that found no memory for the picture is one look less.
  while (WaitForSingleObject(g_stop, kWatchEveryMs) == WAIT_TIMEOUT) {
    RunWork([] { Step(); });
    RunWork([] { interface_layer::ProveForView(); });   // reads the picture too, and may wait for it
  }
}

}  // namespace

void Init(bool supported_build) {
  if (!supported_build || g_thread.joinable()) return;
  g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!g_stop) return;
  g_began = GetTickCount64();
  g_watching.store(RunWork([] { g_thread = std::thread(Watch); }));
}

void Shutdown() {
  if (g_thread.joinable()) {
    SetEvent(g_stop);
    g_thread.join();
  }
  g_watching.store(false);
  if (g_stop) {
    CloseHandle(g_stop);
    g_stop = nullptr;
  }
}

State Get() {
  State state;
  state.watching = g_watching.load();
  state.wish = keys::Get().answer_notices;
  state.may = state.wish;
  state.looks = g_looks.load(std::memory_order_relaxed);
  state.seen = g_seen.load(std::memory_order_relaxed);
  std::lock_guard<std::mutex> lock(g_mutex);
  state.up = g_watch.up;
  state.gave_up = g_watch.gave_up;
  state.tried = g_watch.tried;
  state.answered = static_cast<uint64_t>(g_watch.answered);
  state.answering = g_watch.up && (g_watch.asked > 0 || GetTickCount64() < g_busy_until);
  state.last_key = g_last_key;
  return state;
}

void Answer() {
  std::lock_guard<std::mutex> lock(g_mutex);
  NoticeAnswer(&g_watch);
}

}  // namespace gta6d::notices
