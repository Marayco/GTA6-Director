#pragma once

// The bodies of one recording as a file of their own, beside the films that play them: too much for the film itself. A
// file never changes once it is written, and its name is made of what is in it, so any number of films and copies of
// films can share it. It says its version, its size and a sum over its bytes, and nothing in it is trusted unread.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/body_track.h"

namespace gta6d {

// 1: uncompressed tracks only (no held spans).
// 2: what they held comes after the tracks. The guns on their backs are among what they held (core/back_guns.h WithBackGuns).
// 3: compressed 4-block random-access chunks (SoA + XPRESS_HUFF via ntdll) with resident root summaries and demand-paged LRU cache.
//    Tiny files (< kBodyFileV3MinBytes raw block payload) stay v1/v2.
inline constexpr uint32_t kBodyFileVersion = 3;
inline constexpr size_t kBodyMostTracks = 96;
inline constexpr uint64_t kBodyMostFile = 512ull * 1024 * 1024;   // bytes, in memory as on the disk
inline constexpr size_t kBodyFileV3MinBytes = 4096;
inline constexpr size_t kDefaultChunkCacheBytes = 24ull * 1024 * 1024;   // 24 MB bounded LRU chunk cache
inline constexpr char kBodyExtension[] = ".g6move";

enum class BodyFileFormat { Auto, LegacyV1V2, V3 };

struct BodyFile {
  std::vector<BodyTrack> tracks;
  std::shared_ptr<BodyChunkPager> pager;   // non-null when demand-paged from a v3 file on disk
  size_t bytes() const;
};

// Pre-serialized body file image (lets BodyStore::Keep hash and write a v3 file with a single compression pass).
struct EncodedBodyFile {
  std::string id;
  std::vector<uint8_t> bytes;
};

// 16 digits of 0-9 and a-f: a file's name without its extension, as a film keeps it.
bool IsBodyId(std::string_view id);
std::string BodyIdOf(const BodyFile& file);
std::filesystem::path BodyPathIn(const std::filesystem::path& folder, const std::string& id);

// Writes it into the folder (made when it is not there) under its own name, whole or not at all.
bool WriteBodyFile(const std::filesystem::path& folder, const BodyFile& file, std::string* id, std::string* error);
bool WriteBodyFile(const std::filesystem::path& folder, const BodyFile& file, std::string_view precomputed_id, std::string* id, std::string* error);
bool WriteBodyFile(const std::filesystem::path& folder, const BodyFile& file, BodyFileFormat format, std::string_view precomputed_id,
                   std::string* id, std::string* error);

bool EncodeBodyFile(const BodyFile& file, EncodedBodyFile* out, std::string* error, BodyFileFormat format = BodyFileFormat::Auto);
bool WriteEncodedBodyFile(const std::filesystem::path& folder, const EncodedBodyFile& encoded, std::string* error);

bool ReadBodyFile(const std::filesystem::path& path, BodyFile* file, std::string* error);
bool ReadBodyFile(const std::filesystem::path& path, BodyFile* file, size_t chunk_cache_bytes, std::string* error);
// Registers an additional disk path (e.g. Movement work folder) for a demand-paged v3 file.
void AddBodyFileFallbackPath(const BodyFile& file, const std::filesystem::path& path);

// Whether `size` bytes that `read` gives in order have the header of such a file and are those it was written with. Nothing is
// made of them, so what they say of themselves is still only believed by ReadBodyFile. `id`: the name a file with these bytes
// has. False with `error` empty when `read` did not go on.
bool CheckBodyFile(uint64_t size, const std::function<bool(void* to, size_t count)>& read, std::string* id, std::string* error);

}  // namespace gta6d
