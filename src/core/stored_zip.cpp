#include "core/stored_zip.h"

#include <algorithm>
#include <system_error>

#include "core/png_writer.h"

namespace gta6d {
namespace {

constexpr uint32_t kFileMark = 0x04034B50, kListMark = 0x02014B50, kEndMark = 0x06054B50;
constexpr size_t kFileHead = 30, kListHead = 46, kEnd = 22;
constexpr uint16_t kUtf8Names = 0x0800;
constexpr uint16_t kFirstDay = 0x0021;   // 1 January 1980: when somebody recorded what is nobody's business
constexpr size_t kLongestName = 512;
constexpr size_t kMostList = 32u << 20;
constexpr size_t kAtOnce = 256 * 1024;
constexpr char kNotWhole[] = "it is damaged, or not all of it is there";
constexpr char kNotWritten[] = "Windows did not write all of it";

void Put16(std::string* out, uint32_t value) {
  out->push_back(static_cast<char>(value));
  out->push_back(static_cast<char>(value >> 8));
}
void Put32(std::string* out, uint32_t value) {
  Put16(out, value & 0xFFFF);
  Put16(out, value >> 16);
}
uint32_t Get16(const std::string& from, size_t at) {
  return static_cast<uint32_t>(static_cast<uint8_t>(from[at])) | static_cast<uint32_t>(static_cast<uint8_t>(from[at + 1])) << 8;
}
uint32_t Get32(const std::string& from, size_t at) { return Get16(from, at) | Get16(from, at + 2) << 16; }

// What the head before a file's bytes and its line in the list have in common.
void PutFacts(std::string* out, uint32_t crc, uint32_t size, size_t name) {
  Put16(out, 10);   // the format's version that reads it
  Put16(out, kUtf8Names);
  Put16(out, 0);    // as it is
  Put16(out, 0);
  Put16(out, kFirstDay);
  Put32(out, crc);
  Put32(out, size);
  Put32(out, size);
  Put16(out, static_cast<uint32_t>(name));
  Put16(out, 0);
}

std::string FileHead(const std::string& name, uint32_t crc, uint32_t size) {
  std::string head;
  Put32(&head, kFileMark);
  PutFacts(&head, crc, size, name.size());
  return head + name;
}

}  // namespace

bool ZipWriter::Open(const std::filesystem::path& path, std::string* error) {
  out_.open(path, std::ios::binary | std::ios::trunc);
  if (out_) return true;
  *error = "Windows does not let the game write a file there";
  return false;
}

bool ZipWriter::Add(const std::string& name, uint64_t size, const ReadBytes& read, std::string* error) {
  if (files_.size() >= kMostZipFiles) {
    *error = "there is more in it than one file can hold";
    return false;
  }
  // Room for the list is kept: it is as long as the names in it.
  uint64_t list = kEnd + kListHead + name.size();
  for (const One& one : files_) list += kListHead + one.name.size();
  if (name.empty() || name.size() > kLongestName || size > kMostZipBytes || at_ + kFileHead + name.size() + size + list > kMostZipBytes) {
    *error = "it would be larger than 4 GB, which one file cannot hold";
    return false;
  }
  One one{name, static_cast<uint32_t>(at_), static_cast<uint32_t>(size), 0};
  std::string head = FileHead(name, 0, one.size);
  out_.write(head.data(), static_cast<std::streamsize>(head.size()));
  std::vector<uint8_t> some(static_cast<size_t>(std::min<uint64_t>(size, kAtOnce)));
  for (uint64_t left = size; left > 0 && out_;) {
    const size_t count = static_cast<size_t>(std::min<uint64_t>(left, some.size()));
    if (!read(some.data(), count)) return false;
    one.crc = Crc32(some.data(), count, one.crc);
    out_.write(reinterpret_cast<const char*>(some.data()), static_cast<std::streamsize>(count));
    left -= count;
  }
  // Its sum is known only now.
  head = FileHead(name, one.crc, one.size);
  out_.seekp(static_cast<std::streamoff>(at_));
  out_.write(head.data(), static_cast<std::streamsize>(head.size()));
  at_ += head.size() + size;
  out_.seekp(static_cast<std::streamoff>(at_));
  if (!out_) {
    *error = kNotWritten;
    return false;
  }
  files_.push_back(std::move(one));
  return true;
}

bool ZipWriter::Add(const std::string& name, std::string_view bytes, std::string* error) {
  size_t at = 0;
  return Add(name, bytes.size(), [&](void* to, size_t count) {
    std::copy_n(bytes.data() + at, count, static_cast<char*>(to));
    at += count;
    return true;
  }, error);
}

bool ZipWriter::Close(std::string* error) {
  std::string list;
  for (const One& one : files_) {
    Put32(&list, kListMark);
    Put16(&list, 20);
    PutFacts(&list, one.crc, one.size, one.name.size());
    Put16(&list, 0);   // no remark
    Put16(&list, 0);   // on the first disk
    Put16(&list, 0);
    Put32(&list, 0);
    Put32(&list, one.at);
    list += one.name;
  }
  const uint32_t count = static_cast<uint32_t>(files_.size()), size = static_cast<uint32_t>(list.size());
  Put32(&list, kEndMark);
  Put16(&list, 0);
  Put16(&list, 0);
  Put16(&list, count);
  Put16(&list, count);
  Put32(&list, size);
  Put32(&list, static_cast<uint32_t>(at_));
  Put16(&list, 0);
  out_.write(list.data(), static_cast<std::streamsize>(list.size()));
  out_.close();
  if (out_.good()) return true;
  *error = kNotWritten;
  return false;
}

bool ZipReader::Open(const std::filesystem::path& path, size_t most_files, std::string* error) {
  const auto fail = [&](const char* why) {
    files_.clear();
    *error = why;
    return false;
  };
  files_.clear();
  std::error_code code;
  const uint64_t size = std::filesystem::file_size(path, code);
  in_.open(path, std::ios::binary);
  if (code || !in_) return fail("it is not there, or cannot be read");
  const auto take = [&](uint64_t at, size_t count, std::string* out) {
    out->assign(count, '\0');
    return static_cast<bool>(in_.seekg(static_cast<std::streamoff>(at))) && static_cast<bool>(in_.read(out->data(), static_cast<std::streamsize>(count)));
  };
  std::string head;
  if (size < kFileHead || !take(0, 4, &head) || Get32(head, 0) != kFileMark) return fail("it is not a file of scenes");
  if (size > kMostZipBytes) return fail("it is larger than 4 GB");
  if (size < kFileHead + kEnd || !take(size - kEnd, kEnd, &head) || Get32(head, 0) != kEndMark) return fail(kNotWhole);
  const uint32_t count = Get16(head, 8), list_size = Get32(head, 12), list_at = Get32(head, 16);
  if (Get16(head, 4) != 0 || Get16(head, 6) != 0 || Get16(head, 10) != count || Get16(head, 20) != 0) return fail(kNotWhole);
  if (static_cast<uint64_t>(list_at) + list_size + kEnd != size || static_cast<uint64_t>(count) * kListHead > list_size) return fail(kNotWhole);
  if (count > most_files || list_size > kMostList) return fail("there are too many files in it");
  std::string list;
  if (!take(list_at, list_size, &list)) return fail(kNotWhole);

  struct Line {
    uint32_t begins;
    ZipFile file;
  };
  std::vector<Line> lines;
  lines.reserve(count);
  size_t at = 0;
  for (uint32_t i = 0; i < count; ++i) {
    if (list.size() - at < kListHead || Get32(list, at) != kListMark) return fail(kNotWhole);
    const size_t name = Get16(list, at + 28), more = static_cast<size_t>(Get16(list, at + 30)) + Get16(list, at + 32);
    if (name == 0 || name > kLongestName || list.size() - at - kListHead < name + more) return fail(kNotWhole);
    Line line{Get32(list, at + 42), {}};
    line.file.name = list.substr(at + kListHead, name);
    line.file.crc = Get32(list, at + 16);
    line.file.size = Get32(list, at + 20);
    line.file.packed = Get16(list, at + 10) != 0 || (Get16(list, at + 8) & ~static_cast<uint32_t>(kUtf8Names)) != 0 || Get32(list, at + 24) != line.file.size;
    lines.push_back(std::move(line));
    at += kListHead + name + more;
  }
  if (at != list.size()) return fail(kNotWhole);
  // Each begins where the one before it ends, and the last ends where the list begins.
  std::sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) { return a.begins < b.begins; });
  uint64_t next = 0;
  for (Line& line : lines) {
    ZipFile& file = line.file;
    if (line.begins != next || next + kFileHead + file.name.size() > list_at) return fail(kNotWhole);
    if (!take(next, kFileHead + file.name.size(), &head) || Get32(head, 0) != kFileMark) return fail(kNotWhole);
    if (Get16(head, 26) != file.name.size() || head.compare(kFileHead, file.name.size(), file.name) != 0) return fail(kNotWhole);
    if (!file.packed && ((Get16(head, 6) & ~static_cast<uint32_t>(kUtf8Names)) != 0 || Get16(head, 8) != 0 || Get32(head, 14) != file.crc || Get32(head, 18) != file.size || Get32(head, 22) != file.size)) {
      return fail(kNotWhole);
    }
    file.at = next + kFileHead + file.name.size() + Get16(head, 28);
    next = file.at + file.size;
    if (next > list_at) return fail(kNotWhole);
    files_.push_back(std::move(file));
  }
  return next == list_at || fail(kNotWhole);
}

bool ZipReader::Begin(const ZipFile& file) {
  if (file.packed) return false;
  in_.clear();
  left_ = file.size;
  wanted_ = file.crc;
  crc_ = 0;
  return static_cast<bool>(in_.seekg(static_cast<std::streamoff>(file.at)));
}

bool ZipReader::Read(void* to, size_t count) {
  if (count > left_ || !in_.read(static_cast<char*>(to), static_cast<std::streamsize>(count))) return false;
  crc_ = Crc32(static_cast<const uint8_t*>(to), count, crc_);
  left_ -= count;
  return true;
}

}  // namespace gta6d
