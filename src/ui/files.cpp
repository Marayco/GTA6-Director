#include "ui/dialog_input.h"
#include "ui/files.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <mutex>

#include "core/file_names.h"
#include "core/film_io.h"

namespace gta6d::ui {
namespace {

std::wstring Wide(const std::string& text) {
  if (text.empty()) return {};
  const int count = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring out(static_cast<size_t>(std::max(0, count)), L'\0');
  if (count > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), count);
  return out;
}

std::string Narrow(const std::wstring& text) {
  if (text.empty()) return {};
  const int count =
      WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<size_t>(std::max(0, count)), '\0');
  if (count > 0) {
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), count, nullptr, nullptr);
  }
  return out;
}

std::string SystemMessage(DWORD code) {
  wchar_t* text = nullptr;
  const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                          FORMAT_MESSAGE_IGNORE_INSERTS,
                                      nullptr, code, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
  std::wstring message = length && text ? std::wstring(text, length) : std::wstring();
  if (text) LocalFree(text);
  while (!message.empty() && (message.back() == L'\n' || message.back() == L'\r' || message.back() == L'.')) {
    message.pop_back();
  }
  return message.empty() ? "Windows error " + std::to_string(code) : Narrow(message);
}

bool MakeFolder(const std::wstring& folder) {
  if (CreateDirectoryW(folder.c_str(), nullptr)) return true;
  return GetLastError() == ERROR_ALREADY_EXISTS;
}

// Seconds since 1970 from a FILETIME (100 ns steps since 1601).
int64_t UnixSeconds(const FILETIME& time) {
  const uint64_t ticks = (static_cast<uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
  return static_cast<int64_t>(ticks / 10000000ull) - 11644473600ll;
}

// "GTA6 Director" in one of Windows' own folders; empty when Windows does not say where that is.
std::string OursIn(REFKNOWNFOLDERID id) {
  PWSTR where = nullptr;
  std::wstring folder;
  if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &where)) && where) {
    folder = std::wstring(where) + L"\\GTA6 Director";
  }
  if (where) CoTaskMemFree(where);
  return folder.empty() ? std::string() : Narrow(folder);
}

// The folder a process names for itself in its environment; empty when it names none. The offline loop test gives its
// stand-in process one, so that the film kept in Documents stays as it is.
std::string OwnFolder() {
  wchar_t value[MAX_PATH]{};
  const DWORD n = GetEnvironmentVariableW(L"GTA6D_HOME", value, MAX_PATH);
  return n > 0 && n < MAX_PATH ? Narrow(value) : std::string();
}

bool FolderThere(const std::string& folder) {
  const DWORD attributes = folder.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(Wide(folder).c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

// Whether a file can be made in it, by making one: a folder Windows keeps the game out of is there all the same.
// Asked again before the answer is no, for that sends everything elsewhere until the game closes.
bool CanWriteIn(const std::string& folder) {
  const std::wstring wide = Wide(folder);
  const std::wstring probe = wide + L"\\writing-" + std::to_wstring(GetCurrentProcessId()) + L".tmp";
  for (int again = 0; again < 3; ++again) {
    if (again) Sleep(50);
    if (!MakeFolder(wide)) continue;
    const HANDLE file = CreateFileW(probe.c_str(), GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (file == INVALID_HANDLE_VALUE) continue;
    CloseHandle(file);
    return true;
  }
  return false;
}

constexpr ULONGLONG kAskHomeAgainMs = 5000;
std::mutex home_mutex;        // the three below
std::string home_folder;      // once one is found
std::string home_other;       // the other one, when it is there
bool home_documents = true;
ULONGLONG home_failed_at = 0; // GetTickCount64; 0: never

// With home_mutex held.
void FindHome() {
  if (!home_folder.empty()) return;
  const ULONGLONG now = GetTickCount64();
  if (home_failed_at != 0 && now - home_failed_at < kAskHomeAgainMs) return;
  const std::string own = OwnFolder();
  const std::string documents = own.empty() ? OursIn(FOLDERID_Documents) : own;
  const std::string local = own.empty() ? OursIn(FOLDERID_LocalAppData) : std::string();
  home_folder = FirstWritable({documents, local}, &CanWriteIn);
  if (home_folder.empty()) {
    home_failed_at = now;
    return;
  }
  home_documents = home_folder == documents;
  const std::string& other = home_documents ? local : documents;
  if (FolderThere(other)) home_other = other;
}

}  // namespace

std::string HomeFolder() {
  std::lock_guard<std::mutex> lock(home_mutex);
  FindHome();
  return home_folder;
}

bool HomeIsDocuments() {
  std::lock_guard<std::mutex> lock(home_mutex);
  FindHome();
  return home_documents;
}

std::string OtherHomeFolder() {
  std::lock_guard<std::mutex> lock(home_mutex);
  FindHome();
  return home_other;
}

std::string FilmsFolder() {
  const std::string home = HomeFolder();
  if (home.empty()) return {};
  const std::string films = home + "\\Films";
  return MakeFolder(Wide(films)) ? films : std::string();
}

std::string StillsFolder() {
  const std::string home = HomeFolder();
  if (home.empty()) return {};
  const std::string stills = home + "\\Stills";
  return MakeFolder(Wide(stills)) ? stills : std::string();
}

std::string QueueFolder() {
  const std::string home = HomeFolder();
  if (home.empty()) return {};
  const std::string queue = home + "\\Render Queue";
  return MakeFolder(Wide(queue)) ? queue : std::string();
}

// Called on a dedicated STA so the editor continues to draw during selection.
static std::string PickPath(const wchar_t* title, bool cube) {
  // Open from the first moment of this thread to the last: CloseFolderPicker waits for all of it.
  struct Held {
    Held() {
      folder_thread.store(GetCurrentThreadId());
      folder_open.store(true);
    }
    ~Held() {
      folder_closed_at.store(GetTickCount64());
      folder_open.store(false);
    }
  } held;
  if (folder_leaving.load()) return {};
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return {};
  const HWND owner = folder_owner ? reinterpret_cast<HWND>(folder_owner()) : nullptr;
  if (folder_input) folder_input(true);
  IFileOpenDialog* picker = nullptr;
  std::string result;
  if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&picker)))) {
    FILEOPENDIALOGOPTIONS options = 0;
    picker->GetOptions(&options);
    picker->SetOptions(options | (cube ? FOS_FILEMUSTEXIST : FOS_PICKFOLDERS) | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR);
    picker->SetTitle(title);
    const COMDLG_FILTERSPEC cubes{L"LUT files (*.cube)", L"*.cube"};
    if (cube) picker->SetFileTypes(1, &cubes);
    IShellItem* selected = nullptr;
    if (SUCCEEDED(picker->Show(owner)) && SUCCEEDED(picker->GetResult(&selected))) {
      PWSTR path = nullptr;
      if (SUCCEEDED(selected->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        result = Narrow(path);
        CoTaskMemFree(path);
      }
      selected->Release();
    }
    picker->Release();
  }
  if (folder_input) folder_input(false);
  CoUninitialize();
  return result;
}

std::string PickVideoFolder() { return PickPath(L"Choose video output folder", false); }
std::string PickCubeFile() { return PickPath(L"Choose a LUT", true); }

bool CloseFolderPicker(uint32_t wait_ms) {
  folder_leaving.store(true);
  const ULONGLONG deadline = GetTickCount64() + wait_ms;
  while (folder_open.load()) {
    if (GetTickCount64() >= deadline) return false;
    // A question the picker asks has a window of its own and holds the picker's shut: that one goes first. Asked again
    // until all are gone: the picker may be on its way up.
    EnumThreadWindows(
        folder_thread.load(),
        [](HWND window, LPARAM) -> BOOL {
          if (IsWindowVisible(window) && IsWindowEnabled(window)) PostMessageW(window, WM_CLOSE, 0, 0);
          return TRUE;
        },
        0);
    Sleep(100);
  }
  return true;
}

std::string VideosFolder() {
  const std::string home = HomeFolder();
  if (home.empty()) return {};
  const std::string videos = home + "\\Videos";
  return MakeFolder(Wide(videos)) ? videos : std::string();
}

bool ReadText(const std::string& path, std::string* text, std::string* error) {
  // Beside another that reads it, or holds it to move it (a cloud drive).
  const HANDLE file = CreateFileW(Wide(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    *error = SystemMessage(GetLastError());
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
    *error = ok ? "The file changed while it was read" : SystemMessage(code);
    return false;
  }
  *text = std::move(out);
  return true;
}

bool WriteText(const std::string& path, const std::string& text, std::string* error) {
  if (text.size() > kMostFilmBytes) {
    *error = "it has more recorded in it than one file can hold";   // it would be saved, and never opened again
    return false;
  }
  const std::wstring target = Wide(path);
  const std::wstring temporary = target + L".saving";
  const HANDLE file =
      CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    *error = SystemMessage(GetLastError());
    return false;
  }
  DWORD written = 0;
  bool ok = text.empty() || WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) != FALSE;
  ok = ok && written == text.size() && FlushFileBuffers(file) != FALSE;
  DWORD code = GetLastError();
  CloseHandle(file);
  if (ok) {
    ok = MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
    code = GetLastError();
  }
  if (!ok) {
    *error = code != 0 ? SystemMessage(code) : "Windows did not write all of it";
    DeleteFileW(temporary.c_str());
    return false;
  }
  return true;
}

bool RenameFile(const std::string& from, const std::string& to, std::string* error) {
  if (MoveFileExW(Wide(from).c_str(), Wide(to).c_str(), MOVEFILE_WRITE_THROUGH)) return true;
  *error = SystemMessage(GetLastError());
  return false;
}

bool FileExists(const std::string& path) {
  const DWORD attributes = GetFileAttributesW(Wide(path).c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

int64_t FileWritten(const std::string& path) {
  WIN32_FILE_ATTRIBUTE_DATA found = {};
  return GetFileAttributesExW(Wide(path).c_str(), GetFileExInfoStandard, &found) ? UnixSeconds(found.ftLastWriteTime) : 0;
}

namespace {

void AddFilmsIn(const std::string& folder, std::vector<SavedFilm>* films) {
  WIN32_FIND_DATAW found{};
  const std::wstring pattern = Wide(folder) + L"\\*" + Wide(kFilmExtension);
  const HANDLE search = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr, 0);
  if (search == INVALID_HANDLE_VALUE) return;
  const size_t extension = sizeof(kFilmExtension) - 1;
  do {
    if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
    const std::string name = Narrow(found.cFileName);
    if (name.size() <= extension) continue;
    SavedFilm film;
    film.name = name.substr(0, name.size() - extension);
    film.path = folder + "\\" + name;
    film.modified = UnixSeconds(found.ftLastWriteTime);
    films->push_back(std::move(film));
  } while (FindNextFileW(search, &found));
  FindClose(search);
}

}  // namespace

std::vector<SavedFilm> SavedFilms() {
  std::vector<SavedFilm> films;
  if (const std::string folder = FilmsFolder(); !folder.empty()) AddFilmsIn(folder, &films);
  if (const std::string other = OtherHomeFolder(); !other.empty()) AddFilmsIn(other + "\\Films", &films);
  std::sort(films.begin(), films.end(), [](const SavedFilm& a, const SavedFilm& b) { return a.modified > b.modified; });
  return films;
}

std::string WhenText(int64_t seconds) {
  const std::time_t at = static_cast<std::time_t>(seconds);
  const std::time_t now = std::time(nullptr);
  std::tm when{};
  std::tm today{};
  if (localtime_s(&when, &at) != 0 || localtime_s(&today, &now) != 0) return {};
  char text[48];
  // The day before today, counted on the calendar rather than as 24 hours back.
  std::tm yesterday = today;
  yesterday.tm_mday -= 1;
  std::mktime(&yesterday);
  if (when.tm_year == today.tm_year && when.tm_yday == today.tm_yday) {
    std::snprintf(text, sizeof(text), "Today %02d:%02d", when.tm_hour, when.tm_min);
  } else if (when.tm_year == yesterday.tm_year && when.tm_yday == yesterday.tm_yday) {
    std::snprintf(text, sizeof(text), "Yesterday %02d:%02d", when.tm_hour, when.tm_min);
  } else {
    static const char* const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                          "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    std::snprintf(text, sizeof(text), "%d %s %d", when.tm_mday, kMonths[when.tm_mon % 12], when.tm_year + 1900);
  }
  return text;
}

bool ShowFolder(const std::string& folder, std::string* error) {
  wchar_t windows[MAX_PATH] = {};
  if (!GetWindowsDirectoryW(windows, MAX_PATH)) {
    *error = SystemMessage(GetLastError());
    return false;
  }
  const std::wstring program = std::wstring(windows) + L"\\explorer.exe";
  std::wstring line = L"\"" + program + L"\" \"" + Wide(folder) + L"\"";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
    *error = SystemMessage(GetLastError());
    return false;
  }
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return true;
}

int64_t ProcessStarted(uint32_t pid) {
  const HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!process) return 0;
  FILETIME made{}, ended{}, kernel{}, user{};
  const bool runs = WaitForSingleObject(process, 0) == WAIT_TIMEOUT && GetProcessTimes(process, &made, &ended, &kernel, &user);
  CloseHandle(process);
  return runs ? UnixSeconds(made) : 0;
}

}  // namespace gta6d::ui
