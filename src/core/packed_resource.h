#pragma once

// Loads an embedded RT_RCDATA text resource, transparently decompressing build-packed "G6RZ"
// XPRESS_HUFF payloads via ntdll.dll (zero static DLL imports) or returning raw bytes as-is.

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <string>

namespace gta6d {

inline bool DecompressXpressHuff(const uint8_t* src, size_t src_size, uint8_t* dst, size_t dst_size) {
  using FnWorkSpace = LONG(NTAPI*)(USHORT, PULONG, PULONG);
  using FnDecompressEx = LONG(NTAPI*)(USHORT, PUCHAR, ULONG, PUCHAR, ULONG, PULONG, PVOID);
  using FnDecompress = LONG(NTAPI*)(USHORT, PUCHAR, ULONG, PUCHAR, ULONG, PULONG);

  constexpr USHORT kXpressHuff = 4;
  static const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
  if (!ntdll) return false;
  static const auto pWork = reinterpret_cast<FnWorkSpace>(GetProcAddress(ntdll, "RtlGetCompressionWorkSpaceSize"));
  static const auto pDecompEx = reinterpret_cast<FnDecompressEx>(GetProcAddress(ntdll, "RtlDecompressBufferEx"));
  static const auto pDecomp = reinterpret_cast<FnDecompress>(GetProcAddress(ntdll, "RtlDecompressBuffer"));

  ULONG out_size = 0;
  if (pWork && pDecompEx) {
    ULONG comp_ws = 0, frag_ws = 0;
    if (pWork(kXpressHuff, &comp_ws, &frag_ws) == 0) {
      std::string ws(frag_ws, '\0');
      const LONG st = pDecompEx(kXpressHuff, dst, static_cast<ULONG>(dst_size), const_cast<uint8_t*>(src),
                                static_cast<ULONG>(src_size), &out_size, ws.empty() ? nullptr : ws.data());
      if (st == 0 && out_size == dst_size) return true;
    }
  }
  if (pDecomp) {
    const LONG st = pDecomp(kXpressHuff, dst, static_cast<ULONG>(dst_size), const_cast<uint8_t*>(src),
                            static_cast<ULONG>(src_size), &out_size);
    if (st == 0 && out_size == dst_size) return true;
  }
  return false;
}

inline std::string LoadTextResource(HMODULE module, const wchar_t* name) {
  const HRSRC found = FindResourceW(module, name, MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(module, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  const DWORD size = bytes ? SizeofResource(module, found) : 0;
  if (!bytes || size == 0) return {};

  const auto* data = static_cast<const uint8_t*>(bytes);
  if (size >= 8 && data[0] == 'G' && data[1] == '6' && data[2] == 'R' && data[3] == 'Z') {
    uint32_t raw_size = 0;
    std::memcpy(&raw_size, data + 4, 4);
    if (raw_size == 0) return {};
    std::string out(raw_size, '\0');
    if (DecompressXpressHuff(data + 8, size - 8, reinterpret_cast<uint8_t*>(out.data()), raw_size)) {
      return out;
    }
    return {};
  }
  return std::string(static_cast<const char*>(bytes), size);
}

}  // namespace gta6d
