#include "core/body_file.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <list>
#include <mutex>
#include <system_error>
#include <unordered_map>

#include "core/text_file.h"

namespace gta6d {
namespace {

constexpr char kMagic[8] = {'G', '6', 'D', 'M', 'O', 'V', 'E', '\n'};
constexpr size_t kBodyIoBuffer = 1024 * 1024;   // 1 MB stream buffer for bulk body file I/O
constexpr uint32_t kV3FooterMagic = 0x33563647u;   // "G6V3"
constexpr uint32_t kV3FlagHasHeld = 1u;
constexpr uint32_t kV3FlagHasFaces = 2u;
constexpr uint8_t kCodecRaw = 0;
constexpr uint8_t kCodecXpressHuff = 1;
constexpr uint8_t kTransformNone = 0;
constexpr uint8_t kTransformSoA = 1;
constexpr uint32_t kMaxChunkRawBytes = 64u << 20;

struct Header {
  char magic[8];
  uint32_t version;
  uint32_t header_bytes;   // where the rest begins
  uint64_t bytes;          // of the rest
  uint64_t sum;            // over the rest
};
static_assert(sizeof(Header) == 32);

struct V3Header {
  uint32_t track_count = 0;
  uint32_t blocks_per_chunk = kBodyChunkBlocks;
  uint32_t flags = 0;
  uint32_t reserved = 0;
};
static_assert(sizeof(V3Header) == 16);

struct ChunkDirEntry {
  uint64_t data_offset = 0;     // offset from payload start (file offset = sizeof(Header) + data_offset)
  uint32_t stored_bytes = 0;    // byte size stored in ChunkDataRegion
  uint32_t raw_bytes = 0;       // uncompressed byte size
  uint32_t first_block = 0;     // first block index within its track
  uint8_t block_count = 0;      // 1..kBodyChunkBlocks
  uint8_t codec = 0;            // 0 = raw, 1 = XPRESS_HUFF
  uint8_t transform = 0;        // 0 = raw concat, 1 = SoA
  uint8_t reserved = 0;
};
static_assert(sizeof(ChunkDirEntry) == 24);

struct TrackChunkSpan {
  uint32_t chunk_first = 0;
  uint32_t chunk_count = 0;
};
static_assert(sizeof(TrackChunkSpan) == 8);

struct V3Footer {
  uint64_t chunk_dir_offset = 0;
  uint32_t total_chunks = 0;
  uint32_t magic = kV3FooterMagic;
};
static_assert(sizeof(V3Footer) == 16);

// --- Dynamic ntdll XPRESS_HUFF compression (zero static imports) -----------------------------------------------------

struct NtdllCompression {
  static constexpr USHORT kFormatXpressHuff = 4;    // COMPRESSION_FORMAT_XPRESS_HUFF
  static constexpr USHORT kEngineStandard = 0x0000; // COMPRESSION_ENGINE_STANDARD

  using GetWorkSpaceFn = LONG(NTAPI*)(USHORT, PULONG, PULONG);
  using CompressFn = LONG(NTAPI*)(USHORT, PUCHAR, ULONG, PUCHAR, ULONG, ULONG, PULONG, PVOID);
  using DecompressExFn = LONG(NTAPI*)(USHORT, PUCHAR, ULONG, PUCHAR, ULONG, PULONG, PVOID);

  GetWorkSpaceFn get_ws = nullptr;
  CompressFn compress = nullptr;
  DecompressExFn decompress_ex = nullptr;
  ULONG compress_ws_bytes = 0;
  ULONG decompress_ws_bytes = 0;
  bool available = false;

  NtdllCompression() {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return;
    get_ws = reinterpret_cast<GetWorkSpaceFn>(GetProcAddress(ntdll, "RtlGetCompressionWorkSpaceSize"));
    compress = reinterpret_cast<CompressFn>(GetProcAddress(ntdll, "RtlCompressBuffer"));
    decompress_ex = reinterpret_cast<DecompressExFn>(GetProcAddress(ntdll, "RtlDecompressBufferEx"));
    if (!get_ws || !compress || !decompress_ex) return;
    const LONG st = get_ws(kFormatXpressHuff | kEngineStandard, &compress_ws_bytes, &decompress_ws_bytes);
    if (st == 0 && compress_ws_bytes > 0 && decompress_ws_bytes > 0) available = true;
  }
};

const NtdllCompression& Compression() {
  static const NtdllCompression api;
  return api;
}

bool CompressXpressHuff(const uint8_t* src, size_t src_size, std::vector<uint8_t>* out, std::vector<uint8_t>* ws) {
  const NtdllCompression& api = Compression();
  if (!api.available || !src || src_size < 32 || src_size > 0x7FFFFFFFu) return false;
  if (ws->size() < api.compress_ws_bytes) ws->resize(api.compress_ws_bytes);
  out->resize(src_size);
  ULONG final_size = 0;
  const LONG st = api.compress(NtdllCompression::kFormatXpressHuff | NtdllCompression::kEngineStandard,
                               const_cast<PUCHAR>(src), static_cast<ULONG>(src_size), out->data(),
                               static_cast<ULONG>(out->size()), 4096u, &final_size, ws->data());
  if (st != 0 || final_size == 0 || final_size >= src_size) {
    out->clear();
    return false;
  }
  out->resize(final_size);
  return true;
}

bool DecompressXpressHuff(const uint8_t* src, size_t src_size, size_t expected_raw_size, std::vector<uint8_t>* out,
                          std::vector<uint8_t>* ws) {
  const NtdllCompression& api = Compression();
  if (!api.available || !src || src_size == 0 || expected_raw_size == 0 || src_size > 0x7FFFFFFFu ||
      expected_raw_size > 0x7FFFFFFFu) {
    return false;
  }
  if (ws->size() < api.decompress_ws_bytes) ws->resize(api.decompress_ws_bytes);
  out->resize(expected_raw_size);
  ULONG final_size = 0;
  const LONG st = api.decompress_ex(NtdllCompression::kFormatXpressHuff, out->data(), static_cast<ULONG>(expected_raw_size),
                                    const_cast<PUCHAR>(src), static_cast<ULONG>(src_size), &final_size, ws->data());
  if (st != 0 || final_size != expected_raw_size) {
    out->clear();
    return false;
  }
  return true;
}

// --- Checksum & streaming sinks --------------------------------------------------------------------------------------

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

// Where a file's payload bytes go: into the sum, and optionally into an ofstream or memory vector.
class Out {
 public:
  explicit Out(std::ofstream* file, std::vector<uint8_t>* vec = nullptr) : file_(file), vec_(vec) {}
  void Bytes(const void* bytes, size_t count) {
    if (count == 0) return;
    sum_.Add(bytes, count);
    bytes_ += count;
    if (file_) file_->write(static_cast<const char*>(bytes), static_cast<std::streamsize>(count));
    if (vec_) {
      const uint8_t* p = static_cast<const uint8_t*>(bytes);
      vec_->insert(vec_->end(), p, p + count);
    }
  }
  template <typename T>
  void One(const T& value) {
    Bytes(&value, sizeof value);
  }
  uint64_t sum() const { return sum_.Value(); }
  uint64_t bytes() const { return bytes_; }

 private:
  std::ofstream* file_;
  std::vector<uint8_t>* vec_;
  Sum sum_;
  uint64_t bytes_ = 0;
};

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
  bool SkipAndHash(uint64_t count, std::vector<uint8_t>* scratch) {
    if (count > left_) return false;
    if (scratch->empty()) scratch->resize(256 * 1024);
    while (count > 0) {
      const size_t step = static_cast<size_t>(std::min<uint64_t>(count, scratch->size()));
      if (!Bytes(scratch->data(), step)) return false;
      count -= step;
    }
    return true;
  }
  template <typename T>
  bool One(T* value) {
    return Bytes(value, sizeof *value);
  }
  bool Count(uint32_t* count, size_t most, size_t each) {
    return One(count) && *count <= most && *count * static_cast<uint64_t>(each) <= left_;
  }
  uint64_t left() const { return left_; }
  uint64_t sum() const { return sum_.Value(); }

 private:
  std::ifstream* file_;
  uint64_t left_;
  Sum sum_;
};

// --- Win32 shared-read disk slice helper (never holds an open OS file handle across calls) ---------------------------

bool ReadFileSlice(const std::wstring& path, uint64_t offset, void* dst, size_t count) {
  if (count == 0) return true;
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER pos;
  pos.QuadPart = static_cast<LONGLONG>(offset);
  bool ok = SetFilePointerEx(h, pos, nullptr, FILE_BEGIN) != 0;
  uint8_t* out = static_cast<uint8_t*>(dst);
  size_t remaining = count;
  while (ok && remaining > 0) {
    const DWORD want = static_cast<DWORD>(std::min<size_t>(remaining, 16u << 20));
    DWORD got = 0;
    if (!ReadFile(h, out, want, &got, nullptr) || got == 0) {
      ok = false;
      break;
    }
    out += got;
    remaining -= got;
  }
  CloseHandle(h);
  return ok;
}

bool DecodeRawChunkBlocks(const uint8_t* src, size_t src_size, const BodyChunkBlockRef* expected, size_t count,
                          BodyDecodedChunk* out) {
  if (!src || !expected || !out || count == 0 || count > kBodyChunkBlocks) return false;
  const size_t header_bytes = count * sizeof(uint32_t);
  if (src_size < header_bytes) return false;
  uint32_t sizes[kBodyChunkBlocks] = {};
  std::memcpy(sizes, src, header_bytes);
  uint64_t total = 0;
  for (size_t b = 0; b < count; ++b) {
    if (sizes[b] == 0) return false;
    total += sizes[b];
  }
  if (header_bytes + total != src_size || total > kMaxChunkRawBytes) return false;
  out->storage.assign(src + header_bytes, src + src_size);
  out->count = static_cast<uint8_t>(count);
  uint32_t offset = 0;
  for (size_t b = 0; b < count; ++b) {
    out->offsets[b] = offset;
    out->sizes[b] = sizes[b];
    offset += sizes[b];
  }
  return true;
}

// --- Thread-safe bounded LRU demand pager for v3 .g6move files -------------------------------------------------------

class FileBodyChunkPager final : public BodyChunkPager {
 public:
  struct TrackMeta {
    uint32_t chunk_first = 0;
    uint32_t chunk_count = 0;
    std::vector<size_t> layout_bones;
    std::vector<uint16_t> block_layouts;
    std::vector<uint16_t> block_time_counts;
  };

  FileBodyChunkPager(std::wstring primary_path, std::vector<TrackMeta> tracks, std::vector<ChunkDirEntry> chunks,
                     size_t cache_limit)
      : paths_(1, std::move(primary_path)),
        cache_limit_(std::max<size_t>(cache_limit, 1)),
        tracks_(std::move(tracks)),
        chunks_(std::move(chunks)) {}

  std::shared_ptr<const BodyDecodedChunk> GetChunk(uint32_t track_index, uint32_t chunk_index) override {
    if (track_index >= tracks_.size()) return nullptr;
    const TrackMeta& tm = tracks_[track_index];
    if (chunk_index >= tm.chunk_count) return nullptr;
    const uint32_t global_idx = tm.chunk_first + chunk_index;
    if (global_idx >= chunks_.size()) return nullptr;

    const Key key{track_index, chunk_index};
    std::vector<std::wstring> paths_copy;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      const auto it = index_.find(key);
      if (it != index_.end()) {
        lru_.splice(lru_.begin(), lru_, it->second);
        ++hits_;
        return it->second->chunk;
      }
      ++misses_;
      paths_copy = paths_;
    }

    const ChunkDirEntry& entry = chunks_[global_idx];
    thread_local std::vector<uint8_t> stored;
    stored.resize(entry.stored_bytes);
    bool read_ok = false;
    for (const std::wstring& path : paths_copy) {
      if (ReadFileSlice(path, sizeof(Header) + entry.data_offset, stored.data(), stored.size())) {
        read_ok = true;
        break;
      }
    }
    if (!read_ok) return nullptr;

    thread_local std::vector<uint8_t> raw;
    const uint8_t* payload = stored.data();
    size_t payload_size = stored.size();
    if (entry.codec == kCodecXpressHuff) {
      thread_local std::vector<uint8_t> ws;
      if (!DecompressXpressHuff(stored.data(), stored.size(), entry.raw_bytes, &raw, &ws)) return nullptr;
      payload = raw.data();
      payload_size = raw.size();
    } else if (entry.codec != kCodecRaw || stored.size() != entry.raw_bytes) {
      return nullptr;
    }

    if (entry.block_count == 0 || entry.block_count > kBodyChunkBlocks ||
        static_cast<size_t>(entry.first_block) + entry.block_count > tm.block_layouts.size()) {
      return nullptr;
    }
    BodyChunkBlockRef refs[kBodyChunkBlocks];
    for (uint8_t b = 0; b < entry.block_count; ++b) {
      const size_t bi = static_cast<size_t>(entry.first_block) + b;
      const uint16_t lay = tm.block_layouts[bi];
      if (lay >= tm.layout_bones.size()) return nullptr;
      refs[b].layout = lay;
      refs[b].time_count = tm.block_time_counts[bi];
      refs[b].bones = tm.layout_bones[lay];
    }

    auto decoded = std::make_shared<BodyDecodedChunk>();
    bool ok = false;
    if (entry.transform == kTransformSoA) {
      ok = DecodeBodyChunkSoA(payload, payload_size, refs, entry.block_count, decoded.get());
    } else if (entry.transform == kTransformNone) {
      ok = DecodeRawChunkBlocks(payload, payload_size, refs, entry.block_count, decoded.get());
    }
    if (!ok || decoded->count != entry.block_count) return nullptr;
    for (uint8_t b = 0; b < entry.block_count; ++b) {
      if (!BlockDataHolds(refs[b].time_count, decoded->data(b), decoded->size(b), refs[b].bones)) return nullptr;
    }

    const size_t chunk_bytes = decoded->memory_bytes();
    std::lock_guard<std::mutex> lock(mutex_);
    const auto existing = index_.find(key);
    if (existing != index_.end()) {
      lru_.splice(lru_.begin(), lru_, existing->second);
      return existing->second->chunk;
    }
    lru_.push_front(CacheEntry{key, decoded, chunk_bytes});
    index_[key] = lru_.begin();
    cache_bytes_ += chunk_bytes;
    while (cache_bytes_ > cache_limit_ && lru_.size() > 1) {
      const CacheEntry& victim = lru_.back();
      cache_bytes_ -= victim.bytes;
      index_.erase(victim.key);
      lru_.pop_back();
      ++evictions_;
    }
    return decoded;
  }

  bool ReadRawChunk(uint32_t track_index, uint32_t chunk_index, std::vector<uint8_t>* out,
                    uint32_t* raw_bytes, uint8_t* codec, uint8_t* transform) const override {
    if (!out || !raw_bytes || !codec || !transform || track_index >= tracks_.size()) return false;
    const TrackMeta& tm = tracks_[track_index];
    if (chunk_index >= tm.chunk_count) return false;
    const uint32_t global_idx = tm.chunk_first + chunk_index;
    if (global_idx >= chunks_.size()) return false;
    const ChunkDirEntry& entry = chunks_[global_idx];
    std::vector<std::wstring> paths_copy;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      paths_copy = paths_;
    }
    out->resize(entry.stored_bytes);
    for (const std::wstring& path : paths_copy) {
      if (ReadFileSlice(path, sizeof(Header) + entry.data_offset, out->data(), out->size())) {
        *raw_bytes = entry.raw_bytes;
        *codec = entry.codec;
        *transform = entry.transform;
        return true;
      }
    }
    out->clear();
    return false;
  }

  void AddFallbackPath(const std::wstring& path) override {
    if (path.empty()) return;
    std::lock_guard<std::mutex> lock(mutex_);
    if (std::find(paths_.begin(), paths_.end(), path) == paths_.end()) paths_.push_back(path);
  }

  size_t CacheBytes() const override {
    std::lock_guard<std::mutex> lock(mutex_);
    return cache_bytes_;
  }
  size_t CacheLimit() const override { return cache_limit_; }
  uint64_t CacheHits() const override {
    std::lock_guard<std::mutex> lock(mutex_);
    return hits_;
  }
  uint64_t CacheMisses() const override {
    std::lock_guard<std::mutex> lock(mutex_);
    return misses_;
  }
  uint64_t CacheEvictions() const override {
    std::lock_guard<std::mutex> lock(mutex_);
    return evictions_;
  }

 private:
  struct Key {
    uint32_t track = 0;
    uint32_t chunk = 0;
    bool operator==(const Key& o) const { return track == o.track && chunk == o.chunk; }
  };
  struct KeyHash {
    size_t operator()(const Key& k) const {
      return static_cast<size_t>((static_cast<uint64_t>(k.track) << 32) ^ k.chunk);
    }
  };
  struct CacheEntry {
    Key key;
    std::shared_ptr<const BodyDecodedChunk> chunk;
    size_t bytes = 0;
  };

  mutable std::mutex mutex_;
  std::vector<std::wstring> paths_;
  std::list<CacheEntry> lru_;
  std::unordered_map<Key, std::list<CacheEntry>::iterator, KeyHash> index_;
  size_t cache_bytes_ = 0;
  size_t cache_limit_ = kDefaultChunkCacheBytes;
  uint64_t hits_ = 0;
  uint64_t misses_ = 0;
  uint64_t evictions_ = 0;
  std::vector<TrackMeta> tracks_;
  std::vector<ChunkDirEntry> chunks_;
};

// --- Shared serialization helpers ------------------------------------------------------------------------------------

// Where a thing is, beside 0 for the right hand and 1 for the left. A director before 0.3.0 reads every number but 0 as the left
// hand's, and fastens the thing to its bone all the same.
constexpr uint32_t kOnTheBodySide = 2;

bool AnyHeld(const BodyFile& file) {
  return std::any_of(file.tracks.begin(), file.tracks.end(),
                     [](const BodyTrack& track) { return !track.held.empty() || !track.back.empty(); });
}

size_t UncompressedPayloadEstimate(const BodyFile& file) {
  size_t total = 0;
  for (const BodyTrack& track : file.tracks) {
    if (track.pager && track.pager_uncompressed_bytes > 0) {
      total += track.pager_uncompressed_bytes;
    } else {
      for (const BodyBlock& block : track.blocks) total += block.times.size() * sizeof(uint32_t) + block.data.size();
    }
  }
  return total;
}

bool AnyFaces(const BodyFile& file) {
  return std::any_of(file.tracks.begin(), file.tracks.end(), [](const BodyTrack& track) { return !track.face.empty(); });
}

bool ShouldUseV3(const BodyFile& file, BodyFileFormat format) {
  if (format == BodyFileFormat::LegacyV1V2) return false;
  if (format == BodyFileFormat::V3) return true;
  if (file.pager || AnyFaces(file)) return true;
  size_t payload = 0;
  for (const BodyTrack& track : file.tracks) {
    if (track.pager) return true;
    for (const BodyBlock& block : track.blocks) {
      payload += block.times.size() * sizeof(uint32_t) + block.data.size();
      if (payload >= kBodyFileV3MinBytes) return true;
    }
  }
  return false;
}

// Fetches a block's bone data slice whether resident in memory or demand-paged.
bool BlockSliceOf(const BodyTrack& track, size_t block_index, const uint8_t** data, size_t* size,
                  std::shared_ptr<const BodyDecodedChunk>* pin) {
  const BodyBlock& block = track.blocks[block_index];
  if (!block.data.empty()) {
    *data = block.data.data();
    *size = block.data.size();
    return true;
  }
  if (!track.pager) return false;
  *pin = track.pager->GetChunk(track.pager_track, block.pager_chunk);
  if (!*pin || block.pager_slot >= (*pin)->count) return false;
  *data = (*pin)->data(block.pager_slot);
  *size = (*pin)->size(block.pager_slot);
  return true;
}

void PutHeld(const BodyFile& file, Out* out) {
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

bool PutLegacy(const BodyFile& file, Out* out) {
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
    for (size_t bi = 0; bi < track.blocks.size(); ++bi) {
      const BodyBlock& block = track.blocks[bi];
      const uint8_t* ptr = nullptr;
      size_t sz = 0;
      std::shared_ptr<const BodyDecodedChunk> pin;
      if (!BlockSliceOf(track, bi, &ptr, &sz, &pin)) return false;
      out->One(block.layout);
      out->One(static_cast<uint16_t>(block.times.size()));
      out->One(block.low);
      out->One(static_cast<uint32_t>(sz));
      out->Bytes(block.times.data(), block.times.size() * sizeof(uint32_t));
      out->Bytes(ptr, sz);
    }
  }
  if (!AnyHeld(file)) return true;
  PutHeld(file, out);
  return true;
}

bool PutV3(const BodyFile& file, Out* out) {
  const bool has_held = AnyHeld(file);
  const bool has_faces = AnyFaces(file);
  V3Header hdr;
  hdr.track_count = static_cast<uint32_t>(file.tracks.size());
  hdr.blocks_per_chunk = kBodyChunkBlocks;
  hdr.flags = (has_held ? kV3FlagHasHeld : 0u) | (has_faces ? kV3FlagHasFaces : 0u);
  hdr.reserved = 0;
  out->One(hdr);

  std::vector<uint8_t> comp_ws;
  std::vector<uint8_t> root_raw;
  std::vector<uint8_t> root_comp;

  // 1. TrackTable (metadata + delta-coded block timestamps + inline compressed root summary per track).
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
    root_raw.clear();
    for (size_t bi = 0; bi < track.blocks.size(); ++bi) {
      const BodyBlock& block = track.blocks[bi];
      if (block.times.empty() || block.times.size() > kBodyBlock || block.layout >= track.layouts.size()) return false;
      out->One(block.layout);
      out->One(static_cast<uint16_t>(block.times.size()));
      out->One(block.low);
      out->One(block.times.front());
      for (size_t k = 1; k < block.times.size(); ++k) {
        const uint32_t diff = block.times[k] - block.times[k - 1];
        if (diff == 0 || diff > 65535u) return false;
        const uint16_t dt = static_cast<uint16_t>(diff);
        out->One(dt);
      }

      // Extract bone-0 + bone-1 prefix for resident zero-IO BodyAt / RootsOf / WorkOut.
      const size_t prefix_bones = std::min<size_t>(2, track.layouts[block.layout].bones() + 1);
      const uint8_t* prefix_ptr = nullptr;
      size_t prefix_len = 0;
      std::shared_ptr<const BodyDecodedChunk> pin;
      if (block.data.empty() && block.root_size > 0 &&
          static_cast<size_t>(block.root_offset) + block.root_size <= track.root_data.size()) {
        prefix_ptr = track.root_data.data() + block.root_offset;
        prefix_len = block.root_size;
      } else {
        const uint8_t* bdata = nullptr;
        size_t bsize = 0;
        if (!BlockSliceOf(track, bi, &bdata, &bsize, &pin)) return false;
        if (!BlockBonePrefixBytes(block.times.size(), bdata, bsize, prefix_bones, &prefix_len)) return false;
        prefix_ptr = bdata;
      }
      const uint32_t len32 = static_cast<uint32_t>(prefix_len);
      const size_t at = root_raw.size();
      root_raw.resize(at + sizeof(uint32_t) + prefix_len);
      std::memcpy(root_raw.data() + at, &len32, sizeof(uint32_t));
      std::memcpy(root_raw.data() + at + sizeof(uint32_t), prefix_ptr, prefix_len);
    }

    uint8_t root_codec = kCodecRaw;
    const uint8_t* root_ptr = root_raw.data();
    uint32_t root_stored = static_cast<uint32_t>(root_raw.size());
    if (!root_raw.empty() && CompressXpressHuff(root_raw.data(), root_raw.size(), &root_comp, &comp_ws)) {
      root_codec = kCodecXpressHuff;
      root_ptr = root_comp.data();
      root_stored = static_cast<uint32_t>(root_comp.size());
    }
    const uint32_t root_raw_u32 = static_cast<uint32_t>(root_raw.size());
    out->One(root_raw_u32);
    out->One(root_stored);
    out->One(root_codec);
    const uint8_t pad[3] = {};
    out->Bytes(pad, sizeof(pad));
    if (root_stored > 0) out->Bytes(root_ptr, root_stored);
  }

  // 2. HeldSection (if present).
  if (has_held) PutHeld(file, out);

  // 2b. FaceSection (if present): compact per-track facial timelines, XPRESS_HUFF compressed when beneficial.
  if (has_faces) {
    std::vector<uint8_t> face_raw;
    std::vector<uint8_t> face_comp;
    for (const BodyTrack& track : file.tracks) {
      face_raw.clear();
      if (!track.face.empty()) track.face.WriteBinary(&face_raw);
      uint8_t codec = kCodecRaw;
      const uint8_t* ptr = face_raw.data();
      uint32_t stored = static_cast<uint32_t>(face_raw.size());
      if (!face_raw.empty() && CompressXpressHuff(face_raw.data(), face_raw.size(), &face_comp, &comp_ws)) {
        codec = kCodecXpressHuff;
        ptr = face_comp.data();
        stored = static_cast<uint32_t>(face_comp.size());
      }
      const uint32_t raw_u32 = static_cast<uint32_t>(face_raw.size());
      out->One(raw_u32);
      out->One(stored);
      out->One(codec);
      const uint8_t pad[3] = {};
      out->Bytes(pad, sizeof(pad));
      if (stored > 0) out->Bytes(ptr, stored);
    }
  }

  // 3. ChunkDataRegion (streamed chunk by chunk using bounded scratch buffers).
  std::vector<ChunkDirEntry> dir;
  std::vector<TrackChunkSpan> track_spans(file.tracks.size());
  std::vector<uint8_t> soa_buf;
  std::vector<uint8_t> comp_buf;
  std::vector<uint8_t> raw_chunk_buf;

  for (size_t ti = 0; ti < file.tracks.size(); ++ti) {
    const BodyTrack& track = file.tracks[ti];
    track_spans[ti].chunk_first = static_cast<uint32_t>(dir.size());
    uint32_t track_chunk_count = 0;

    for (size_t bi = 0; bi < track.blocks.size(); bi += kBodyChunkBlocks) {
      const size_t bc = std::min<size_t>(kBodyChunkBlocks, track.blocks.size() - bi);
      ChunkDirEntry entry;
      entry.data_offset = out->bytes();
      entry.first_block = static_cast<uint32_t>(bi);
      entry.block_count = static_cast<uint8_t>(bc);

      // Fast path: unchanged demand-paged chunk from the same pager copies verified bytes verbatim.
      bool copied_raw = false;
      if (track.pager) {
        const uint32_t expected_chunk = track.blocks[bi].pager_chunk;
        bool all_same_paged = true;
        for (size_t k = 0; k < bc; ++k) {
          const BodyBlock& blk = track.blocks[bi + k];
          if (!blk.data.empty() || blk.pager_chunk != expected_chunk || blk.pager_slot != k) {
            all_same_paged = false;
            break;
          }
        }
        if (all_same_paged &&
            track.pager->ReadRawChunk(track.pager_track, expected_chunk, &raw_chunk_buf, &entry.raw_bytes, &entry.codec,
                                      &entry.transform)) {
          entry.stored_bytes = static_cast<uint32_t>(raw_chunk_buf.size());
          out->Bytes(raw_chunk_buf.data(), raw_chunk_buf.size());
          copied_raw = true;
        }
      }

      if (!copied_raw) {
        std::shared_ptr<const BodyDecodedChunk> pins[kBodyChunkBlocks];
        BodyChunkBlockRef refs[kBodyChunkBlocks];
        size_t raw_concat_size = bc * sizeof(uint32_t);
        for (size_t k = 0; k < bc; ++k) {
          const BodyBlock& blk = track.blocks[bi + k];
          const uint8_t* ptr = nullptr;
          size_t sz = 0;
          if (!BlockSliceOf(track, bi + k, &ptr, &sz, &pins[k])) return false;
          refs[k].layout = blk.layout;
          refs[k].time_count = static_cast<uint16_t>(blk.times.size());
          refs[k].bones = track.layouts[blk.layout].bones();
          refs[k].data = ptr;
          refs[k].size = sz;
          raw_concat_size += sz;
        }
        if (raw_concat_size > kMaxChunkRawBytes) return false;

        bool compressed = false;
        if (EncodeBodyChunkSoA(refs, bc, &soa_buf) && soa_buf.size() <= kMaxChunkRawBytes &&
            CompressXpressHuff(soa_buf.data(), soa_buf.size(), &comp_buf, &comp_ws) && comp_buf.size() < raw_concat_size) {
          entry.stored_bytes = static_cast<uint32_t>(comp_buf.size());
          entry.raw_bytes = static_cast<uint32_t>(soa_buf.size());
          entry.codec = kCodecXpressHuff;
          entry.transform = kTransformSoA;
          out->Bytes(comp_buf.data(), comp_buf.size());
          compressed = true;
        }
        if (!compressed) {
          entry.stored_bytes = static_cast<uint32_t>(raw_concat_size);
          entry.raw_bytes = static_cast<uint32_t>(raw_concat_size);
          entry.codec = kCodecRaw;
          entry.transform = kTransformNone;
          for (size_t k = 0; k < bc; ++k) out->One(static_cast<uint32_t>(refs[k].size));
          for (size_t k = 0; k < bc; ++k) out->Bytes(refs[k].data, refs[k].size);
        }
      }

      dir.push_back(entry);
      ++track_chunk_count;
    }
    track_spans[ti].chunk_count = track_chunk_count;
  }

  // 4. ChunkDirectory + per-track spans + V3Footer.
  const uint64_t chunk_dir_offset = out->bytes();
  const uint32_t total_chunks = static_cast<uint32_t>(dir.size());
  out->One(total_chunks);
  if (!dir.empty()) out->Bytes(dir.data(), dir.size() * sizeof(ChunkDirEntry));
  if (!track_spans.empty()) out->Bytes(track_spans.data(), track_spans.size() * sizeof(TrackChunkSpan));
  V3Footer footer;
  footer.chunk_dir_offset = chunk_dir_offset;
  footer.total_chunks = total_chunks;
  footer.magic = kV3FooterMagic;
  out->One(footer);
  return true;
}

// --- Readers (v1/v2 legacy + v3 demand-paged) ------------------------------------------------------------------------

bool TakeHeld(In* in, BodyTrack* track) {
  uint32_t held = 0;
  if (!in->Count(&held, static_cast<uint32_t>(kMostHeld), 60)) return false;
  track->held.reserve(std::min<size_t>(held, 4096));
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

bool TakeLayouts(In* in, BodyTrack* track, uint32_t* layout_count_out) {
  uint32_t layouts = 0;
  if (!in->One(&track->model) || !in->One(&track->feet_below) || !std::isfinite(track->feet_below) ||
      std::fabs(track->feet_below) > 100.0f || !in->Count(&layouts, kBodyMostLayouts, 4)) {
    return false;
  }
  track->layouts.resize(layouts);
  for (BodyLayout& layout : track->layouts) {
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
  *layout_count_out = layouts;
  return true;
}

bool TakeLegacy(In* in, uint32_t version, BodyFile* file) {
  uint32_t tracks = 0;
  if (!in->Count(&tracks, kBodyMostTracks, 20)) return false;
  file->tracks.resize(tracks);
  for (BodyTrack& track : file->tracks) {
    uint32_t layouts = 0, blocks = 0;
    if (!TakeLayouts(in, &track, &layouts)) return false;
    if (!in->Count(&blocks, 0xFFFFFFFFu, 12)) return false;
    // Cap upfront reservation so a damaged header count never over-allocates.
    track.blocks.reserve(std::min<size_t>(blocks, 16384));
    track.blocks_bytes_ = 0;
    track.blocks_counted_ = 0;
    uint32_t last = 0;
    for (uint32_t i = 0; i < blocks; ++i) {
      track.blocks.emplace_back();
      BodyBlock& block = track.blocks.back();
      uint16_t times = 0;
      uint32_t data = 0;
      if (!in->One(&block.layout) || !in->One(&times) || !in->One(&block.low) || !in->One(&data) || block.layout >= layouts ||
          times == 0 || times > kBodyBlock || data > in->left()) {
        return false;
      }
      block.times.resize(times);
      block.data.resize(data);
      if (!in->Bytes(block.times.data(), times * sizeof(uint32_t)) || !in->Bytes(block.data.data(), data)) return false;
      if ((i > 0 && block.times.front() < last) || !BlockHolds(block, track.layouts[block.layout].bones())) return false;
      track.blocks_bytes_ += sizeof(BodyBlock) + block.times.size() * 4 + block.data.size();
      ++track.blocks_counted_;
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

bool TakeV3(std::ifstream* stream, const Header& header, const std::filesystem::path& path, size_t chunk_cache_bytes,
            BodyFile* file) {
  if (header.bytes < sizeof(V3Header) + sizeof(V3Footer)) return false;
  // Peek V3Footer at the end of the file so we can verify the chunk directory offset while streaming sequentially.
  V3Footer peek_footer{};
  stream->seekg(static_cast<std::streamoff>(sizeof(Header) + header.bytes - sizeof(V3Footer)), std::ios::beg);
  if (!stream->read(reinterpret_cast<char*>(&peek_footer), sizeof(V3Footer))) return false;
  if (peek_footer.magic != kV3FooterMagic || peek_footer.chunk_dir_offset < sizeof(V3Header) ||
      peek_footer.chunk_dir_offset + sizeof(uint32_t) + sizeof(V3Footer) > header.bytes) {
    return false;
  }
  stream->seekg(static_cast<std::streamoff>(sizeof(Header)), std::ios::beg);
  if (!*stream) return false;

  In in(stream, header.bytes);
  V3Header v3_hdr{};
  if (!in.One(&v3_hdr) || v3_hdr.track_count > kBodyMostTracks || v3_hdr.blocks_per_chunk == 0 ||
      v3_hdr.blocks_per_chunk > kBodyChunkBlocks || (v3_hdr.flags & ~(kV3FlagHasHeld | kV3FlagHasFaces)) != 0 ||
      v3_hdr.reserved != 0) {
    return false;
  }

  file->tracks.resize(v3_hdr.track_count);
  std::vector<FileBodyChunkPager::TrackMeta> pager_tracks(v3_hdr.track_count);
  std::vector<uint8_t> decomp_ws;
  std::vector<uint8_t> root_stored_buf;
  std::vector<uint8_t> root_raw_buf;

  for (uint32_t ti = 0; ti < v3_hdr.track_count; ++ti) {
    BodyTrack& track = file->tracks[ti];
    FileBodyChunkPager::TrackMeta& tm = pager_tracks[ti];
    uint32_t layouts = 0;
    if (!TakeLayouts(&in, &track, &layouts)) return false;
    tm.layout_bones.resize(layouts);
    for (uint32_t l = 0; l < layouts; ++l) tm.layout_bones[l] = track.layouts[l].bones();

    uint32_t block_count = 0;
    if (!in.Count(&block_count, 0xFFFFFFFFu, 12)) return false;
    track.blocks.reserve(std::min<size_t>(block_count, 16384));
    tm.block_layouts.reserve(std::min<size_t>(block_count, 16384));
    tm.block_time_counts.reserve(std::min<size_t>(block_count, 16384));
    track.blocks_bytes_ = 0;
    track.blocks_counted_ = 0;

    uint32_t last = 0;
    for (uint32_t bi = 0; bi < block_count; ++bi) {
      track.blocks.emplace_back();
      BodyBlock& block = track.blocks.back();
      uint16_t time_count = 0;
      uint32_t first_time = 0;
      if (!in.One(&block.layout) || !in.One(&time_count) || !in.One(&block.low) || !in.One(&first_time) ||
          block.layout >= layouts || time_count == 0 || time_count > kBodyBlock) {
        return false;
      }
      const uint32_t all_bits = time_count >= 32 ? 0xFFFFFFFFu : (1u << time_count) - 1u;
      if ((block.low & ~all_bits) != 0) return false;
      block.times.resize(time_count);
      block.times[0] = first_time;
      uint32_t prev_t = first_time;
      for (uint16_t k = 1; k < time_count; ++k) {
        uint16_t dt = 0;
        if (!in.One(&dt) || dt == 0 || static_cast<double>(dt) / kBodyTicks > kBodyGap ||
            prev_t > 0xFFFFFFFFu - dt) {
          return false;
        }
        prev_t += dt;
        block.times[k] = prev_t;
      }
      if (bi > 0 && block.times.front() < last) return false;
      last = block.times.back();
      tm.block_layouts.push_back(block.layout);
      tm.block_time_counts.push_back(time_count);
      track.blocks_bytes_ += sizeof(BodyBlock) + block.times.size() * 4;
      ++track.blocks_counted_;
    }

    // Inline root summary section for this track.
    uint32_t root_raw_bytes = 0, root_stored_bytes = 0;
    uint8_t root_codec = 0;
    uint8_t pad[3] = {};
    if (!in.One(&root_raw_bytes) || !in.One(&root_stored_bytes) || !in.One(&root_codec) || !in.Bytes(pad, 3) ||
        pad[0] != 0 || pad[1] != 0 || pad[2] != 0 || root_codec > kCodecXpressHuff || root_raw_bytes > kMaxChunkRawBytes ||
        root_stored_bytes > in.left()) {
      return false;
    }
    if (block_count == 0) {
      if (root_raw_bytes != 0 || root_stored_bytes != 0) return false;
    } else {
      root_stored_buf.resize(root_stored_bytes);
      if (!in.Bytes(root_stored_buf.data(), root_stored_bytes)) return false;
      const uint8_t* rp = root_stored_buf.data();
      size_t rp_size = root_stored_buf.size();
      if (root_codec == kCodecXpressHuff) {
        if (!DecompressXpressHuff(root_stored_buf.data(), root_stored_buf.size(), root_raw_bytes, &root_raw_buf, &decomp_ws)) {
          return false;
        }
        rp = root_raw_buf.data();
        rp_size = root_raw_buf.size();
      } else if (root_stored_bytes != root_raw_bytes) {
        return false;
      }
      // Validate and unpack each block's bone-0 + bone-1 prefix into track.root_data.
      track.root_data.reserve(rp_size);
      size_t cursor = 0;
      for (uint32_t bi = 0; bi < block_count; ++bi) {
        if (rp_size - cursor < sizeof(uint32_t)) return false;
        uint32_t prefix_len = 0;
        std::memcpy(&prefix_len, rp + cursor, sizeof(uint32_t));
        cursor += sizeof(uint32_t);
        if (prefix_len == 0 || prefix_len > rp_size - cursor) return false;
        BodyBlock& block = track.blocks[bi];
        const size_t prefix_bones = std::min<size_t>(2, track.layouts[block.layout].bones() + 1);
        if (!BlockPrefixHolds(block.times.size(), rp + cursor, prefix_len, prefix_bones)) return false;
        block.root_offset = static_cast<uint32_t>(track.root_data.size());
        block.root_size = prefix_len;
        track.root_data.insert(track.root_data.end(), rp + cursor, rp + cursor + prefix_len);
        cursor += prefix_len;
      }
      if (cursor != rp_size) return false;
    }
  }

  if (v3_hdr.flags & kV3FlagHasHeld) {
    for (BodyTrack& track : file->tracks) {
      if (!TakeHeld(&in, &track)) return false;
    }
  }

  if (v3_hdr.flags & kV3FlagHasFaces) {
    std::vector<uint8_t> face_stored;
    std::vector<uint8_t> face_raw;
    for (BodyTrack& track : file->tracks) {
      uint32_t raw_bytes = 0, stored_bytes = 0;
      uint8_t codec = 0;
      uint8_t pad[3] = {};
      if (!in.One(&raw_bytes) || !in.One(&stored_bytes) || !in.One(&codec) || !in.Bytes(pad, 3) ||
          pad[0] != 0 || pad[1] != 0 || pad[2] != 0 || codec > kCodecXpressHuff || raw_bytes > kMaxChunkRawBytes ||
          stored_bytes > in.left()) {
        return false;
      }
      if (raw_bytes == 0) {
        if (stored_bytes != 0) return false;
        continue;
      }
      face_stored.resize(stored_bytes);
      if (!in.Bytes(face_stored.data(), stored_bytes)) return false;
      const uint8_t* ptr = face_stored.data();
      size_t sz = face_stored.size();
      if (codec == kCodecXpressHuff) {
        if (!DecompressXpressHuff(face_stored.data(), face_stored.size(), raw_bytes, &face_raw, &decomp_ws)) return false;
        ptr = face_raw.data();
        sz = face_raw.size();
      } else if (stored_bytes != raw_bytes) {
        return false;
      }
      if (!track.face.ReadBinary(ptr, sz)) return false;
    }
  }

  // Stream-hash ChunkDataRegion without storing or decompressing any chunk bytes.
  const uint64_t chunk_data_start = header.bytes - in.left();
  if (chunk_data_start > peek_footer.chunk_dir_offset) return false;
  std::vector<uint8_t> hash_scratch;
  if (!in.SkipAndHash(peek_footer.chunk_dir_offset - chunk_data_start, &hash_scratch)) return false;

  // Parse ChunkDirectory + TrackChunkSpan[] + V3Footer.
  uint32_t total_chunks = 0;
  if (!in.One(&total_chunks) || total_chunks != peek_footer.total_chunks) return false;
  const uint64_t dir_bytes = static_cast<uint64_t>(total_chunks) * sizeof(ChunkDirEntry);
  const uint64_t spans_bytes = static_cast<uint64_t>(v3_hdr.track_count) * sizeof(TrackChunkSpan);
  if (dir_bytes + spans_bytes + sizeof(V3Footer) != in.left()) return false;

  std::vector<ChunkDirEntry> entries(total_chunks);
  if (total_chunks > 0 && !in.Bytes(entries.data(), static_cast<size_t>(dir_bytes))) return false;
  std::vector<TrackChunkSpan> spans(v3_hdr.track_count);
  if (v3_hdr.track_count > 0 && !in.Bytes(spans.data(), static_cast<size_t>(spans_bytes))) return false;
  V3Footer footer{};
  if (!in.One(&footer) || footer.magic != peek_footer.magic || footer.chunk_dir_offset != peek_footer.chunk_dir_offset ||
      footer.total_chunks != peek_footer.total_chunks) {
    return false;
  }
  if (in.left() != 0 || in.sum() != header.sum) return false;

  // Validate ChunkDirectory entries & map each block to its (pager_chunk, pager_slot).
  uint64_t total_uncompressed = 0;
  uint32_t span_cursor = 0;
  for (uint32_t ti = 0; ti < v3_hdr.track_count; ++ti) {
    BodyTrack& track = file->tracks[ti];
    const TrackChunkSpan& sp = spans[ti];
    if (sp.chunk_first != span_cursor || sp.chunk_count > total_chunks - span_cursor) return false;
    span_cursor += sp.chunk_count;
    pager_tracks[ti].chunk_first = sp.chunk_first;
    pager_tracks[ti].chunk_count = sp.chunk_count;

    uint32_t block_cursor = 0;
    size_t track_uncomp = 0;
    for (const BodyBlock& blk : track.blocks) track_uncomp += blk.times.size() * sizeof(uint32_t);
    for (uint32_t ci = 0; ci < sp.chunk_count; ++ci) {
      const ChunkDirEntry& e = entries[sp.chunk_first + ci];
      if (e.first_block != block_cursor || e.block_count == 0 || e.block_count > v3_hdr.blocks_per_chunk ||
          e.block_count > track.blocks.size() - block_cursor || e.codec > kCodecXpressHuff || e.transform > kTransformSoA ||
          e.reserved != 0 || e.stored_bytes == 0 || e.raw_bytes == 0 || e.raw_bytes > kMaxChunkRawBytes ||
          e.data_offset < chunk_data_start || e.stored_bytes > peek_footer.chunk_dir_offset - e.data_offset) {
        return false;
      }
      for (uint8_t slot = 0; slot < e.block_count; ++slot) {
        BodyBlock& blk = track.blocks[block_cursor + slot];
        blk.pager_chunk = ci;
        blk.pager_slot = slot;
      }
      block_cursor += e.block_count;
      track_uncomp += e.raw_bytes;
      total_uncompressed += e.raw_bytes;
      if (total_uncompressed > kBodyMostFile * 2) return false;
    }
    if (block_cursor != track.blocks.size()) return false;
    track.pager_uncompressed_bytes = track_uncomp;
  }
  if (span_cursor != total_chunks) return false;

  auto pager = std::make_shared<FileBodyChunkPager>(path.native(), std::move(pager_tracks), std::move(entries),
                                                    chunk_cache_bytes);
  file->pager = pager;
  for (uint32_t ti = 0; ti < v3_hdr.track_count; ++ti) {
    file->tracks[ti].pager = pager;
    file->tracks[ti].pager_track = ti;
    WorkOut(&file->tracks[ti]);
  }
  SayWhoIsSeenToTheEnd(&file->tracks);
  return true;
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
  if (header.version == 0 || header.header_bytes != sizeof header || header.bytes != size - sizeof header ||
      header.bytes > kBodyMostFile * 2) {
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
  return id.size() == 16 &&
         std::all_of(id.begin(), id.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::string BodyIdOf(const BodyFile& file) {
  Out out(nullptr);
  if (ShouldUseV3(file, BodyFileFormat::Auto)) PutV3(file, &out);
  else PutLegacy(file, &out);
  return IdText(out.sum());
}

std::filesystem::path BodyPathIn(const std::filesystem::path& folder, const std::string& id) {
  return folder / (id + kBodyExtension);
}

bool EncodeBodyFile(const BodyFile& file, EncodedBodyFile* out, std::string* error, BodyFileFormat format) {
  if (!out) return false;
  out->id.clear();
  out->bytes.clear();
  const size_t approx_bytes = std::max(file.bytes(), UncompressedPayloadEstimate(file));
  if (file.tracks.size() > kBodyMostTracks || approx_bytes > kBodyMostFile) {
    if (error) *error = "it has more movement in it than one file can hold";
    return false;
  }
  const bool use_v3 = ShouldUseV3(file, format);
  Header header{};
  std::memcpy(header.magic, kMagic, sizeof kMagic);
  header.version = use_v3 ? kBodyFileVersion : (AnyHeld(file) ? 2u : 1u);
  header.header_bytes = sizeof(Header);

  out->bytes.resize(sizeof(Header));
  Out body(nullptr, &out->bytes);
  const bool ok = use_v3 ? PutV3(file, &body) : PutLegacy(file, &body);
  if (!ok) {
    out->bytes.clear();
    if (error) *error = "it is damaged";
    return false;
  }
  header.bytes = body.bytes();
  header.sum = body.sum();
  std::memcpy(out->bytes.data(), &header, sizeof(Header));
  out->id = IdText(header.sum);
  return true;
}

bool WriteEncodedBodyFile(const std::filesystem::path& folder, const EncodedBodyFile& encoded, std::string* error) {
  if (!IsBodyId(encoded.id) || encoded.bytes.size() < sizeof(Header)) {
    if (error) *error = "it is damaged";
    return false;
  }
  std::error_code code;
  std::filesystem::create_directories(folder, code);
  std::filesystem::path beside = BodyPathIn(folder, encoded.id);
  beside += ".saving";
  bool whole = false;
  {
    std::ofstream out(beside, std::ios::binary | std::ios::trunc);
    if (!out) {
      if (error) *error = "Windows does not let the game write a file there";
      return false;
    }
    out.write(reinterpret_cast<const char*>(encoded.bytes.data()), static_cast<std::streamsize>(encoded.bytes.size()));
    out.close();
    whole = out.good();
  }
  const std::filesystem::path path = BodyPathIn(folder, encoded.id);
  whole = whole && FlushFile(beside.native());
  if (whole) {
    std::filesystem::rename(beside, path, code);
    whole = !code;
  }
  if (!whole) {
    if (error) *error = "Windows did not write all of it";
    std::filesystem::remove(beside, code);
    return false;
  }
  return true;
}

bool WriteBodyFile(const std::filesystem::path& folder, const BodyFile& file, std::string* id, std::string* error) {
  return WriteBodyFile(folder, file, BodyFileFormat::Auto, std::string_view{}, id, error);
}

bool WriteBodyFile(const std::filesystem::path& folder, const BodyFile& file, std::string_view precomputed_id,
                   std::string* id, std::string* error) {
  return WriteBodyFile(folder, file, BodyFileFormat::Auto, precomputed_id, id, error);
}

bool WriteBodyFile(const std::filesystem::path& folder, const BodyFile& file, BodyFileFormat format,
                   std::string_view precomputed_id, std::string* id, std::string* error) {
  const size_t approx_bytes = std::max(file.bytes(), UncompressedPayloadEstimate(file));
  if (file.tracks.size() > kBodyMostTracks || approx_bytes > kBodyMostFile) {
    *error = "it has more movement in it than one file can hold";
    return false;
  }
  std::error_code code;
  std::filesystem::create_directories(folder, code);
  std::filesystem::path beside;
  if (IsBodyId(precomputed_id)) {
    beside = BodyPathIn(folder, std::string(precomputed_id));
    beside += ".saving";
  } else {
    static std::atomic<uint64_t> saving_seq{0};
    beside = folder / (".tmp_" + std::to_string(++saving_seq) + kBodyExtension + ".saving");
  }
  const bool use_v3 = ShouldUseV3(file, format);
  Header header{};
  std::memcpy(header.magic, kMagic, sizeof kMagic);
  header.version = use_v3 ? kBodyFileVersion : (AnyHeld(file) ? 2u : 1u);
  header.header_bytes = sizeof(Header);
  bool whole = false;
  {
    const size_t buf_size = std::clamp<size_t>(approx_bytes + sizeof(Header), 4096, kBodyIoBuffer);
    std::vector<char> io_buf(buf_size);
    std::ofstream out;
    out.rdbuf()->pubsetbuf(io_buf.data(), static_cast<std::streamsize>(io_buf.size()));
    out.open(beside, std::ios::binary | std::ios::trunc);
    if (!out) {
      *error = "Windows does not let the game write a file there";
      return false;
    }
    out.write(reinterpret_cast<const char*>(&header), sizeof header);
    Out body(&out);
    const bool serialized = use_v3 ? PutV3(file, &body) : PutLegacy(file, &body);
    header.bytes = body.bytes();
    header.sum = body.sum();
    if (serialized) {
      out.seekp(0);
      out.write(reinterpret_cast<const char*>(&header), sizeof header);
    }
    out.close();
    whole = serialized && out.good();
  }
  const std::string name = IdText(header.sum);
  const std::filesystem::path path = BodyPathIn(folder, name);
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
  return ReadBodyFile(path, file, kDefaultChunkCacheBytes, error);
}

bool ReadBodyFile(const std::filesystem::path& path, BodyFile* file, size_t chunk_cache_bytes, std::string* error) {
  file->tracks.clear();
  file->pager.reset();
  std::error_code code;
  const uint64_t size = std::filesystem::file_size(path, code);
  if (code) {
    *error = "it is not there or cannot be read";
    return false;
  }
  const size_t buf_size = static_cast<size_t>(std::min<uint64_t>(std::max<uint64_t>(size, 4096), kBodyIoBuffer));
  std::vector<char> io_buf(buf_size);
  std::ifstream in;
  in.rdbuf()->pubsetbuf(io_buf.data(), static_cast<std::streamsize>(io_buf.size()));
  in.open(path, std::ios::binary);
  if (!in) {
    *error = "it is not there or cannot be read";
    return false;
  }
  Header header{};
  if (size < sizeof header || !in.read(reinterpret_cast<char*>(&header), sizeof header)) {
    *error = "it is no file of recorded movement";
    return false;
  }
  if (!GoodHeader(header, size, error)) return false;
  bool ok = false;
  if (header.version <= 2) {
    In body(&in, header.bytes);
    ok = TakeLegacy(&body, header.version, file) && body.sum() == header.sum;
  } else {
    ok = TakeV3(&in, header, path, chunk_cache_bytes, file);
  }
  if (!ok) {
    file->tracks.clear();
    file->pager.reset();
    *error = "it is damaged";
    return false;
  }
  return true;
}

void AddBodyFileFallbackPath(const BodyFile& file, const std::filesystem::path& path) {
  if (file.pager && !path.empty()) file.pager->AddFallbackPath(path.native());
}

bool CheckBodyFile(uint64_t size, const std::function<bool(void* to, size_t count)>& read, std::string* id,
                   std::string* error) {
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
