#include "core/screen_video.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "core/guarded_work.h"

namespace gta6d {
namespace {

namespace fs = std::filesystem;

constexpr char kDamaged[] = "This video file is incomplete or damaged";
constexpr size_t kHeader = 44;                 // up to and with the number of sound tracks
constexpr uint32_t kMostFrames = 1000000;
constexpr uint32_t kLargestSide = 8192;
constexpr uint32_t kMostTracks = 256;
constexpr size_t kLookedForWithin = 64;        // bytes behind its known place

uint32_t Number(const uint8_t* at) {
  return static_cast<uint32_t>(at[0]) | static_cast<uint32_t>(at[1]) << 8 | static_cast<uint32_t>(at[2]) << 16 |
         static_cast<uint32_t>(at[3]) << 24;
}

bool IsVideoName(const fs::path& name) {
  const std::wstring end = name.extension().wstring();
  return end.size() == 4 && end[0] == L'.' && (end[1] == L'b' || end[1] == L'B') && (end[2] == L'k' || end[2] == L'K') && end[3] == L'2';
}

}  // namespace

bool WholeScreenVideo(const uint8_t* bytes, size_t size, ScreenVideoFile* file, std::string* why) {
  *file = {};
  const auto fail = [&](const char* reason) {
    *why = reason;
    return false;
  };
  if (size < 4 || bytes[0] != 'K' || bytes[1] != 'B' || bytes[2] != '2') return fail("This is not a Bink 2 video");
  file->revision = static_cast<char>(bytes[3]);
  if (file->revision < 'a' || file->revision > 'z') return fail("This is not a Bink 2 video");
  if (size < kHeader) return fail(kDamaged);
  // The size its header has does not count the first 8 bytes.
  const uint64_t whole = static_cast<uint64_t>(Number(bytes + 4)) + 8;
  const uint32_t frames = Number(bytes + 8), largest = Number(bytes + 12);
  const uint32_t width = Number(bytes + 20), height = Number(bytes + 24);
  const uint32_t tracks = Number(bytes + 40);
  if (whole > size || whole < kHeader) return fail(kDamaged);
  if (frames == 0 || frames > kMostFrames || largest == 0 || largest > whole) return fail(kDamaged);
  if (width == 0 || width > kLargestSide || height == 0 || height > kLargestSide) return fail(kDamaged);
  if (Number(bytes + 28) == 0 || Number(bytes + 32) == 0 || tracks > kMostTracks) return fail(kDamaged);
  file->frames = frames;
  file->width = width;
  file->height = height;

  // Where each frame begins, its lowest bit apart, and at last where the file ends. The first frame follows the table.
  const uint64_t table_size = (static_cast<uint64_t>(frames) + 1) * 4;
  uint64_t table = kHeader + static_cast<uint64_t>(tracks) * 12;
  if (file->revision >= 'i') table += 4;
  if (table + table_size > whole) return fail(kDamaged);
  const auto entry = [&](uint64_t i) { return static_cast<uint64_t>(Number(bytes + table + i * 4) & ~1u); };
  const bool known = file->revision <= 'k';
  const uint64_t last_place = known ? table : table + kLookedForWithin;
  while (entry(0) != table + table_size) {
    table += 4;
    if (table > last_place || table + table_size > whole) return known ? fail(kDamaged) : true;
  }
  for (uint64_t i = 0; i < frames; ++i) {
    const uint64_t from = entry(i), to = entry(i + 1);
    if (to <= from || to > whole || to - from > largest) return fail(kDamaged);
  }
  file->table = true;
  return true;
}

ScreenVideoBytes ReadScreenVideo(const std::vector<std::string>& homes, const std::string& name, uint64_t room,
                                 ScreenVideoFile* file, std::string* why) {
  *file = {};
  const auto fail = [&](const char* reason) {
    *why = reason;
    return ScreenVideoBytes();
  };
  std::error_code code;
  fs::path path;
  for (const std::string& home : homes) {
    if (home.empty()) continue;
    const fs::path here = fs::u8path(home) / kScreensFolder / fs::u8path(name);
    if (!fs::is_regular_file(here, code)) continue;
    path = here;
    break;
  }
  if (path.empty()) return fail("The file is not in the Screens folder");
  const uintmax_t size = fs::file_size(path, code);
  if (code) return fail("This video file could not be read");
  if (size > kMostScreenVideoBytes) return fail("This video file is larger than 128 MB");
  if (size + kScreenVideoPadding > room) return fail("There is not enough memory for this video");
  std::ifstream in(path, std::ios::binary);
  if (!in) return fail("This video file could not be read");
  auto bytes = std::make_shared<std::vector<uint8_t>>(static_cast<size_t>(size) + kScreenVideoPadding);
  if (!in.read(reinterpret_cast<char*>(bytes->data()), static_cast<std::streamsize>(size))) return fail("This video file could not be read");
  if (!WholeScreenVideo(bytes->data(), static_cast<size_t>(size), file, why)) return nullptr;
  return bytes;
}

std::vector<std::string> ScreenVideosIn(const std::string& home) {
  std::vector<std::string> out;
  if (home.empty()) return out;
  RunWork([&] {
    std::error_code code;
    for (fs::directory_iterator at(fs::u8path(home) / kScreensFolder, code), end; !code && at != end; at.increment(code)) {
      std::error_code ignored;
      if (!IsVideoName(at->path()) || !at->is_regular_file(ignored)) continue;
      RunWork([&] { out.push_back(at->path().filename().u8string()); });
    }
    std::sort(out.begin(), out.end());
  });
  return out;
}

}  // namespace gta6d
