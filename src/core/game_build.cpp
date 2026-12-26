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
