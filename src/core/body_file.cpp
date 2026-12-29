#include "core/body_file.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <system_error>

#include "core/text_file.h"

namespace gta6d {
namespace {

constexpr char kMagic[8] = {'G', '6', 'D', 'M', 'O', 'V', 'E', '\n'};
struct Header {
  char magic[8];
  uint32_t version;
  uint32_t header_bytes;   // where the rest begins
  uint64_t bytes;          // of the rest
  uint64_t sum;            // over the rest
};
static_assert(sizeof(Header) == 32);

// The sum over a file's bytes, eight at a time, however they come in.
class Sum {
 public:
  void Add(const void* bytes, size_t count) {
    const uint8_t* at = static_cast<const uint8_t*>(bytes);
    total_ += count;
    while (count > 0 && held_ > 0) {
      Hold(*at++);
      --count;
    }
    for (; count >= 8; count -= 8, at += 8) {
      uint64_t word;
      std::memcpy(&word, at, 8);
      Mix(word);
    }
    for (; count > 0; --count) Hold(*at++);
  }
  uint64_t Value() const {
    Sum end = *this;
    while (end.held_ > 0) end.Hold(0);
    end.Mix(total_);
    end.Mix(0x9E3779B97F4A7C15ull);
    return end.sum_;
  }

 private:
  void Hold(uint8_t byte) {
    word_ |= static_cast<uint64_t>(byte) << (8 * held_);
    if (++held_ < 8) return;
    Mix(word_);
    word_ = 0;
    held_ = 0;
  }
  void Mix(uint64_t word) {
    sum_ = (sum_ ^ word) * 0xFF51AFD7ED558CCDull;
    sum_ ^= sum_ >> 32;
  }
  uint64_t sum_ = 14695981039346656037ull;
  uint64_t word_ = 0;
  uint64_t total_ = 0;
  int held_ = 0;
};

// Where a file's bytes go: into the sum, and into the file when there is one.
class Out {
 public:
  explicit Out(std::ofstream* file) : file_(file) {}
  void Bytes(const void* bytes, size_t count) {
    sum_.Add(bytes, count);
    bytes_ += count;
    if (file_) file_->write(static_cast<const char*>(bytes), static_cast<std::streamsize>(count));
  }
  template <typename T>
  void One(const T& value) {
    Bytes(&value, sizeof value);
  }
  uint64_t sum() const { return sum_.Value(); }
  uint64_t bytes() const { return bytes_; }

 private:
  std::ofstream* file_;
  Sum sum_;
  uint64_t bytes_ = 0;
};

// Where a thing is, beside 0 for the right hand and 1 for the left. A director before 0.3.0 reads every number but 0 as the left
// hand's, and fastens the thing to its bone all the same.
constexpr uint32_t kOnTheBodySide = 2;

bool AnyHeld(const BodyFile& file) {
  return std::any_of(file.tracks.begin(), file.tracks.end(), [](const BodyTrack& track) { return !track.held.empty() || !track.back.empty(); });
}

void Put(const BodyFile& file, Out* out) {
  out->One(static_cast<uint32_t>(file.tracks.size()));
  for (const BodyTrack& track : file.tracks) {
    out->One(track.model);
    out->One(track.feet_below);
    out->One(static_cast<uint32_t>(track.layouts.size()));
    for (const BodyLayout& layout : track.layouts) {
      out->One(static_cast<uint32_t>(layout.groups.size()));
      for (const BodyGroup& group : layout.groups) {
        out->One(group.key);
        out->One(static_cast<uint32_t>(group.bones));
      }
    }
    out->One(static_cast<uint32_t>(track.blocks.size()));
    for (const BodyBlock& block : track.blocks) {
      out->One(block.layout);
      out->One(static_cast<uint16_t>(block.times.size()));
      out->One(block.low);
      out->One(static_cast<uint32_t>(block.data.size()));
      out->Bytes(block.times.data(), block.times.size() * sizeof(uint32_t));
      out->Bytes(block.data.data(), block.data.size());
    }
  }
  if (!AnyHeld(file)) return;
  for (const BodyTrack& track : file.tracks) {
    const std::vector<HeldSpan> spans = WithBackGuns(track.held, track.back);
    out->One(static_cast<uint32_t>(spans.size()));
    for (const HeldSpan& span : spans) {
      out->One(span.thing.model);
      out->One(span.thing.bone);
      out->One(span.thing.body ? kOnTheBodySide : span.thing.left ? 1u : 0u);
      out->One(span.thing.weapon);
      for (const float one : span.thing.offset) out->One(one);
      for (const float one : span.thing.rotation) out->One(one);
      out->One(span.from);
      out->One(span.until);
    }
  }
}

class In {
 public:
  In(std::ifstream* file, uint64_t bytes) : file_(file), left_(bytes) {}
  bool Bytes(void* out, size_t count) {
    if (count > left_) return false;
    if (count > 0 && !file_->read(static_cast<char*>(out), static_cast<std::streamsize>(count))) return false;
    sum_.Add(out, count);
    left_ -= count;
    return true;
  }
  template <typename T>
  bool One(T* value) {
    return Bytes(value, sizeof *value);
  }
  // A number of things that take at least `each` bytes, no more than there can be.
  bool Count(uint32_t* count, size_t most, size_t each) { return One(count) && *count <= most && *count * static_cast<uint64_t>(each) <= left_; }
  uint64_t left() const { return left_; }
  uint64_t sum() const { return sum_.Value(); }

 private:
  std::ifstream* file_;
  uint64_t left_;
  Sum sum_;
};

bool TakeHeld(In* in, BodyTrack* track) {
  uint32_t held = 0;
  if (!in->Count(&held, static_cast<uint32_t>(kMostHeld), 60)) return false;
  for (uint32_t i = 0; i < held; ++i) {
    HeldSpan span;
    uint32_t side = 0;
    if (!in->One(&span.thing.model) || !in->One(&span.thing.bone) || !in->One(&side) || !in->One(&span.thing.weapon)) return false;
    span.thing.body = side == kOnTheBodySide;
    span.thing.left = side != 0 && !span.thing.body;
    for (float& one : span.thing.offset) {
      if (!in->One(&one)) return false;
    }
    for (float& one : span.thing.rotation) {
      if (!in->One(&one)) return false;
    }
    if (!in->One(&span.from) || !in->One(&span.until)) return false;
    if (BackGunSpan gun; BackGunOf(span, &gun)) track->back.push_back(gun);
    if (UsableHold(span.thing) && std::isfinite(span.from) && std::isfinite(span.until) && span.until > span.from) track->held.push_back(span);
  }
  return true;
}

bool Take(In* in, uint32_t version, BodyFile* file) {
  uint32_t tracks = 0;
  if (!in->Count(&tracks, kBodyMostTracks, 20)) return false;
  file->tracks.resize(tracks);
  for (BodyTrack& track : file->tracks) {
    uint32_t layouts = 0, blocks = 0;
    if (!in->One(&track.model) || !in->One(&track.feet_below) || !std::isfinite(track.feet_below) || std::fabs(track.feet_below) > 100.0f ||
        !in->Count(&layouts, kBodyMostLayouts, 4)) {
      return false;
    }
    track.layouts.resize(layouts);
    for (BodyLayout& layout : track.layouts) {
      uint32_t groups = 0;
      if (!in->Count(&groups, kBodyMostGroups, 8)) return false;
      layout.groups.resize(groups);
      for (BodyGroup& group : layout.groups) {
        uint32_t bones = 0;
        if (!in->One(&group.key) || !in->One(&bones) || bones > kBodyMostBones) return false;
        group.bones = static_cast<uint16_t>(bones);
      }
      const size_t bones = layout.bones();
      if (bones == 0 || bones > kBodyMostBones) return false;
    }
    if (!in->Count(&blocks, 0xFFFFFFFFu, 12)) return false;
    // One by one: a damaged number of them makes no room for what never comes.
    uint32_t last = 0;
    for (uint32_t i = 0; i < blocks; ++i) {
      track.blocks.emplace_back();
      BodyBlock& block = track.blocks.back();
      uint16_t times = 0;
      uint32_t data = 0;
      if (!in->One(&block.layout) || !in->One(&times) || !in->One(&block.low) || !in->One(&data) || block.layout >= layouts || times == 0 ||
          times > kBodyBlock || data > in->left()) {
        return false;
      }
      block.times.resize(times);
      block.data.resize(data);
      if (!in->Bytes(block.times.data(), times * sizeof(uint32_t)) || !in->Bytes(block.data.data(), data)) return false;
      if ((i > 0 && block.times.front() < last) || !BlockHolds(block, track.layouts[block.layout].bones())) return false;
      last = block.times.back();
    }
    WorkOut(&track);
  }
  SayWhoIsSeenToTheEnd(&file->tracks);
  if (version >= 2) {
    for (BodyTrack& track : file->tracks) {
      if (!TakeHeld(in, &track)) return false;
    }
  }
  return in->left() == 0;
}

std::string IdText(uint64_t sum) {
  char text[24];
  std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(sum));
  return text;
}

// Of a file of `size` bytes.
bool GoodHeader(const Header& header, uint64_t size, std::string* error) {
  if (std::memcmp(header.magic, kMagic, sizeof kMagic) != 0) {
    *error = "it is no file of recorded movement";
    return false;
  }
  if (header.version > kBodyFileVersion) {
    *error = "a newer GTA6 Director made it";
    return false;
  }
  if (header.version == 0 || header.header_bytes != sizeof header || header.bytes != size - sizeof header || header.bytes > kBodyMostFile * 2) {
    *error = "it is damaged";
    return false;
  }
  return true;
}

}  // namespace

size_t BodyFile::bytes() const {
  size_t bytes = 0;
  for (const BodyTrack& track : tracks) bytes += track.bytes();
  return bytes;
}

bool IsBodyId(std::string_view id) {
  return id.size() == 16 && std::all_of(id.begin(), id.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::string BodyIdOf(const BodyFile& file) {
  Out out(nullptr);
  Put(file, &out);
  return IdText(out.sum());
}

std::filesystem::path BodyPathIn(const std::filesystem::path& folder, const std::string& id) { return folder / (id + kBodyExtension); }

bool WriteBodyFile(const std::filesystem::path& folder, const BodyFile& file, std::string* id, std::string* error) {
  if (file.tracks.size() > kBodyMostTracks || file.bytes() > kBodyMostFile) {
    *error = "it has more movement in it than one file can hold";
    return false;
  }
  std::error_code code;
  std::filesystem::create_directories(folder, code);
  const std::string name = BodyIdOf(file);
  const std::filesystem::path path = BodyPathIn(folder, name);
  std::filesystem::path beside = path;
  beside += ".saving";
  Header header{};
  std::memcpy(header.magic, kMagic, sizeof kMagic);
  header.version = AnyHeld(file) ? kBodyFileVersion : 1;
  header.header_bytes = sizeof(Header);
  bool whole = false;
  {
    std::ofstream out(beside, std::ios::binary | std::ios::trunc);
    if (!out) {
      *error = "Windows does not let the game write a file there";
      return false;
    }
    out.write(reinterpret_cast<const char*>(&header), sizeof header);
    Out body(&out);
    Put(file, &body);
    header.bytes = body.bytes();
    header.sum = body.sum();
    out.seekp(0);
    out.write(reinterpret_cast<const char*>(&header), sizeof header);
    out.close();
    whole = out.good();
  }
  whole = whole && FlushFile(beside.native());
  if (whole) {
    std::filesystem::rename(beside, path, code);
    whole = !code;
  }
  if (!whole) {
    *error = "Windows did not write all of it";
    std::filesystem::remove(beside, code);
    return false;
  }
  *id = name;
  return true;
}

bool ReadBodyFile(const std::filesystem::path& path, BodyFile* file, std::string* error) {
  file->tracks.clear();
  std::error_code code;
  const uint64_t size = std::filesystem::file_size(path, code);
  std::ifstream in(path, std::ios::binary);
  if (code || !in) {
    *error = "it is not there or cannot be read";
    return false;
  }
  Header header{};
  if (size < sizeof header || !in.read(reinterpret_cast<char*>(&header), sizeof header)) {
    *error = "it is no file of recorded movement";
    return false;
  }
  if (!GoodHeader(header, size, error)) return false;
  In body(&in, header.bytes);
  if (!Take(&body, header.version, file) || body.sum() != header.sum) {
    file->tracks.clear();
    *error = "it is damaged";
    return false;
  }
  return true;
}

bool CheckBodyFile(uint64_t size, const std::function<bool(void* to, size_t count)>& read, std::string* id, std::string* error) {
  error->clear();
  Header header{};
  if (size < sizeof header) {
    *error = "it is no file of recorded movement";
    return false;
  }
  if (!read(&header, sizeof header) || !GoodHeader(header, size, error)) return false;
  Sum sum;
  std::vector<uint8_t> some(static_cast<size_t>(std::min<uint64_t>(header.bytes, 256 * 1024)));
  for (uint64_t left = header.bytes; left > 0;) {
    const size_t count = static_cast<size_t>(std::min<uint64_t>(left, some.size()));
    if (!read(some.data(), count)) return false;
    sum.Add(some.data(), count);
    left -= count;
  }
  if (sum.Value() != header.sum) {
    *error = "it is damaged";
    return false;
  }
  *id = IdText(header.sum);
  return true;
}

}  // namespace gta6d
