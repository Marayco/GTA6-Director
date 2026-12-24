#include "core/image_cell.h"

#include <windows.h>

#include <iterator>
#include <vector>

namespace gta6d {

namespace {

bool Read(HANDLE file, uint64_t at, void* to, DWORD size) {
  LARGE_INTEGER where{};
  where.QuadPart = static_cast<LONGLONG>(at);
  DWORD got = 0;
  return SetFilePointerEx(file, where, nullptr, FILE_BEGIN) && ReadFile(file, to, size, &got, nullptr) && got == size;
}

bool Look(HANDLE file, const uint8_t* base, uint32_t rva, uintptr_t* value) {
  IMAGE_DOS_HEADER dos{};
  IMAGE_NT_HEADERS64 nt{};
  if (!Read(file, 0, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0) return false;
  if (!Read(file, static_cast<uint64_t>(dos.e_lfanew), &nt, sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE ||
      nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
    return false;
  }
  const auto* loaded = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
  if (loaded->FileHeader.TimeDateStamp != nt.FileHeader.TimeDateStamp ||
      loaded->OptionalHeader.SizeOfImage != nt.OptionalHeader.SizeOfImage ||
      loaded->OptionalHeader.CheckSum != nt.OptionalHeader.CheckSum) {
    return false;
  }
  std::vector<IMAGE_SECTION_HEADER> sections(nt.FileHeader.NumberOfSections);
  const uint64_t table = static_cast<uint64_t>(dos.e_lfanew) + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + nt.FileHeader.SizeOfOptionalHeader;
  if (sections.empty() || !Read(file, table, sections.data(), static_cast<DWORD>(sections.size() * sizeof(sections[0])))) return false;
  uint64_t stored = 0;
  bool found = false;
  for (const IMAGE_SECTION_HEADER& section : sections) {
    if (rva < section.VirtualAddress || rva - section.VirtualAddress + sizeof(stored) > section.SizeOfRawData) continue;
    found = Read(file, static_cast<uint64_t>(section.PointerToRawData) + (rva - section.VirtualAddress), &stored, sizeof(stored));
    break;
  }
  // The file has it for the place the library would like to be loaded at.
  if (!found || stored < nt.OptionalHeader.ImageBase) return false;
  const uint64_t target = stored - nt.OptionalHeader.ImageBase;
  for (const IMAGE_SECTION_HEADER& section : sections) {
    if (!(section.Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
    if (target < section.VirtualAddress || target - section.VirtualAddress >= section.Misc.VirtualSize) continue;
    *value = reinterpret_cast<uintptr_t>(base) + static_cast<uintptr_t>(target);
    return true;
  }
  return false;
}

}  // namespace

bool CellAsInFile(const void* cell, uintptr_t* value) {
  HMODULE library = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          static_cast<LPCWSTR>(cell), &library)) {
    return false;
  }
  wchar_t path[MAX_PATH * 2]{};
  const DWORD n = GetModuleFileNameW(library, path, static_cast<DWORD>(std::size(path)));
  if (n == 0 || n >= std::size(path)) return false;
  const HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  const auto* base = reinterpret_cast<const uint8_t*>(library);
  const bool ok = Look(file, base, static_cast<uint32_t>(static_cast<const uint8_t*>(cell) - base), value);
  CloseHandle(file);
  return ok;
}

}  // namespace gta6d
