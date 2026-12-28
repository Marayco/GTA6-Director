// A person's own video for a prop's screen, looked at before the game gets it (core/screen_video.h).

#include "core/screen_video.h"

#include <windows.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

namespace fs = std::filesystem;

void Set(std::vector<uint8_t>* bytes, size_t at, uint32_t number) {
  for (int i = 0; i < 4; ++i) (*bytes)[at + static_cast<size_t>(i)] = static_cast<uint8_t>(number >> (8 * i));
}

// A file laid out as the encoder writes it, each frame 10 bytes longer than the one before. `later` bytes more stand before
// its table than in the revisions known.
std::vector<uint8_t> Video(char revision, uint32_t frames, uint32_t tracks, size_t later = 0) {
  const size_t table = 44 + (revision >= 'i' ? 4 : 0) + tracks * 12 + later;
  size_t at = table + (frames + 1) * 4;
  std::vector<uint8_t> bytes(at);
  std::memcpy(bytes.data(), "KB2", 3);
  bytes[3] = static_cast<uint8_t>(revision);
  uint32_t length = 0;
  for (uint32_t i = 0; i < frames; ++i) {
    Set(&bytes, table + i * 4, static_cast<uint32_t>(at) | (i == 0 ? 1u : 0u));
    length = 100 + i * 10;
    at += length;
  }
  Set(&bytes, table + frames * 4, static_cast<uint32_t>(at));
  bytes.resize(at, 0x5A);
  Set(&bytes, 4, static_cast<uint32_t>(at - 8));
  Set(&bytes, 8, frames);
  Set(&bytes, 12, length);
  Set(&bytes, 16, frames);
  Set(&bytes, 20, 1280);
  Set(&bytes, 24, 720);
  Set(&bytes, 28, 30);
  Set(&bytes, 32, 1);
  Set(&bytes, 40, tracks);
  return bytes;
}

bool Whole(const std::vector<uint8_t>& bytes, ScreenVideoFile* file = nullptr, std::string* why = nullptr) {
  ScreenVideoFile ignored;
  std::string reason;
  const bool whole = WholeScreenVideo(bytes.data(), bytes.size(), file ? file : &ignored, why ? why : &reason);
  CHECK(whole || !(why ? *why : reason).empty());
  return whole;
}

void TestWholeFiles() {
  ScreenVideoFile file;
  for (const char revision : {'a', 'f', 'g', 'i', 'k'}) {
    for (const uint32_t tracks : {0u, 1u, 6u}) {
      CHECK(Whole(Video(revision, 5, tracks), &file) && file.table && file.revision == revision);
    }
  }
  CHECK(file.frames == 5 && file.width == 1280 && file.height == 720);
  CHECK(Whole(Video('g', 1, 0)));
  // Bytes after the file's own end do no harm.
  std::vector<uint8_t> more = Video('g', 5, 1);
  more.resize(more.size() + 500);
  CHECK(Whole(more));
}

void TestEveryCut() {
  const std::vector<uint8_t> whole = Video('i', 4, 1);
  for (size_t size = 0; size < whole.size(); ++size) {
    CHECK(!Whole(std::vector<uint8_t>(whole.begin(), whole.begin() + static_cast<ptrdiff_t>(size))));
  }
}

void TestWhatIsNoVideo() {
  std::string why;
  std::vector<uint8_t> bytes(4096, 0);
  CHECK(!Whole(bytes, nullptr, &why) && why == "This is not a Bink 2 video");
  std::memcpy(bytes.data(), "BIKi", 4);
  CHECK(!Whole(bytes, nullptr, &why) && why == "This is not a Bink 2 video");
  std::memcpy(bytes.data(), "KB2g", 4);   // and then zeros
  CHECK(!Whole(bytes, nullptr, &why) && why == "This video file is incomplete or damaged");
}

void TestDamagedHeaders() {
  const std::vector<uint8_t> good = Video('g', 5, 1);
  const auto with = [&](size_t at, uint32_t number) {
    std::vector<uint8_t> bytes = good;
    Set(&bytes, at, number);
    return Whole(bytes);
  };
  CHECK(with(20, 1920));
  for (const size_t at : {4u, 8u, 12u, 20u, 24u, 28u, 32u}) CHECK(!with(at, 0));
  for (const size_t at : {4u, 8u, 12u, 20u, 24u, 40u}) CHECK(!with(at, 0xFFFFFFFFu));
  CHECK(!with(8, 6) && !with(8, 4) && !with(40, 2));   // the table is then somewhere else
  CHECK(!with(12, 120));                               // a frame larger than the largest
}

void TestDamagedTables() {
  const std::vector<uint8_t> good = Video('g', 5, 1);
  const size_t table = 44 + 12;
  for (size_t i = 0; i < 6; ++i) {
    for (const uint32_t number : {0u, 0xFFFFFFF0u, static_cast<uint32_t>(good.size() + 2)}) {
      std::vector<uint8_t> bytes = good;
      Set(&bytes, table + i * 4, number);
      CHECK(!Whole(bytes));
    }
  }
}

void TestLaterRevisions() {
  ScreenVideoFile file;
  CHECK(Whole(Video('n', 5, 1), &file) && file.table);
  CHECK(Whole(Video('n', 5, 1, 8), &file) && file.table);
  CHECK(Whole(Video('n', 5, 1, 400), &file) && !file.table);   // by its header alone
  CHECK(!Whole(Video('k', 5, 1, 8)));
  // Found, it has to be sound there too.
  std::vector<uint8_t> bytes = Video('n', 5, 1, 8);
  Set(&bytes, 44 + 4 + 12 + 8 + 8, 0xFFFFFFF0u);
  CHECK(!Whole(bytes));
}

void TestReadingFiles() {
  const fs::path root = fs::temp_directory_path() / ("gta6d-screen-video-tests-" + std::to_string(GetCurrentProcessId()));
  std::error_code code;
  const fs::path screens = root / "home" / "Screens";
  fs::create_directories(screens / "folder.bk2", code);
  const auto write = [&](const fs::path& name, const std::vector<uint8_t>& bytes) {
    std::ofstream(screens / name, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  };
  const std::vector<uint8_t> good = Video('g', 5, 1);
  write("b loop.bk2", good);
  write("A.BK2", std::vector<uint8_t>(good.begin(), good.begin() + 200));
  write("notes.txt", good);
  write(L"broken\xD800.bk2", good);   // no such character: it cannot be told as text
  const std::string home = (root / "home").u8string(), none = (root / "none").u8string();
  const std::vector<std::string> names = ScreenVideosIn(home);
  CHECK(names.size() == 2 && names[0] == "A.BK2" && names[1] == "b loop.bk2");
  CHECK(ScreenVideosIn("").empty() && ScreenVideosIn(none).empty() && ScreenVideosIn("\xFF\xFE").empty());

  ScreenVideoFile file;
  std::string why;
  const std::vector<std::string> homes = {"", none, home};
  const ScreenVideoBytes read = ReadScreenVideo(homes, "b loop.bk2", kMostScreenVideosBytes, &file, &why);
  CHECK(read && file.table && read->size() == good.size() + kScreenVideoPadding);
  CHECK(read && std::memcmp(read->data(), good.data(), good.size()) == 0);
  bool zeros = read != nullptr;
  for (size_t i = good.size(); read && i < read->size(); ++i) zeros = zeros && (*read)[i] == 0;
  CHECK(zeros);
  CHECK(!ReadScreenVideo(homes, "A.BK2", kMostScreenVideosBytes, &file, &why) && why == "This video file is incomplete or damaged");
  CHECK(!ReadScreenVideo(homes, "other.bk2", kMostScreenVideosBytes, &file, &why) && why == "The file is not in the Screens folder");
  CHECK(!ReadScreenVideo(homes, "folder.bk2", kMostScreenVideosBytes, &file, &why));
  CHECK(!ReadScreenVideo(homes, "b loop.bk2", good.size(), &file, &why) && why == "There is not enough memory for this video");
  // One over the limit is not read at all: only its size on disk is large.
  write("large.bk2", {});
  fs::resize_file(screens / "large.bk2", kMostScreenVideoBytes + 1, code);
  if (!code) CHECK(!ReadScreenVideo(homes, "large.bk2", ~0ull, &file, &why) && why == "This video file is larger than 128 MB");
  fs::remove_all(root, code);
}

}  // namespace

int main() {
  TestWholeFiles();
  TestEveryCut();
  TestWhatIsNoVideo();
  TestDamagedHeaders();
  TestDamagedTables();
  TestLaterRevisions();
  TestReadingFiles();
  return test::Finish("screen_video_tests");
}
