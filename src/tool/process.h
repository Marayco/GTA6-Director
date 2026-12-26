#pragma once

// Process-side helpers for gta6d: finding the target, loading the plugin into it, and
// locating its window.

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace gta6d::tool {

std::string Narrow(const std::wstring& wide);
std::wstring Widen(const std::string& text);

struct ModuleEntry {
  std::wstring name;
  std::wstring path;
  uintptr_t base{0};
  uint32_t size{0};
};

struct WindowInfo {
  HWND hwnd{nullptr};
  std::wstring title;
  RECT client{};  // client area in screen coordinates
};

struct ProcessEntry {
  DWORD pid{0};
  std::wstring name;
};

std::vector<ProcessEntry> RunningProcesses();

// Processes whose parent is `parent`, as of now.
std::vector<ProcessEntry> ChildProcesses(DWORD parent);
// One Windows does not let us open is running too.
bool ProcessRunning(DWORD pid);
std::wstring ProcessImagePath(DWORD pid);

bool ListModules(DWORD pid, std::vector<ModuleEntry>* out);
// False when Windows refuses to list them: the process runs as administrator and this one does not.
bool ModulesReadable(DWORD pid);

// The plugin's modules, recognised by their file name prefix "gta6director": a copy that could not be taken out cleanly
// stays for the life of the process, and the next one is loaded beside it.
std::vector<ModuleEntry> FindPlugins(DWORD pid);

// Loads `dll_path` into the process with a remote LoadLibraryW call.
bool InjectLibrary(DWORD pid, const std::wstring& dll_path, std::string* error);

// The largest visible, unowned top-level window of the process.
bool FindMainWindow(DWORD pid, WindowInfo* out);

}  // namespace gta6d::tool
