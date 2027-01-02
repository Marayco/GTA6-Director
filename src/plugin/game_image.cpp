#include "plugin/game_image.h"

#include <windows.h>
#include <psapi.h>

#include <atomic>
#include <cstring>
#include "plugin/vise_entry.h"

namespace gta6d::game_image {
namespace {

Image g_image;
std::atomic<HostLayout> g_layout{HostLayout::Default};

// The layers' names for the images they map (Kerosene research/larp/NOTES.md; ViceHook core.cpp).
const wchar_t* const kImagePrefixes[] = {L"victory-image-", L"darner-image-", L"larp-image-", L"tequila-image-"};
constexpr char kGamePdb[] = "game_scarlett_master.pdb";
constexpr uint32_t kSmallestGame = 64u << 20;   // under 64 MB: only the title's own DLLs so far

struct Headers {
  uint32_t size = 0;
  uint32_t build_size = 0;
  uint32_t timestamp = 0;
  uint32_t text_rva = 0;
  uint32_t text_size = 0;
  uint32_t nvi_rva = 0;
  uint32_t nvi_size = 0;
  bool names_pdb = false;
};

// Reads a mapped module's headers. In a function of its own: a module unmapped under it is a
// fault, not a crash.
bool ReadHeaders(const uint8_t* base, Headers* out) {
  __try {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return false;
    out->size = nt->OptionalHeader.SizeOfImage;
    out->build_size = out->size;
    out->timestamp = nt->FileHeader.TimeDateStamp;
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    bool found_hustler = false;
    bool has_nvi = false;
    uint32_t min_nv_va = 0;
    uint32_t max_orig_end = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
      if (!out->text_rva && std::memcmp(section[i].Name, ".text", 6) == 0) {   // the first one: a wrapper may add its own
        out->text_rva = section[i].VirtualAddress;
        out->text_size = section[i].Misc.VirtualSize;
      }
      if (std::memcmp(section[i].Name, ".pcdata\0", 8) == 0) {
        // Native-mode wrapper (HUSTLER2): `.pcdata` starts with "HUSTLER2", 32-byte hash,
        // u64 image_base, and u32 original SizeOfImage at +48.
        const DWORD rva = section[i].VirtualAddress;
        if (rva != 0 && rva < out->size && out->size - rva >= 52 && section[i].Misc.VirtualSize >= 52 &&
            std::memcmp(base + rva, "HUSTLER2", 8) == 0) {
          uint32_t original_size = 0;
          std::memcpy(&original_size, base + rva + 48, sizeof(original_size));
          if (original_size != 0 && original_size <= out->size) {
            out->build_size = original_size;
            found_hustler = true;
          }
        }
        continue;
      }
      const bool is_nvi = std::memcmp(section[i].Name, ".nvi\0\0\0\0", 8) == 0;
      const bool is_nv_tail = std::memcmp(section[i].Name, ".nv", 3) == 0;
      if (is_nv_tail) {
        if (is_nvi && (section[i].Characteristics & 0xE0000000u) == 0x60000000u) {
          has_nvi = true;
          out->nvi_rva = section[i].VirtualAddress;
          out->nvi_size = section[i].Misc.VirtualSize;
        }
        const DWORD va = section[i].VirtualAddress;
        if (va != 0 && (min_nv_va == 0 || va < min_nv_va)) min_nv_va = va;
      } else {
        const uint32_t span = section[i].Misc.VirtualSize > section[i].SizeOfRawData
                                  ? section[i].Misc.VirtualSize
                                  : section[i].SizeOfRawData;
        if (section[i].VirtualAddress <= UINT32_MAX - span) {
          const uint32_t end = section[i].VirtualAddress + span;
          if (end > max_orig_end) max_orig_end = end;
        }
      }
    }
    if (!found_hustler && has_nvi && min_nv_va != 0 && min_nv_va < out->size && max_orig_end <= min_nv_va) {
      out->build_size = min_nv_va;
    }
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    if (dir.VirtualAddress && uint64_t(dir.VirtualAddress) + dir.Size <= out->size) {
      const auto* entry = reinterpret_cast<const IMAGE_DEBUG_DIRECTORY*>(base + dir.VirtualAddress);
      for (DWORD i = 0; i < dir.Size / sizeof(IMAGE_DEBUG_DIRECTORY); ++i, ++entry) {
        // An RSDS record: "RSDS", a GUID, an age, then the PDB's path.
        const DWORD rva = entry->AddressOfRawData, n = entry->SizeOfData;
        if (entry->Type != IMAGE_DEBUG_TYPE_CODEVIEW || !rva || n <= 24 || uint64_t(rva) + n > out->size) continue;
        if (std::memcmp(base + rva, "RSDS", 4) != 0) continue;
        const char* path = reinterpret_cast<const char*>(base + rva + 24);
        const size_t length = strnlen(path, n - 24);
        const size_t want = sizeof(kGamePdb) - 1;
        if (length >= want && _stricmp(path + length - want, kGamePdb) == 0) out->names_pdb = true;
      }
    }
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

std::string Narrow(const wchar_t* wide) {
  char out[MAX_PATH * 3] = {};
  WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, sizeof(out) - 1, nullptr, nullptr);
  return out;
}

}  // namespace

HostLayout Layout() { return g_layout.load(std::memory_order_acquire); }

bool Find(Image* out) {
  const auto target = vise_entry::TargetImage();
  HMODULE modules[2048];
  DWORD needed = 0;
  if (target.base) {
    modules[0] = reinterpret_cast<HMODULE>(target.base);
    needed = sizeof(HMODULE);
  } else if (!EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &needed)) return false;
  const DWORD count = needed / sizeof(HMODULE) < 2048 ? needed / sizeof(HMODULE) : 2048;
  Image best;
  for (DWORD i = 0; i < count; ++i) {
    wchar_t name[MAX_PATH] = {};
    if (!GetModuleBaseNameW(GetCurrentProcess(), modules[i], name, MAX_PATH)) {
      if (!target.base) continue;
      wcscpy_s(name, L"VISE target");
    }
    Headers headers;
    const auto* base = reinterpret_cast<const uint8_t*>(modules[i]);
    if (!ReadHeaders(base, &headers)) continue;
    // VISE identifies the mapping. The PE and the existing MatchBuild gate still decide compatibility.
    if (target.base && (target.timestamp != headers.timestamp ||
        (target.size != headers.size && target.size != headers.build_size))) return false;
    if (headers.text_rva >= headers.size || !headers.text_size || headers.text_size > headers.size - headers.text_rva) continue;
    bool known = target.base || headers.names_pdb;
    for (const wchar_t* prefix : kImagePrefixes) known = known || _wcsnicmp(name, prefix, wcslen(prefix)) == 0;
    if (!known || headers.size <= best.size || !headers.text_rva) continue;
    best.base = reinterpret_cast<uintptr_t>(base);
    best.size = headers.size;
    best.build_size = headers.build_size;
    best.timestamp = headers.timestamp;
    best.text_begin = best.base + headers.text_rva;
    best.text_end = best.text_begin + headers.text_size;
    best.nvi_begin = headers.nvi_rva ? best.base + headers.nvi_rva : 0;
    best.nvi_end = headers.nvi_rva ? best.nvi_begin + headers.nvi_size : 0;
    best.name = Narrow(name);
  }
  if (best.size < kSmallestGame) return false;
  wchar_t exe[MAX_PATH]{};
  GetModuleBaseNameW(GetCurrentProcess(), nullptr, exe, MAX_PATH);
  g_layout.store(LayoutFor(Narrow(exe), reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)), best.base),
                 std::memory_order_release);
  g_image = best;
  if (out) *out = best;
  return true;
}

const Image& Get() { return g_image; }

bool Contains(uintptr_t address) { return g_image.base && address >= g_image.base && address < g_image.base + g_image.size; }

void** NativeDetourSlot(uintptr_t address, const uint8_t* after_jump, size_t after_size) {
  if (!g_image.nvi_begin || g_image.nvi_end <= g_image.nvi_begin + 6 || !Contains(address)) return nullptr;
  __try {
    const auto* code = reinterpret_cast<const uint8_t*>(address);
    if (code[0] != 0xE9) return nullptr;
    if (after_size > 0 && std::memcmp(code + 5, after_jump, after_size) != 0) return nullptr;
    int32_t rel = 0;
    std::memcpy(&rel, code + 1, sizeof(rel));
    const uintptr_t thunk = address + 5 + static_cast<intptr_t>(rel);
    if (thunk < g_image.nvi_begin || thunk + 6 > g_image.nvi_end) return nullptr;
    const auto* jmp = reinterpret_cast<const uint8_t*>(thunk);
    if (jmp[0] != 0xFF || jmp[1] != 0x25) return nullptr;
    int32_t disp = 0;
    std::memcpy(&disp, jmp + 2, sizeof(disp));
    const uintptr_t slot_addr = thunk + 6 + static_cast<intptr_t>(disp);
    if (!Contains(slot_addr) || !Contains(slot_addr + sizeof(void*) - 1)) return nullptr;
    auto** slot = reinterpret_cast<void**>(slot_addr);
    return *slot ? slot : nullptr;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return nullptr;
  }
}

}  // namespace gta6d::game_image
