#include "core/reshade_module.h"

#include <windows.h>

#include <psapi.h>
#include <unknwn.h>

#include <cstring>
#include <iterator>

#include "core/guarded_call.h"

namespace gta6d {
namespace {

// What ReShade's objects answer with the real one to.
constexpr GUID kUnwrapped = {0x7f2c9a11, 0x3b4e, 0x4d6a, {0x81, 0x2f, 0x5e, 0x9c, 0xd3, 0x7a, 0x1b, 0x42}};
constexpr size_t kWords = 8;            // of an object, looked through for the real one
constexpr size_t kLongestVersion = 32;

bool Read(uintptr_t at, void* to, size_t size) {
  SIZE_T got = 0;
  return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), to, size, &got) && got == size;
}

HMODULE LibraryOf(uintptr_t address) {
  HMODULE library = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(address), &library)) {
    return nullptr;
  }
  return library;
}

std::string VersionAt(const void* variable) {
  uintptr_t text = 0;
  std::string version;
  if (!Read(reinterpret_cast<uintptr_t>(variable), &text, sizeof(text)) || !text) return version;
  char c = 0;
  while (version.size() < kLongestVersion && Read(text + version.size(), &c, 1) && c >= 0x20 && c < 0x7F) version.push_back(c);
  return version;
}

std::string FileOf(HMODULE library) {
  char path[MAX_PATH * 2] = "";
  const DWORD n = GetModuleFileNameA(library, path, static_cast<DWORD>(std::size(path)));
  if (n == 0 || n >= std::size(path)) return {};
  const char* const slash = std::strrchr(path, '\\');
  return slash ? slash + 1 : path;
}

IUnknown* As(IUnknown* object, const GUID& kind) {
  void* as = nullptr;
  return object && SUCCEEDED(object->QueryInterface(kind, &as)) ? static_cast<IUnknown*>(as) : nullptr;
}

}  // namespace

ReShadeModule FindReShade(const char* exported) {
  ReShadeModule found;
  HMODULE modules[2048];
  DWORD bytes = 0;
  if (!EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &bytes)) return found;
  const size_t count = bytes / sizeof(HMODULE) < std::size(modules) ? bytes / sizeof(HMODULE) : std::size(modules);
  for (size_t i = 0; i < count; ++i) {
    const FARPROC variable = GetProcAddress(modules[i], exported);
    // A library may hand an export on to another one.
    if (!variable || LibraryOf(reinterpret_cast<uintptr_t>(variable)) != modules[i]) continue;
    found.base = reinterpret_cast<uintptr_t>(modules[i]);
    found.file = FileOf(modules[i]);
    found.version = VersionAt(reinterpret_cast<const void*>(variable));
    break;
  }
  return found;
}

bool InsideModule(uintptr_t base, uintptr_t address) {
  return base && address && reinterpret_cast<uintptr_t>(LibraryOf(address)) == base;
}

IUnknown* BehindReShade(uintptr_t base, IUnknown* object, const GUID& kind) {
  uintptr_t table = 0;
  const uintptr_t at = reinterpret_cast<uintptr_t>(object);
  if (!object || !Read(at, &table, sizeof(table)) || !InsideModule(base, table)) return nullptr;
  IUnknown* real = nullptr;
  if (IUnknown* const given = As(object, kUnwrapped)) {
    if (given != object) real = As(given, kind);
    given->Release();
    if (real) return real;
  }
  for (size_t i = 1; i <= kWords; ++i) {
    uintptr_t one = 0, its_table = 0, its_first = 0;
    if (!Read(at + i * sizeof(uintptr_t), &one, sizeof(one))) break;
    if (one < 0x10000 || (one & 7) != 0 || !Read(one, &its_table, sizeof(its_table)) || (its_table & 7) != 0 ||
        !Read(its_table, &its_first, sizeof(its_first))) {
      continue;
    }
    // An object of a library's: its table and its first call are in one, and not in ReShade.
    if (!LibraryOf(its_table) || InsideModule(base, its_table) || !LibraryOf(its_first)) continue;
    const uint32_t fault = Guarded([&] { real = As(reinterpret_cast<IUnknown*>(one), kind); });
    if (!fault && real) return real;
    real = nullptr;
  }
  return nullptr;
}

}  // namespace gta6d
