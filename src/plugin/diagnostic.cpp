#include "plugin/diagnostic.h"

#include <windows.h>

#include <atomic>
#include <filesystem>
#include <mutex>
#include <thread>

#include "core/guarded_work.h"
#include "plugin/log.h"

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace gta6d::diagnostic {
namespace {

constexpr ULONGLONG kLongestMs = 180000;

std::mutex g_mutex;   // the three below
std::thread g_thread;
bool g_over = false;
std::string g_error;
std::atomic<bool> g_running{false}, g_leaving{false};

// The launcher's script: two folders above the plugin's own (build\live, or program\live in the download).
std::filesystem::path Script() {
  wchar_t path[32768]{};
  GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), path, 32768);
  return std::filesystem::path(path).parent_path().parent_path().parent_path() / L"scripts" / L"gta6.ps1";
}

std::string Make(const std::filesystem::path& script, const std::filesystem::path& zip) {
  wchar_t system[MAX_PATH]{};
  if (!GetSystemDirectoryW(system, MAX_PATH)) return "Windows' own folder was not found";
  const std::wstring shell = std::wstring(system) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
  std::wstring line = L"\"" + shell + L"\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"" + script.wstring() +
                      L"\" diagnostic \"" + zip.wstring() + L"\"";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(shell.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr,
                      script.parent_path().c_str(), &startup, &process)) {
    return "Windows PowerShell did not start (error " + std::to_string(GetLastError()) + ")";
  }
  CloseHandle(process.hThread);
  const ULONGLONG until = GetTickCount64() + kLongestMs;
  DWORD waited = WAIT_TIMEOUT;
  while (!g_leaving.load() && GetTickCount64() < until && (waited = WaitForSingleObject(process.hProcess, 100)) == WAIT_TIMEOUT) {}
  std::string why;
  DWORD code = 1;
  if (waited == WAIT_TIMEOUT) {
    if (!g_leaving.load()) TerminateProcess(process.hProcess, 1);
    why = "it took too long";
  } else {
    GetExitCodeProcess(process.hProcess, &code);
    std::error_code none;
    if (code != 0 || !std::filesystem::exists(zip, none)) why = "its script ended with an error. Try D in the launcher, which says more";
  }
  CloseHandle(process.hProcess);
  return why;
}

}  // namespace

bool Start(const std::string& zip, std::string* error) {
  if (g_running.load()) {
    *error = "one is being saved already";
    return false;
  }
  const std::filesystem::path script = Script();
  std::error_code none;
  if (!std::filesystem::exists(script, none)) {
    *error = "the scripts folder that comes with Director is missing";
    return false;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_leaving.load()) {
    *error = "Director is on its way out";
    return false;
  }
  if (g_thread.joinable()) g_thread.join();   // over: it was not running
  g_over = false;
  g_running.store(true);
  char broke[kWhyRoom] = "";
  if (RunWork([&] {
        g_thread = std::thread([script, zip] {
          char why[kWhyRoom] = "";
          std::string said;
          if (!RunWork([&] { said = Make(script, std::filesystem::u8path(zip)); }, why)) said = why;
          log::Line("diagnostic: %s", said.empty() ? "saved" : said.c_str());
          {
            std::lock_guard<std::mutex> inner(g_mutex);
            g_error = said;
            g_over = true;
          }
          g_running.store(false);
        });
      }, broke)) {
    return true;
  }
  g_running.store(false);
  *error = broke;
  return false;
}

bool Done(std::string* error) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_over || g_running.load()) return false;
  g_over = false;
  *error = g_error;
  return true;
}

void Shutdown() {
  g_leaving.store(true);
  std::thread last;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    last.swap(g_thread);
  }
  if (last.joinable()) last.join();
}

}  // namespace gta6d::diagnostic
