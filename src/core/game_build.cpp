#include "core/game_build.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace gta6d {
namespace {

// The Xbox Series executable (game_scarlett_master.exe) of title update 1.0.2.1, as a
// compatibility layer maps it: the PE header's timestamp and SizeOfImage survive the mapping.
constexpr KnownBuild kSupported[] = {
    {"Xbox Series 1.0.2.1", {1794606036u, 0x0B06D000u}},
};

template <typename T>
bool ReadAt(const uint8_t* data, size_t size, size_t offset, T* out) {
  if (offset > size || size - offset < sizeof(T)) return false;
  std::memcpy(out, data + offset, sizeof(T));
  return true;
}

}  // namespace

const KnownBuild* MatchBuild(const ImageIdentity& identity) {
  for (const KnownBuild& build : kSupported) {
    if (build.identity.pe_timestamp == identity.pe_timestamp &&
        build.identity.size_of_image == identity.size_of_image) {
      return &build;
    }
  }
  return nullptr;
}

bool ReadImageIdentity(const uint8_t* header, size_t size, ImageIdentity* out) {
  if (!header || !out) return false;
  uint16_t mz = 0;
  uint32_t pe_offset = 0;
  if (!ReadAt(header, size, 0, &mz) || mz != 0x5A4D) return false;
  if (!ReadAt(header, size, 0x3C, &pe_offset)) return false;

  uint32_t signature = 0;
  if (!ReadAt(header, size, pe_offset, &signature) || signature != 0x00004550) return false;

  const size_t file_header = static_cast<size_t>(pe_offset) + 4;
  const size_t optional = file_header + 20;
  uint16_t magic = 0;
  ImageIdentity id;
  if (!ReadAt(header, size, file_header + 4, &id.pe_timestamp)) return false;
  if (!ReadAt(header, size, optional, &magic) || magic != 0x20B) return false;  // PE32+
  if (!ReadAt(header, size, optional + 56, &id.size_of_image)) return false;
  *out = id;
  return true;
}

bool ReadWrappedImageIdentity(const std::function<bool(uint64_t offset, void* out, size_t size)>& read,
                              bool mapped, ImageIdentity* out) {
  if (!out) return false;
  const auto number = [&](uint64_t offset, auto* value) { return read(offset, value, sizeof(*value)); };
  uint16_t mz = 0, sections = 0, optional_size = 0, magic = 0;
  uint32_t pe = 0, signature = 0, timestamp = 0, mapped_size = 0;
  if (!number(0, &mz) || mz != 0x5A4D || !number(0x3C, &pe) || !number(pe, &signature) || signature != 0x00004550) {
    return false;
  }
  const uint64_t optional = uint64_t(pe) + 24;
  if (!number(uint64_t(pe) + 6, &sections) || !number(uint64_t(pe) + 8, &timestamp) ||
      !number(uint64_t(pe) + 20, &optional_size) || !number(optional, &magic) || magic != 0x20B ||
      !number(optional + 56, &mapped_size)) {
    return false;
  }

  ImageIdentity id{timestamp, mapped_size};
  if (MatchBuild(id)) {
    *out = id;
    return true;
  }

  // Native-mode wrappers append their own sections after the unmodified title sections:
  // - HUSTLER2 (Tequila/Darner/LarpSandwich native): `.pcdata` begins with "HUSTLER2" (8 B),
  //   a 32-byte hash, u64 image_base, and u32 original SizeOfImage at +48.
  // - scarlett-gut / Native-VI (Larp More Better v0.9+): appends `.nvid`/`.nvi`/`.nvpd`/`.nvsr`
  //   starting at the original SizeOfImage, with executable `.nvi` always present.
  constexpr size_t kKeptBytes = 52;
  constexpr size_t kKeptSizeOffset = 48;
  bool found_hustler = false;
  bool has_nvi = false;
  uint32_t min_nv_va = 0;
  uint32_t max_orig_end = 0;
  for (uint32_t i = 0; i < std::min<uint32_t>(sections, 96); ++i) {
    const uint64_t section = optional + optional_size + uint64_t(i) * 40;
    uint8_t header[40]{};
    if (!read(section, header, sizeof(header))) break;
    uint32_t virtual_size = 0, virtual_address = 0, raw_size = 0, raw_offset = 0, characteristics = 0;
    std::memcpy(&virtual_size, header + 8, 4);
    std::memcpy(&virtual_address, header + 12, 4);
    std::memcpy(&raw_size, header + 16, 4);
    std::memcpy(&raw_offset, header + 20, 4);
    std::memcpy(&characteristics, header + 36, 4);

    if (std::memcmp(header, ".pcdata\0", 8) == 0) {
      const uint32_t avail = mapped ? virtual_size : raw_size;
      const uint32_t at = mapped ? virtual_address : raw_offset;
      if (at && avail >= kKeptBytes &&
          (!mapped || (virtual_address < mapped_size && mapped_size - virtual_address >= kKeptBytes))) {
        uint8_t kept[kKeptBytes]{};
        if (read(at, kept, sizeof(kept)) && std::memcmp(kept, "HUSTLER2", 8) == 0) {
          uint32_t original_size = 0;
          std::memcpy(&original_size, kept + kKeptSizeOffset, sizeof(original_size));
          if (original_size != 0 && original_size <= mapped_size) {
            id.size_of_image = original_size;
            found_hustler = true;
            break;
          }
        }
      }
      continue;
    }

    const bool is_nvi = std::memcmp(header, ".nvi\0\0\0\0", 8) == 0;
    const bool is_nv_tail = std::memcmp(header, ".nv", 3) == 0;
    if (is_nv_tail) {
      if (is_nvi && (characteristics & 0xE0000000u) == 0x60000000u) has_nvi = true;
      if (virtual_address != 0 && (min_nv_va == 0 || virtual_address < min_nv_va)) {
        min_nv_va = virtual_address;
      }
    } else {
      const uint32_t span = std::max(virtual_size, raw_size);
      if (virtual_address <= UINT32_MAX - span) {
        max_orig_end = std::max(max_orig_end, virtual_address + span);
      }
    }
  }
  if (!found_hustler && has_nvi && min_nv_va != 0 && min_nv_va < mapped_size && max_orig_end <= min_nv_va) {
    id.size_of_image = min_nv_va;
  }
  *out = id;
  return true;
}

bool NamesTheGame(const std::function<bool(uint64_t offset, void* out, size_t size)>& read) {
  const auto number = [&](uint64_t offset, auto* out) { return read(offset, out, sizeof(*out)); };
  uint16_t mz = 0, sections = 0, optional_size = 0, magic = 0;
  uint32_t pe = 0, signature = 0, directories = 0, debug = 0, debug_size = 0;
  if (!number(0, &mz) || mz != 0x5A4D || !number(0x3C, &pe) || !number(pe, &signature) || signature != 0x00004550) return false;
  const uint64_t optional = uint64_t(pe) + 24;
  if (!number(uint64_t(pe) + 6, &sections) || !number(uint64_t(pe) + 20, &optional_size) || !number(optional, &magic)) return false;
  if (magic != 0x20B || !number(optional + 108, &directories) || directories <= 6) return false;
  if (!number(optional + 112 + 6 * 8, &debug) || !number(optional + 112 + 6 * 8 + 4, &debug_size) || !debug) return false;

  // Where in the file the directory lies: its address is one of the mapped image.
  uint64_t at = 0;
  for (uint32_t i = 0; i < std::min<uint32_t>(sections, 96) && !at; ++i) {
    const uint64_t section = optional + optional_size + uint64_t(i) * 40;
    uint32_t address = 0, size = 0, offset = 0;
    if (!number(section + 12, &address) || !number(section + 16, &size) || !number(section + 20, &offset)) return false;
    if (debug >= address && debug - address < size) at = uint64_t(offset) + (debug - address);
  }
  if (!at) return false;

  constexpr char kGame[] = "game_scarlett_master.pdb";
  for (uint32_t i = 0; i < std::min<uint32_t>(debug_size / 28, 32); ++i) {
    uint32_t type = 0, size = 0, offset = 0;
    if (!number(at + i * 28 + 12, &type) || !number(at + i * 28 + 16, &size) || !number(at + i * 28 + 24, &offset)) return false;
    // A record of the kind that names a file: "RSDS", an id, an age, then the name.
    if (type != 2 || size <= 24 || size > 24 + 1024) continue;
    std::string record(size, '\0');
    if (!read(offset, record.data(), size) || record.compare(0, 4, "RSDS") != 0) continue;
    std::string name = record.c_str() + 24;
    for (char& c : name) {
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    const size_t want = sizeof(kGame) - 1;
    if (name.size() >= want && name.compare(name.size() - want, want, kGame) == 0) return true;
  }
  return false;
}

}  // namespace gta6d
