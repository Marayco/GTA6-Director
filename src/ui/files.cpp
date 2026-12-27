#include "ui/dialog_input.h"
#include "ui/files.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <mutex>

#include "core/file_names.h"
#include "core/film_io.h"

namespace gta6d::ui {
namespace {

bool MakeFolder(const std::wstring& folder) {
  if (CreateDirectoryW(folder.c_str(), nullptr)) return true;
  return GetLastError() == ERROR_ALREADY_EXISTS;
}

// "GTA6 Director" in one of Windows' own folders; empty when Windows does not say where that is.
std::string OursIn(REFKNOWNFOLDERID id) {
  PWSTR where = nullptr;
  std::wstring folder;
  if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &where)) && where) {
    folder = std::wstring(where) + L"\\GTA6 Director";
  }
  if (where) CoTaskMemFree(where);
  return folder.empty() ? std::string() : NarrowText(folder);
}

// The folder a process names for itself in its environment; empty when it names none. The offline loop test gives its
// stand-in process one, so that the film kept in Documents stays as it is.
std::string OwnFolder() {
  wchar_t value[MAX_PATH]{};
  const DWORD n = GetEnvironmentVariableW(L"GTA6D_HOME", value, MAX_PATH);
  return n > 0 && n < MAX_PATH ? NarrowText(value) : std::string();
}

// Whether a file can be made in it, by making one: a folder Windows keeps the game out of is there all the same.
// Asked again before the answer is no, for that sends everything elsewhere until the game closes.
bool CanWriteIn(const std::string& folder) {
  const std::wstring wide = WideText(folder);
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
  if (FolderExists(other)) home_other = other;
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
  return MakeFolder(WideText(films)) ? films : std::string();
}

std::string StillsFolder() {
  const std::string home = HomeFolder();
  if (home.empty()) return {};
  const std::string stills = home + "\\Stills";
  return MakeFolder(WideText(stills)) ? stills : std::string();
}

std::string QueueFolder() {
  const std::string home = HomeFolder();
  if (home.empty()) return {};
  const std::string queue = home + "\\Render Queue";
  return MakeFolder(WideText(queue)) ? queue : std::string();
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
        result = NarrowText(path);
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
std::string PickDiagnosticsFolder() { return PickPath(L"Choose where diagnostics are saved", false); }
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

std::string DiagnosticsFolder(const std::string& chosen) {
  std::string folder = chosen;
  if (folder.empty()) {
    const std::string home = HomeFolder();
    if (home.empty()) return {};
    folder = home + "\\Diagnostics";
  }
  return MakeFolder(WideText(folder)) ? folder : std::string();
}

std::string VideosFolder() {
  const std::string home = HomeFolder();
  if (home.empty()) return {};
  const std::string videos = home + "\\Videos";
  return MakeFolder(WideText(videos)) ? videos : std::string();
}

std::vector<std::string> FilmsFolders() {
  std::vector<std::string> folders{FilmsFolder()};
  if (const std::string other = OtherHomeFolder(); !other.empty()) folders.push_back(other + "\\Films");
  return folders;
}

std::vector<SavedFilm> SavedFilms() { return ListFilms(FilmsFolders()).films; }

namespace {

// Asked before each file goes: stopped when Windows would delete it for good, as it does with one too large for the bin and on
// a drive without one.
class OnlyToTheBin final : public IFileOperationProgressSink {
 public:
  bool kept = false;   // one was stopped

  IFACEMETHODIMP QueryInterface(REFIID id, void** out) override {
    const bool known = id == __uuidof(IUnknown) || id == __uuidof(IFileOperationProgressSink);
    *out = known ? static_cast<IFileOperationProgressSink*>(this) : nullptr;
    return known ? S_OK : E_NOINTERFACE;
  }
  IFACEMETHODIMP_(ULONG) AddRef() override { return 2; }   // it lives on the stack, longer than the operation
  IFACEMETHODIMP_(ULONG) Release() override { return 1; }
  IFACEMETHODIMP PreDeleteItem(DWORD flags, IShellItem*) override {
    if (flags & TSF_DELETE_RECYCLE_IF_POSSIBLE) return S_OK;
    kept = true;
    return E_ABORT;
  }
  IFACEMETHODIMP StartOperations() override { return S_OK; }
  IFACEMETHODIMP FinishOperations(HRESULT) override { return S_OK; }
  IFACEMETHODIMP PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
  IFACEMETHODIMP PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
  IFACEMETHODIMP PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
  IFACEMETHODIMP PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
  IFACEMETHODIMP PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
  IFACEMETHODIMP PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
  IFACEMETHODIMP PostDeleteItem(DWORD, IShellItem*, HRESULT, IShellItem*) override { return S_OK; }
  IFACEMETHODIMP PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
  IFACEMETHODIMP PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
  IFACEMETHODIMP UpdateProgress(UINT, UINT) override { return S_OK; }
  IFACEMETHODIMP ResetTimer() override { return S_OK; }
  IFACEMETHODIMP PauseTimer() override { return S_OK; }
  IFACEMETHODIMP ResumeTimer() override { return S_OK; }
};

// Whether the person has Windows delete for good on that drive: "Don't move files to the Recycle Bin". Windows does not say so
// when it is asked for each file.
bool BinIsOff(const std::string& path) {
  wchar_t drive[MAX_PATH] = L"", volume[64] = L"";   // as \\?\Volume{...}\ , whose number the setting has
  if (!GetVolumePathNameW(WideText(path).c_str(), drive, MAX_PATH) || !GetVolumeNameForVolumeMountPointW(drive, volume, 64)) return false;
  const std::wstring name = volume;
  const size_t from = name.find(L'{');
  if (from == std::wstring::npos) return false;
  const std::wstring key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\BitBucket\\Volume\\" + name.substr(from, name.find(L'}') + 1 - from);
  DWORD off = 0, bytes = sizeof(off);
  return RegGetValueW(HKEY_CURRENT_USER, key.c_str(), L"NukeOnDelete", RRF_RT_REG_DWORD, nullptr, &off, &bytes) == ERROR_SUCCESS && off != 0;
}

HRESULT Recycle(const std::vector<std::string>& paths, OnlyToTheBin* sink) {
  IFileOperation* operation = nullptr;
  HRESULT result = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&operation));
  if (FAILED(result)) return result;
  result = operation->SetOperationFlags(FOF_ALLOWUNDO | FOF_NO_UI | FOFX_ADDUNDORECORD | FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE);
  for (size_t i = 0; SUCCEEDED(result) && i < paths.size(); ++i) {
    IShellItem* item = nullptr;
    result = SHCreateItemFromParsingName(WideText(paths[i]).c_str(), nullptr, IID_PPV_ARGS(&item));
    if (FAILED(result)) break;
    result = operation->DeleteItem(item, sink);
    item->Release();
  }
  if (SUCCEEDED(result)) result = operation->PerformOperations();
  BOOL stopped = FALSE;
  if (SUCCEEDED(result) && SUCCEEDED(operation->GetAnyOperationsAborted(&stopped)) && stopped) result = E_ABORT;
  operation->Release();
  return result;
}

}  // namespace

bool ToRecycleBin(const std::vector<std::string>& paths, std::string* error) {
  if (!paths.empty() && BinIsOff(paths[0])) {
    *error = "the recycle bin is switched off for that drive in Windows";
    return false;
  }
  if (const HRESULT started = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE); FAILED(started)) {
    *error = WindowsMessage(static_cast<uint32_t>(started));
    return false;
  }
  OnlyToTheBin sink;
  const HRESULT result = Recycle(paths, &sink);
  CoUninitialize();
  // What counts is whether the first of them is gone: the rest is only what belongs to it.
  if (!paths.empty() && !FileExists(paths[0]) && !FolderExists(paths[0])) return true;
  *error = sink.kept || SUCCEEDED(result) ? "Windows cannot put it into the recycle bin"
           : result == E_ABORT           ? "another program has it open"
                                         : WindowsMessage(static_cast<uint32_t>(result));
  return false;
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

// Starts Explorer with what follows its name on the command line.
static bool Explorer(const std::wstring& what, std::string* error) {
  wchar_t windows[MAX_PATH] = {};
  if (!GetWindowsDirectoryW(windows, MAX_PATH)) {
    *error = WindowsMessage(GetLastError());
    return false;
  }
  const std::wstring program = std::wstring(windows) + L"\\explorer.exe";
  std::wstring line = L"\"" + program + L"\" " + what;
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
    *error = WindowsMessage(GetLastError());
    return false;
  }
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return true;
}

bool ShowFolder(const std::string& folder, std::string* error) { return Explorer(L"\"" + WideText(folder) + L"\"", error); }
bool ShowFile(const std::string& path, std::string* error) { return Explorer(L"/select,\"" + WideText(path) + L"\"", error); }

int64_t ProcessStarted(uint32_t pid) {
  const HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!process) return 0;
  FILETIME made{}, ended{}, kernel{}, user{};
  const bool runs = WaitForSingleObject(process, 0) == WAIT_TIMEOUT && GetProcessTimes(process, &made, &ended, &kernel, &user);
  CloseHandle(process);
  return runs ? UnixSeconds((static_cast<uint64_t>(made.dwHighDateTime) << 32) | made.dwLowDateTime) : 0;
}

}  // namespace gta6d::ui
