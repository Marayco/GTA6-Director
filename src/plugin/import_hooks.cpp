#include "plugin/import_hooks.h"

#include <windows.h>
#include <psapi.h>

#include <cwchar>
#include <iterator>

#include "plugin/game_image.h"

namespace gta6d::import_hooks {
namespace {

size_t DirectoryLength(const wchar_t* path) {
  const wchar_t* last = nullptr;
  for (const wchar_t* p = path; *p != L'\0'; ++p) {
    if (*p == L'\\' || *p == L'/') last = p;
  }
  return last ? static_cast<size_t>(last - path + 1) : 0;
}

bool SameDirectory(const wchar_t* a, size_t a_dir_len, const wchar_t* b) {
  const size_t b_dir_len = DirectoryLength(b);
  return a_dir_len > 0 && b_dir_len == a_dir_len && _wcsnicmp(a, b, a_dir_len) == 0;
}

bool StartsWithNoCase(const wchar_t* text, const wchar_t* prefix) {
  const size_t n = std::wcslen(prefix);
  return _wcsnicmp(text, prefix, n) == 0;
}

// Skip bundled third-party libraries (notably SDL3.dll, which imports USER32 input functions
// that the runtime does not actually call) so hooks land on the real host runtime DLL.
bool IsThirdPartyLibrary(const wchar_t* file_name) {
  static constexpr const wchar_t* kSkipPrefixes[] = {
      L"sdl3", L"sdl2", L"dstorage", L"vcruntime", L"msvcp", L"ucrtbase", L"api-ms-",
      L"ext-ms-", L"bink2", L"libhttpclient", L"sl.", L"nvngx", L"d3d12", L"dxil",
      L"dxcompiler", L"amd_fidelityfx", L"libxess",
  };
  for (const wchar_t* prefix : kSkipPrefixes) {
    if (StartsWithNoCase(file_name, prefix)) return true;
  }
  return false;
}

// Collects loaded sibling DLLs living in `exe`'s own folder (such as tequila_native.dll beside
// native\tequila.exe, or larp_runtime.dll / larp_hal.dll beside larp.exe in Larp More Better v0.9+).
// Modules whose name starts with `exe`'s stem (e.g. `larp*`, `tequila*`) come first.
size_t CollectSiblingModules(HMODULE exe, HMODULE self, HMODULE* out, size_t cap) {
  if (!exe || !out || cap == 0) return 0;
  wchar_t exe_path[MAX_PATH * 2]{};
  const DWORD exe_n = GetModuleFileNameW(exe, exe_path, static_cast<DWORD>(std::size(exe_path)));
  if (exe_n == 0 || exe_n >= std::size(exe_path)) return 0;
  const size_t exe_dir_len = DirectoryLength(exe_path);
  if (exe_dir_len == 0) return 0;

  // Stem of the main executable (e.g. "larp" from "larp.exe", "tequila" from "tequila.exe").
  const wchar_t* exe_name = exe_path + exe_dir_len;
  const wchar_t* dot = std::wcsrchr(exe_name, L'.');
  const size_t stem_len = dot ? static_cast<size_t>(dot - exe_name) : std::wcslen(exe_name);

  HMODULE modules[2048]{};
  DWORD needed = 0;
  if (!EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &needed)) return 0;
  const DWORD total = needed / sizeof(HMODULE) < std::size(modules)
                          ? needed / sizeof(HMODULE)
                          : static_cast<DWORD>(std::size(modules));

  HMODULE preferred[64]{};
  size_t preferred_count = 0;
  HMODULE others[64]{};
  size_t other_count = 0;

  for (DWORD i = 0; i < total; ++i) {
    HMODULE mod = modules[i];
    if (!mod || mod == exe || mod == self) continue;
    wchar_t mod_path[MAX_PATH * 2]{};
    const DWORD mod_n = GetModuleFileNameW(mod, mod_path, static_cast<DWORD>(std::size(mod_path)));
    if (mod_n == 0 || mod_n >= std::size(mod_path)) continue;
    if (!SameDirectory(exe_path, exe_dir_len, mod_path)) continue;
    const wchar_t* mod_name = mod_path + exe_dir_len;
    if (IsThirdPartyLibrary(mod_name)) continue;

    if (stem_len > 0 && _wcsnicmp(mod_name, exe_name, stem_len) == 0) {
      if (preferred_count < std::size(preferred)) preferred[preferred_count++] = mod;
    } else {
      if (other_count < std::size(others)) others[other_count++] = mod;
    }
  }

  size_t count = 0;
  for (size_t i = 0; i < preferred_count && count < cap; ++i) out[count++] = preferred[i];
  for (size_t i = 0; i < other_count && count < cap; ++i) out[count++] = others[i];
  return count;
}

}  // namespace

kinhook::Status Install(kinhook::hooks::IatHook* hook, const kinhook::hooks::IatHookConfig& config) {
  std::lock_guard<std::mutex> lock(PageLock());
  // Native routes input through its runtime. Try only that sibling and the EXE,
  // never a mod or overlay which happens to import the same API.
  const auto layout = game_image::Layout();
  if (layout == HostLayout::TequilaNative &&
      (!config.module_base || config.module_base == reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)))) {
    if (HMODULE runtime = GetModuleHandleW(L"tequila_native.dll")) {
      wchar_t exe_path[2 * MAX_PATH]{}, path[2 * MAX_PATH]{};
      const DWORD n = GetModuleFileNameW(nullptr, exe_path, static_cast<DWORD>(std::size(exe_path)));
      const DWORD m = GetModuleFileNameW(runtime, path, static_cast<DWORD>(std::size(path)));
      if (n && n < std::size(exe_path) && m && m < std::size(path) &&
          SameDirectory(exe_path, DirectoryLength(exe_path), path)) {
        auto candidate = config;
        candidate.module_base = reinterpret_cast<uintptr_t>(runtime);
        const auto tried = hook->Install(candidate);
        if (tried || tried.code != kinhook::StatusCode::TargetNotFound) return tried;
      }
    }
  }
  if (layout != HostLayout::Default) return hook->Install(config);
  kinhook::Status status = hook->Install(config);
  if (status || status.code != kinhook::StatusCode::TargetNotFound) return status;

  const HMODULE exe = GetModuleHandleW(nullptr);
  if (!exe || (config.module_base != 0 && config.module_base != reinterpret_cast<uintptr_t>(exe))) return status;

  // Only where the program is the game itself. A program that maps the game (Vodka) has these calls in its own import table,
  // and one it lacks must not be looked for in whatever other mod lies in its folder.
  if (game_image::Get().base != reinterpret_cast<uintptr_t>(exe)) return status;

  HMODULE self = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&Install), &self);

  HMODULE siblings[64]{};
  const size_t count = CollectSiblingModules(exe, self, siblings, std::size(siblings));
  for (size_t i = 0; i < count; ++i) {
    kinhook::hooks::IatHookConfig candidate = config;
    candidate.module_base = reinterpret_cast<uintptr_t>(siblings[i]);
    kinhook::Status tried = hook->Install(candidate);
    if (tried) return tried;
  }
  return status;
}

}  // namespace gta6d::import_hooks
