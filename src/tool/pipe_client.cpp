#include "tool/pipe_client.h"

namespace gta6d::tool {
namespace {

// One overlapped read or write reusing a caller-owned manual-reset event, giving up at the deadline.
bool Transfer(HANDLE pipe, HANDLE event, bool write, void* buffer, DWORD size, ULONGLONG deadline, DWORD* done) {
  ResetEvent(event);
  OVERLAPPED overlapped{};
  overlapped.hEvent = event;
  BOOL ok = write ? WriteFile(pipe, buffer, size, nullptr, &overlapped)
                  : ReadFile(pipe, buffer, size, nullptr, &overlapped);
  if (!ok && GetLastError() == ERROR_IO_PENDING) {
    const ULONGLONG now = GetTickCount64();
    const DWORD wait = now >= deadline ? 0 : static_cast<DWORD>(deadline - now);
    if (WaitForSingleObject(event, wait) != WAIT_OBJECT_0) {
      CancelIo(pipe);
      GetOverlappedResult(pipe, &overlapped, done, TRUE);  // wait for the cancel to land
      return false;
    }
    ok = TRUE;
  }
  if (ok) ok = GetOverlappedResult(pipe, &overlapped, done, FALSE);
  return ok != 0;
}

HANDLE OpenPipe(DWORD pid, DWORD timeout_ms, std::string* error) {
  wchar_t name[64];
  swprintf_s(name, L"\\\\.\\pipe\\gta6director-%lu", pid);
  const ULONGLONG deadline = GetTickCount64() + timeout_ms;
  for (;;) {
    HANDLE pipe = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                              FILE_FLAG_OVERLAPPED, nullptr);
    if (pipe != INVALID_HANDLE_VALUE) return pipe;
    const DWORD code = GetLastError();
    if (code != ERROR_PIPE_BUSY) {
      *error = code == ERROR_FILE_NOT_FOUND ? "plugin pipe not found (is the plugin loaded?)"
                                            : "cannot open plugin pipe (error " + std::to_string(code) + ")";
      return INVALID_HANDLE_VALUE;
    }
    const ULONGLONG now = GetTickCount64();
    if (now >= deadline) {
      *error = "plugin pipe stayed busy";
      return INVALID_HANDLE_VALUE;
    }
    // Between two clients the server may briefly be transitioning; retry instead of failing.
    if (!WaitNamedPipeW(name, static_cast<DWORD>(deadline - now))) Sleep(10);
  }
}

bool ExchangeLine(HANDLE pipe, HANDLE event, const std::string& line, DWORD timeout_ms, std::string* pending,
                  std::string* reply, std::string* error) {
  const ULONGLONG deadline = GetTickCount64() + timeout_ms;
  std::string request = line;
  request.push_back('\n');
  DWORD done = 0;
  size_t sent = 0;
  while (sent < request.size()) {
    if (!Transfer(pipe, event, true, request.data() + sent, static_cast<DWORD>(request.size() - sent),
                  deadline, &done) ||
        done == 0) {
      *error = "could not send the request";
      return false;
    }
    sent += done;
  }

  char buffer[65536];
  for (;;) {
    const size_t newline = pending->find('\n');
    if (newline != std::string::npos) {
      reply->assign(pending->data(), newline);
      if (!reply->empty() && reply->back() == '\r') reply->pop_back();
      pending->erase(0, newline + 1);
      return true;
    }
    if (!Transfer(pipe, event, false, buffer, sizeof(buffer), deadline, &done) || done == 0) {
      *error = pending->empty() ? "no reply from the plugin" : "reply was cut off";
      return false;
    }
    pending->append(buffer, done);
  }
}

}  // namespace

bool PipeRequest(DWORD pid, const std::string& line, DWORD timeout_ms, std::string* reply,
                 std::string* error) {
  HANDLE pipe = OpenPipe(pid, timeout_ms, error);
  if (pipe == INVALID_HANDLE_VALUE) return false;
  HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!event) {
    CloseHandle(pipe);
    *error = "cannot create pipe event";
    return false;
  }
  std::string pending;
  const bool ok = ExchangeLine(pipe, event, line, timeout_ms, &pending, reply, error);
  CloseHandle(event);
  CloseHandle(pipe);
  return ok;
}

bool PipeBatch(DWORD pid, DWORD timeout_ms, bool (*next_line)(void* ctx, std::string* line),
               void (*on_reply)(void* ctx, const std::string& reply), void* ctx, std::string* error) {
  HANDLE pipe = INVALID_HANDLE_VALUE;
  HANDLE event = nullptr;
  std::string pending;
  std::string line;
  std::string reply;
  bool ok = true;
  while (next_line(ctx, &line)) {
    if (pipe == INVALID_HANDLE_VALUE) {
      pipe = OpenPipe(pid, timeout_ms, error);
      if (pipe == INVALID_HANDLE_VALUE) {
        ok = false;
        break;
      }
      event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
      if (!event) {
        *error = "cannot create pipe event";
        ok = false;
        break;
      }
    }
    if (!ExchangeLine(pipe, event, line, timeout_ms, &pending, &reply, error)) {
      ok = false;
      break;
    }
    on_reply(ctx, reply);
  }
  if (event) CloseHandle(event);
  if (pipe != INVALID_HANDLE_VALUE) CloseHandle(pipe);
  return ok;
}

}  // namespace gta6d::tool
