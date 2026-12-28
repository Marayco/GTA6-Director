#include "core/text_file.h"

#include <windows.h>

#include <algorithm>

#include "core/film_io.h"

namespace gta6d {
namespace {

uint64_t Ticks(const FILETIME& time) { return (static_cast<uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime; }

}  // namespace

std::wstring WideText(const std::string& text) {
  if (text.empty()) return {};
  const int count = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring out(static_cast<size_t>(std::max(0, count)), L'\0');
  if (count > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), count);
  return out;
}

std::string NarrowText(const std::wstring& text) {
  if (text.empty()) return {};
  const int count =
      WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<size_t>(std::max(0, count)), '\0');
  if (count > 0) {
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), count, nullptr, nullptr);
  }
  return out;
}

std::string WindowsMessage(uint32_t code) {
  wchar_t* text = nullptr;
  const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                          FORMAT_MESSAGE_IGNORE_INSERTS,
                                      nullptr, code, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
  std::wstring message = length && text ? std::wstring(text, length) : std::wstring();
  if (text) LocalFree(text);
  while (!message.empty() && (message.back() == L'\n' || message.back() == L'\r' || message.back() == L'.')) {
    message.pop_back();
  }
  return message.empty() ? "Windows error " + std::to_string(code) : NarrowText(message);
}

bool ReadText(const std::string& path, std::string* text, std::string* error) {
  // Beside another that reads it, or holds it to move it (a cloud drive).
  const HANDLE file = CreateFileW(WideText(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    *error = WindowsMessage(GetLastError());
    return false;
  }
  LARGE_INTEGER size{};
  bool ok = GetFileSizeEx(file, &size) != FALSE;
  if (ok && size.QuadPart > static_cast<LONGLONG>(kMostFilmBytes)) {
    CloseHandle(file);
    *error = "The file is too large to be a film";
    return false;
  }
  std::string out(ok ? static_cast<size_t>(size.QuadPart) : 0, '\0');
  DWORD read = 0;
  if (ok && !out.empty()) ok = ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &read, nullptr) != FALSE;
  const DWORD code = GetLastError();
  CloseHandle(file);
  if (!ok || read != out.size()) {
    *error = ok ? "The file changed while it was read" : WindowsMessage(code);
    return false;
  }
  *text = std::move(out);
  return true;
}

bool WriteText(const std::string& path, const std::string& text, std::string* error, bool replace) {
  if (text.size() > kMostFilmBytes) {
    *error = "it has more recorded in it than one file can hold";   // it would be saved, and never opened again
    return false;
  }
  const std::wstring target = WideText(path);
  const std::wstring temporary = target + L".saving";
  const HANDLE file =
      CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    *error = WindowsMessage(GetLastError());
    return false;
  }
  DWORD written = 0;
  bool ok = text.empty() || WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) != FALSE;
  ok = ok && written == text.size() && FlushFileBuffers(file) != FALSE;
  DWORD code = GetLastError();
  CloseHandle(file);
  if (ok) {
    ok = MoveFileExW(temporary.c_str(), target.c_str(), (replace ? MOVEFILE_REPLACE_EXISTING : 0) | MOVEFILE_WRITE_THROUGH) !=
         FALSE;
    code = GetLastError();
  }
  if (!ok) {
    *error = code != 0 ? WindowsMessage(code) : "Windows did not write all of it";
    DeleteFileW(temporary.c_str());
    return false;
  }
  return true;
}

bool FlushFile(const std::wstring& path) {
  for (int tries = 0; tries < 5; ++tries) {
    if (tries > 0) Sleep(50);
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) continue;
    const bool done = FlushFileBuffers(file) != FALSE;
    CloseHandle(file);
    return done;
  }
  return true;
}

bool RenameFile(const std::string& from, const std::string& to, std::string* error) {
  if (MoveFileExW(WideText(from).c_str(), WideText(to).c_str(), MOVEFILE_WRITE_THROUGH)) return true;
  *error = WindowsMessage(GetLastError());
  return false;
}

bool FileExists(const std::string& path) {
  const DWORD attributes = GetFileAttributesW(WideText(path).c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool FolderExists(const std::string& path) {
  const DWORD attributes = path.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(WideText(path).c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool MakeFolder(const std::string& path) {
  if (CreateDirectoryW(WideText(path).c_str(), nullptr)) return true;
  // For the root of a drive or of a share Windows says that it may not be made, and not that it is there.
  return GetLastError() == ERROR_ALREADY_EXISTS || FolderExists(path);
}

bool CanWriteIn(const std::string& folder) {
  const std::wstring probe = WideText(folder) + L"\\writing-" + std::to_wstring(GetCurrentProcessId()) + L".tmp";
  for (int again = 0; again < 3; ++again) {
    if (again) Sleep(50);
    if (!MakeFolder(folder)) continue;
    const HANDLE file = CreateFileW(probe.c_str(), GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (file == INVALID_HANDLE_VALUE) continue;
    CloseHandle(file);
    return true;
  }
  return false;
}

int64_t FileWritten(const std::string& path) {
  WIN32_FILE_ATTRIBUTE_DATA found = {};
  return GetFileAttributesExW(WideText(path).c_str(), GetFileExInfoStandard, &found) ? UnixSeconds(Ticks(found.ftLastWriteTime)) : 0;
}

int64_t UnixSeconds(uint64_t windows_time) { return static_cast<int64_t>(windows_time / 10000000ull) - 11644473600ll; }

}  // namespace gta6d
