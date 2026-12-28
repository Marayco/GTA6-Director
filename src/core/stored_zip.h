#pragma once

// A zip whose files are in it as they are, not made smaller: written, and read with nothing in it trusted. Windows opens one
// like any other zip. Only what core/share_scenes.h needs of the format is here: no zip64, so no file and no zip of 4 GB.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

// Gives the next `count` bytes of something, all of them; false when it cannot, or is not to go on.
using ReadBytes = std::function<bool(void* to, size_t count)>;

inline constexpr uint64_t kMostZipBytes = 0xFFFFFFFEull;
inline constexpr size_t kMostZipFiles = 65534;

class ZipWriter {
 public:
  bool Open(const std::filesystem::path& path, std::string* error);
  // A file of `size` bytes under a name with / between its folders. When `read` cannot go on, `error` is as it was.
  bool Add(const std::string& name, uint64_t size, const ReadBytes& read, std::string* error);
  bool Add(const std::string& name, std::string_view bytes, std::string* error);
  // The list of what is in it comes last: without it, it is no zip.
  bool Close(std::string* error);

 private:
  struct One {
    std::string name;
    uint32_t at = 0, size = 0, crc = 0;
  };
  std::ofstream out_;
  uint64_t at_ = 0;
  std::vector<One> files_;
};

struct ZipFile {
  std::string name;
  uint64_t at = 0;       // where its bytes begin
  uint64_t size = 0;     // of them in the zip
  uint32_t crc = 0;
  bool packed = false;   // made smaller, or in another way not as this one writes it: it cannot be read here
};

class ZipReader {
 public:
  // False with the reason when it is none, or not whole. The files lie in it one after another with nothing between them and
  // none on another, so together they are never larger than the zip.
  bool Open(const std::filesystem::path& path, size_t most_files, std::string* error);
  const std::vector<ZipFile>& files() const { return files_; }

  // One of them from its beginning, then its bytes in order.
  bool Begin(const ZipFile& file);
  bool Read(void* to, size_t count);
  // Whether that was all of it, and what was once put in.
  bool End() const { return left_ == 0 && crc_ == wanted_; }

 private:
  std::ifstream in_;
  std::vector<ZipFile> files_;
  uint64_t left_ = 0;
  uint32_t crc_ = 0, wanted_ = 0;
};

}  // namespace gta6d
