#include "plugin/film_lut.h"

#include <windows.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "core/guarded_work.h"
#include "plugin/log.h"
#include "ui/files.h"
#include "ui/luts.h"

namespace gta6d::film_lut {
namespace {

constexpr ULONGLONG kAgainAfter = 3000;   // ms

std::mutex g_mutex;
std::condition_variable g_read;
std::thread g_thread;
bool g_leaving = false;
bool g_works = false;            // the thread has something to read
std::string g_film, g_name;      // what is wanted
State g_state;
CubeLutPtr g_lut;
ULONGLONG g_failed_at = 0;

void Read(std::string film, std::string name) {
  std::shared_ptr<CubeLut> lut;
  std::string error = "there is no memory for it";
  bool ok = false;
  RunWork([&] {
    lut = std::make_shared<CubeLut>();
    std::string text;
    const std::string path = ui::FindLut(film, name);
    if (path.empty()) {
      error = "it is not in the LUTs folder beside the film";
      return;
    }
    ok = ui::ReadText(path, &text, &error) && ReadCubeLut(text, lut.get(), &error);
  });
  if (ok) log::Line("lut: %s read, %d points a side", name.c_str(), lut->size);
  std::unique_lock<std::mutex> lock(g_mutex);
  g_works = false;
  if (film == g_film && name == g_name) {
    const bool said = g_state.problem == error;
    g_state.reading = false;
    g_state.problem = ok ? std::string() : error;
    g_state.title = ok ? lut->title : std::string();
    g_state.size = ok ? lut->size : 0;
    g_lut = ok ? lut : nullptr;
    g_failed_at = ok ? 0 : GetTickCount64();
    if (!ok && !said) log::Line("lut: %s was not loaded: %s", name.c_str(), error.c_str());
  }
  lock.unlock();
  g_read.notify_all();
}

}  // namespace

void Want(const std::string& film_path, const std::string& name) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_leaving) return;
  if (film_path != g_film || name != g_name) {
    const bool same = name == g_name;   // saved elsewhere: the one there is stays until it is read there
    g_film = film_path;
    g_name = name;
    if (!same) {
      g_lut = nullptr;
      g_state = State();
    }
    g_state.name = name;
    g_state.reading = !name.empty();
    g_failed_at = 0;
  } else if (!g_state.reading && g_failed_at != 0 && GetTickCount64() - g_failed_at >= kAgainAfter) {
    g_state.reading = true;
  }
  if (!g_state.reading || g_works) return;
  if (g_thread.joinable()) g_thread.join();   // it has said that it is done: only its last steps are waited for
  g_works = true;
  if (!RunWork([&] { g_thread = std::thread(Read, g_film, g_name); })) {
    g_works = g_state.reading = false;
    g_failed_at = GetTickCount64();
    g_state.problem = "there is no memory for it";
  }
}

CubeLutPtr Now() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_lut;
}

State Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_state;
}

void WaitFor(double seconds) {
  std::unique_lock<std::mutex> lock(g_mutex);
  g_read.wait_for(lock, std::chrono::duration<double>(seconds), [] { return !g_state.reading; });
}

void Shutdown() {
  std::unique_lock<std::mutex> lock(g_mutex);
  g_leaving = true;
  std::thread last = std::move(g_thread);
  lock.unlock();
  if (last.joinable()) last.join();
}

}  // namespace gta6d::film_lut
