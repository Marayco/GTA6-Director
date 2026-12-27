#include "plugin/diagnostic.h"

#include <windows.h>

#include <atomic>
#include <filesystem>
#include <mutex>
#include <thread>
#include <utility>

#include "core/diagnostic_files.h"
#include "core/guarded_work.h"
#include "core/plugin_file.h"
#include "core/text_file.h"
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

std::filesystem::path OwnFile() {
  wchar_t path[32768]{};
  GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), path, 32768);
  return path;
}

// The launcher's script: two folders above the plugin's own (build\live, or program\live in the download and in the copy of
// it that runs from the local app data).
std::filesystem::path Script() { return OwnFile().parent_path().parent_path().parent_path() / L"scripts" / L"gta6.ps1"; }

// The open film in a file for the script. Empty when it could not be written: the script takes the one kept last then.
std::filesystem::path PutFilm(const std::filesystem::path& folder, const std::function<std::string()>& film) {
  if (!film) return {};
  const std::filesystem::path path = folder / kOpenFilmName;
  std::string error = "Windows names no folder for temporary files";
  char broke[kWhyRoom] = "";
  bool ok = false;
  std::error_code none;
  if (!folder.empty() && !RunWork([&] {
        std::filesystem::create_directory(folder, none);
        ok = WriteText(path.u8string(), film(), &error);
      }, broke)) {
    error = broke;
  }
  if (!ok) log::Line("diagnostic: the open film could not be written: %s", error.c_str());
  return ok ? path : std::filesystem::path();
}

std::string RunScript(const std::filesystem::path& script, const std::filesystem::path& zip, const std::filesystem::path& film,
                      const std::filesystem::path& temporary) {
  wchar_t system[MAX_PATH]{};
  if (!GetSystemDirectoryW(system, MAX_PATH)) return "Windows' own folder was not found";
  const std::wstring shell = std::wstring(system) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
  std::wstring line = L"\"" + shell + L"\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"" + script.wstring() +
                      L"\" diagnostic \"" + zip.wstring() + L"\"";
  if (!film.empty()) line += L" \"" + film.wstring() + L"\"";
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
    if (!g_leaving.load() && TerminateProcess(process.hProcess, 1)) {
      WaitForSingleObject(process.hProcess, 5000);   // it holds its files until it is gone
      RemoveDiagnosticLeftovers(temporary, process.dwProcessId, zip);
    }
    why = "it took too long";
  } else {
    GetExitCodeProcess(process.hProcess, &code);
    std::error_code none;
    if (code != 0 || !std::filesystem::exists(zip, none)) why = "its script ended with an error. Try D in the launcher, which says more";
  }
  CloseHandle(process.hProcess);
  return why;
}

std::string Make(const std::filesystem::path& script, const std::filesystem::path& zip, const std::function<std::string()>& film) {
  std::error_code none;
  const std::filesystem::path temporary = std::filesystem::temp_directory_path(none);
  const std::filesystem::path folder =
      temporary.empty() ? temporary : OpenFilmFolder(temporary, GetCurrentProcessId(), GetTickCount64());
  const std::string why = RunScript(script, zip, PutFilm(folder, film), temporary);
  // The script takes it away itself, at its end. One that goes on without the plugin still reads it.
  if (!folder.empty() && !g_leaving.load()) std::filesystem::remove_all(folder, none);
  return why;
}

}  // namespace

bool Offered() { return !IsLoadedAsMod(OwnFile().wstring()); }

bool Start(const std::string& zip, std::function<std::string()> film, std::string* error) {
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
        g_thread = std::thread([script, zip, film = std::move(film)] {
          char why[kWhyRoom] = "";
          std::string said;
          if (!RunWork([&] { said = Make(script, std::filesystem::u8path(zip), film); }, why)) said = why;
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
