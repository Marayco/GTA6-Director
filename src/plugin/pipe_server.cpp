#include "plugin/pipe_server.h"

#include <windows.h>

#include <sddl.h>

#include <atomic>
#include <mutex>

#include "core/guarded_work.h"
#include "core/protocol.h"
#include "plugin/log.h"

namespace gta6d {
namespace {

constexpr size_t kMaxLine = 4u << 20;
std::mutex g_stop_mutex;
HANDLE g_stop_event = nullptr;
std::atomic<bool> g_stop_requested{false};

bool WriteAll(HANDLE pipe, const std::string& data) {
  HANDLE write_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!write_event) return false;
  size_t sent = 0;
  while (sent < data.size()) {
    ResetEvent(write_event);
    DWORD written = 0;
    const size_t left = data.size() - sent;
    const DWORD chunk = static_cast<DWORD>(left < 65536 ? left : 65536);
    OVERLAPPED ov{};
    ov.hEvent = write_event;
    bool ok = WriteFile(pipe, data.data() + sent, chunk, &written, &ov) != FALSE;
    if (!ok && GetLastError() == ERROR_IO_PENDING) {
      ok = GetOverlappedResult(pipe, &ov, &written, TRUE) != FALSE;
    }
    if (!ok || written == 0) {
      CloseHandle(write_event);
      return false;
    }
    sent += written;
  }
  CloseHandle(write_event);
  return true;
}

// Serves one connected client until it disconnects or a handler asks to stop.
bool ServeClient(HANDLE pipe, HANDLE stop_event, const LineHandler& handler) {
  std::string pending;
  char buffer[4096];
  HANDLE read_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!read_event) return false;
  for (;;) {
    ResetEvent(read_event);
    OVERLAPPED ov{};
    ov.hEvent = read_event;
    DWORD got = 0;
    bool ok = ReadFile(pipe, buffer, sizeof(buffer), &got, &ov) != FALSE;
    if (!ok) {
      if (GetLastError() == ERROR_IO_PENDING) {
        HANDLE waits[2] = {read_event, stop_event};
        const DWORD count = stop_event ? 2u : 1u;
        const DWORD w = WaitForMultipleObjects(count, waits, FALSE, INFINITE);
        if (w == WAIT_OBJECT_0 + 1) {
          CancelIoEx(pipe, &ov);
          GetOverlappedResult(pipe, &ov, &got, TRUE);
          CloseHandle(read_event);
          return true;
        }
        ok = w == WAIT_OBJECT_0 && GetOverlappedResult(pipe, &ov, &got, TRUE) != FALSE;
      }
    }
    if (!ok || got == 0) {
      CloseHandle(read_event);
      return g_stop_requested.load(std::memory_order_acquire);
    }
    pending.append(buffer, got);
    for (size_t newline; (newline = pending.find('\n')) != std::string::npos;) {
      std::string line = pending.substr(0, newline);
      pending.erase(0, newline + 1);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      bool stop = false;
      std::string reply;
      char why[kWhyRoom] = "";
      if (!RunWork([&] { reply = handler(line, &stop); }, why)) {
        log::Line("pipe: a command ended in the middle: %s", why);
        reply = protocol::Error(why);
      }
      reply.push_back('\n');
      const bool sent = WriteAll(pipe, reply);
      if (stop || g_stop_requested.load(std::memory_order_acquire)) {
        FlushFileBuffers(pipe);
        CloseHandle(read_event);
        return true;
      }
      if (!sent) {
        CloseHandle(read_event);
        return false;
      }
    }
    if (pending.size() > kMaxLine) {
      WriteAll(pipe, protocol::Error("request line too long") + "\n");
      CloseHandle(read_event);
      return false;
    }
  }
}

std::wstring PipeName(unsigned long pid) { return L"\\\\.\\pipe\\gta6director-" + std::to_wstring(pid); }

// Who may open the pipe: the system, the administrators group, and the account this process
// runs as; nobody else. Naming the account matters when the game was started as
// administrator: the tools that talk to the plugin are not elevated, and the protection a
// pipe gets by default from an elevated process would shut them out. The label keeps the
// pipe at the ordinary (medium) integrity level for the same reason.
std::wstring PipeProtection() {
  std::wstring sddl = L"D:(A;;GA;;;SY)(A;;GA;;;BA)";
  HANDLE token = nullptr;
  if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
    BYTE buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]{};
    DWORD size = 0;
    if (GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size)) {
      LPWSTR text = nullptr;
      if (ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid, &text)) {
        sddl += L"(A;;GRGW;;;" + std::wstring(text) + L")";
        LocalFree(text);
      }
    }
    CloseHandle(token);
  }
  return sddl + L"S:(ML;;NW;;;ME)";
}

}  // namespace

void RequestUnload() {
  std::lock_guard<std::mutex> lock(g_stop_mutex);
  g_stop_requested.store(true, std::memory_order_release);
  if (g_stop_event) SetEvent(g_stop_event);
}

bool PipeServed(unsigned long pid) {
  // Waits a millisecond for a free instance: only a pipe that does not exist fails with "not found".
  return WaitNamedPipeW(PipeName(pid).c_str(), 1) || GetLastError() != ERROR_FILE_NOT_FOUND;
}

bool RunPipeServer(unsigned long pid, const LineHandler& handler) {
  const std::wstring name = PipeName(pid);

  HANDLE stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  HANDLE connect_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  {
    std::lock_guard<std::mutex> lock(g_stop_mutex);
    g_stop_requested.store(false, std::memory_order_release);
    g_stop_event = stop_event;
  }

  PSECURITY_DESCRIPTOR descriptor = nullptr;
  SECURITY_ATTRIBUTES attributes{};
  attributes.nLength = sizeof(attributes);
  if (ConvertStringSecurityDescriptorToSecurityDescriptorW(PipeProtection().c_str(), SDDL_REVISION_1, &descriptor,
                                                           nullptr)) {
    attributes.lpSecurityDescriptor = descriptor;
  } else {
    log::Line("pipe: cannot build its protection (%lu); using the default", GetLastError());
  }

  int failures = 0;
  bool stopped = false;
  for (;;) {
    if (g_stop_requested.load(std::memory_order_acquire)) {
      stopped = true;
      break;
    }
    // FIRST_PIPE_INSTANCE: if anything else already owns this name, fail instead of joining it.
    HANDLE pipe = CreateNamedPipeW(
        name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE | FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 1u << 16,
        1u << 16, 0, descriptor ? &attributes : nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
      log::Line("pipe: CreateNamedPipe failed (%lu)", GetLastError());
      if (++failures >= 20) break;
      Sleep(250);
      continue;
    }
    failures = 0;
    ResetEvent(connect_event);
    OVERLAPPED ov{};
    ov.hEvent = connect_event;
    bool connected = ConnectNamedPipe(pipe, &ov) != FALSE;
    if (!connected) {
      const DWORD err = GetLastError();
      if (err == ERROR_PIPE_CONNECTED) {
        connected = true;
      } else if (err == ERROR_IO_PENDING) {
        HANDLE waits[2] = {connect_event, stop_event};
        const DWORD w = WaitForMultipleObjects(stop_event ? 2u : 1u, waits, FALSE, INFINITE);
        if (w == WAIT_OBJECT_0) {
          DWORD dummy = 0;
          connected = GetOverlappedResult(pipe, &ov, &dummy, TRUE) != FALSE;
        } else {
          CancelIoEx(pipe, &ov);
          DWORD dummy = 0;
          GetOverlappedResult(pipe, &ov, &dummy, TRUE);
        }
      }
    }
    bool stop = g_stop_requested.load(std::memory_order_acquire);
    char why[kWhyRoom] = "";
    if (!stop && connected && !RunWork([&] { stop = ServeClient(pipe, stop_event, handler); }, why)) {
      log::Line("pipe: a client was let go: %s", why);
    }
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
    if (stop || g_stop_requested.load(std::memory_order_acquire)) {
      stopped = true;
      break;
    }
  }
  {
    std::lock_guard<std::mutex> lock(g_stop_mutex);
    g_stop_event = nullptr;
  }
  if (connect_event) CloseHandle(connect_event);
  if (stop_event) CloseHandle(stop_event);
  if (descriptor) LocalFree(descriptor);
  return stopped;
}

}  // namespace gta6d
