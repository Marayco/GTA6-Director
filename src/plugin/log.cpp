#include "plugin/log.h"

#include <windows.h>

#include "core/health.h"
#include "plugin/playback_trace.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <process.h>

namespace gta6d::log {
namespace {

std::mutex g_mutex;
HANDLE g_file = INVALID_HANDLE_VALUE;
HANDLE g_pass = INVALID_HANDLE_VALUE;   // pass.log, under g_mutex
std::wstring g_folder;                  // the logs', under g_mutex
health::OffBook g_off;

// The game threads never wait for the disk. Swap buffers under a short
// lock, count dropped samples and bound each session to 64 MiB.
std::atomic<bool> tracing{false};
std::atomic<unsigned> dropped{0};
std::mutex trace_mutex;
char buffers[2][65536];
size_t used = 0;
unsigned active = 0;
HANDLE writer = nullptr;

unsigned __stdcall Drain(void* file) {
  DWORD total = 0;
  for (;;) {
    const bool finishing = !tracing.load();
    unsigned read;
    DWORD size;
    {
      std::lock_guard<std::mutex> lock(trace_mutex);
      read = active;
      active ^= 1;
      size = static_cast<DWORD>(used);
      used = 0;
    }
    DWORD wrote = 0;
    if (size && (!WriteFile(file, buffers[read], size, &wrote, nullptr) || wrote != size)) {
      tracing = false;
      Line("trace: write failed at %lu bytes", total);
      break;
    }
    total += wrote;
    if (finishing) break;
    if (total >= 64 * 1024 * 1024) {
      tracing = false;
      Line("trace: reached session limit");
      break;
    }
    Sleep(25);
  }
  CloseHandle(file);
  return 0;
}

}  // namespace

bool Tracing() { return tracing.load(std::memory_order_relaxed); }

void Trace(const char* format, ...) {
  if (!Tracing()) return;
  LARGE_INTEGER now{};
  QueryPerformanceCounter(&now);
  char message[512];
  va_list args;
  va_start(args, format);
  std::vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  std::unique_lock<std::mutex> lock(trace_mutex, std::try_to_lock);
  if (!lock || sizeof(buffers[0]) - used < 640) {
    ++dropped;
    return;
  }
  const int n = std::snprintf(buffers[active] + used, 640, "%lld %lu %u %s\n",
                              now.QuadPart, GetCurrentThreadId(), dropped.load(), message);
  if (n > 0 && n < 640) used += n;
}

namespace {

// A log is started afresh once it is over this: the one before stays beside it as <name>.old.
constexpr ULONGLONG kMostLogBytes = 5ull << 20;

void PutAsideWhenLong(const std::wstring& path) {
  WIN32_FILE_ATTRIBUTE_DATA info{};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) return;
  if (((static_cast<ULONGLONG>(info.nFileSizeHigh) << 32) | info.nFileSizeLow) < kMostLogBytes) return;
  // It fails while another plugin still writes to it: then the log just goes on.
  MoveFileExW(path.c_str(), (path + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
}

}  // namespace

void Open(const std::wstring& path) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_file != INVALID_HANDLE_VALUE) return;
  PutAsideWhenLong(path);
  g_file = CreateFileW(path.c_str(), FILE_APPEND_DATA,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                       OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  const size_t slash = path.find_last_of(L"\\/");
  g_folder = slash == std::wstring::npos ? std::wstring(L".") : path.substr(0, slash);
  const std::wstring pass = g_folder + L"\\pass.log";
  PutAsideWhenLong(pass);
  g_pass = CreateFileW(pass.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                       OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (g_pass != INVALID_HANDLE_VALUE) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char head[160];
    const int n = std::snprintf(head, sizeof(head), "\r\n=== %04u-%02u-%02u %02u:%02u:%02u the plugin came (pid %lu) ===\r\n",
                                t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, GetCurrentProcessId());
    DWORD written = 0;
    if (n > 0 && n < static_cast<int>(sizeof(head))) WriteFile(g_pass, head, static_cast<DWORD>(n), &written, nullptr);
  }
  if (GetFileAttributesW((path + L".trace").c_str()) == INVALID_FILE_ATTRIBUTES) return;
  const std::wstring name = path + L"." + std::to_wstring(GetCurrentProcessId()) + L"." +
                            std::to_wstring(GetTickCount64()) + L".trace";
  HANDLE file = CreateFileW(name.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return;
  tracing = true;
  writer = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, Drain, file, 0, nullptr));
  if (!writer) {
    tracing = false;
    CloseHandle(file);
    return;
  }
  LARGE_INTEGER hz{};
  QueryPerformanceFrequency(&hz);
  Trace("start pid=%lu frequency=%lld", GetCurrentProcessId(), hz.QuadPart);
}

std::wstring Folder() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_folder;
}

namespace {

// The log line of `message`, with its time and the process; its length, or 0.
int Format(const char* message, char (&line)[1200]) {
  SYSTEMTIME t;
  GetLocalTime(&t);
  const int n = std::snprintf(line, sizeof(line), "%04u-%02u-%02uT%02u:%02u:%02u.%03u [pid %lu] %s\r\n", t.wYear,
                              t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
                              GetCurrentProcessId(), message);
  if (n <= 0) return 0;
  return n < static_cast<int>(sizeof(line)) ? n : static_cast<int>(sizeof(line)) - 1;
}

}  // namespace

void Fatal(const char* text) {
  char line[1200];
  const int n = Format(text, line);
  if (n <= 0) return;
  // Taken when it is free, so lines do not mix; written anyway when it is not (this thread may hold
  // it). The file handle is only ever closed at unload, by the thread that serves the pipe.
  std::unique_lock<std::mutex> lock(g_mutex, std::try_to_lock);
  const HANDLE file = g_file;
  if (file == INVALID_HANDLE_VALUE) return;
  DWORD written = 0;
  WriteFile(file, line, static_cast<DWORD>(n), &written, nullptr);
  FlushFileBuffers(file);
}

void Unwaited(const char* format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  std::vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  char line[1200];
  const int n = Format(message, line);
  if (n <= 0) return;
  static bool held = false;   // it was not let go of at the last line: tried once from then on
  std::unique_lock<std::mutex> lock(g_mutex, std::try_to_lock);
  for (int i = 0; !lock && !held && i < 20; ++i) {
    Sleep(10);
    lock = std::unique_lock<std::mutex>(g_mutex, std::try_to_lock);
  }
  held = !lock;
  const HANDLE file = g_file;
  if (file == INVALID_HANDLE_VALUE) return;
  DWORD written = 0;
  WriteFile(file, line, static_cast<DWORD>(n), &written, nullptr);
}

void Line(const char* format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  std::vsnprintf(message, sizeof(message), format, args);
  va_end(args);

  SYSTEMTIME t;
  GetLocalTime(&t);
  char line[1200];
  const int n = std::snprintf(line, sizeof(line),
                              "%04u-%02u-%02uT%02u:%02u:%02u.%03u [pid %lu] %s\r\n", t.wYear,
                              t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
                              GetCurrentProcessId(), message);
  if (n <= 0) return;

  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_file == INVALID_HANDLE_VALUE) return;
  DWORD written = 0;
  const DWORD size = static_cast<DWORD>(n < static_cast<int>(sizeof(line)) ? n : sizeof(line) - 1);
  WriteFile(g_file, line, size, &written, nullptr);
}

void Off(const char* part, const std::string& reason) {
  if (const std::string line = g_off.Say(part, reason); !line.empty()) Line("%s", line.c_str());
}

std::string WhyOff(const char* part) { return g_off.Why(part); }

void Pass(const char* format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  std::vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  Line("pass: %s", message);
  SYSTEMTIME t;
  GetLocalTime(&t);
  char line[1100];
  const int n = std::snprintf(line, sizeof(line), "%02u:%02u:%02u.%03u %s\r\n", t.wHour, t.wMinute, t.wSecond,
                              t.wMilliseconds, message);
  if (n <= 0) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_pass == INVALID_HANDLE_VALUE) return;
  DWORD written = 0;
  WriteFile(g_pass, line, static_cast<DWORD>(n < static_cast<int>(sizeof(line)) ? n : sizeof(line) - 1), &written, nullptr);
}

void Close() {
  Trace("close");
  tracing = false;
  if (writer) {
    WaitForSingleObject(writer, INFINITE);
    CloseHandle(writer);
    writer = nullptr;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_pass != INVALID_HANDLE_VALUE) {
    CloseHandle(g_pass);
    g_pass = INVALID_HANDLE_VALUE;
  }
  if (g_file == INVALID_HANDLE_VALUE) return;
  CloseHandle(g_file);
  g_file = INVALID_HANDLE_VALUE;
}

}  // namespace gta6d::log
