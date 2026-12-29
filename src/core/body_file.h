#pragma once

// The bodies of one recording as a file of their own, beside the films that play them: too much for the film itself. A
// file never changes once it is written, and its name is made of what is in it, so any number of films and copies of
// films can share it. It says its version, its size and a sum over its bytes, and nothing in it is trusted unread.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/body_track.h"

namespace gta6d {

// 2: what they held comes after the tracks. One in which nobody held anything is written as 1.
// The guns on their backs are among what they held (core/back_guns.h WithBackGuns).
inline constexpr uint32_t kBodyFileVersion = 2;
inline constexpr size_t kBodyMostTracks = 64;
inline constexpr uint64_t kBodyMostFile = 512ull * 1024 * 1024;   // bytes, in memory as on the disk
inline constexpr char kBodyExtension[] = ".g6move";

struct BodyFile {
  std::vector<BodyTrack> tracks;
  size_t bytes() const;
};

// 16 digits of 0-9 and a-f: a file's name without its extension, as a film keeps it.
bool IsBodyId(std::string_view id);
std::string BodyIdOf(const BodyFile& file);
std::filesystem::path BodyPathIn(const std::filesystem::path& folder, const std::string& id);

// Writes it into the folder (made when it is not there) under its own name, whole or not at all.
bool WriteBodyFile(const std::filesystem::path& folder, const BodyFile& file, std::string* id, std::string* error);
bool ReadBodyFile(const std::filesystem::path& path, BodyFile* file, std::string* error);
// Whether `size` bytes that `read` gives in order have the header of such a file and are those it was written with. Nothing is
// made of them, so what they say of themselves is still only believed by ReadBodyFile. `id`: the name a file with these bytes
// has. False with `error` empty when `read` did not go on.
bool CheckBodyFile(uint64_t size, const std::function<bool(void* to, size_t count)>& read, std::string* id, std::string* error);

}  // namespace gta6d
