#pragma once

// The person's own videos for the screens of props (Item::screen_movie): Bink 2 files in the Screens folder of
// Documents\GTA6 Director. The game plays one from memory and is told no length, so a file that ends early would have it
// read past the end. Each is therefore looked at as a whole before the game gets it. Nothing here touches the game.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace gta6d {

inline constexpr char kScreensFolder[] = "Screens";
inline constexpr size_t kMostScreenVideoBytes = 128u * 1024 * 1024;      // of one file
inline constexpr size_t kMostScreenVideosBytes = 256u * 1024 * 1024;     // of all in memory at once
// Zeros after the file's own bytes, for a decoder that reads ahead.
inline constexpr size_t kScreenVideoPadding = 64u * 1024;

struct ScreenVideoFile {
  char revision = 0;   // the letter after "KB2"
  uint32_t frames = 0, width = 0, height = 0;
  bool table = false;  // its table of frames was found and is sound
};

// Whether these are the bytes of a whole Bink 2 file; else false with the reason. The table of frames is in a known place up
// to revision k. In a later one it is looked for close behind, and a file it is not found in goes by its header alone.
bool WholeScreenVideo(const uint8_t* bytes, size_t size, ScreenVideoFile* file, std::string* why);

using ScreenVideoBytes = std::shared_ptr<const std::vector<uint8_t>>;
// The file called `name` in the Screens folder of the first of `homes` that has it, with the padding after it. Null with
// the reason. `room` is how much memory there is for it. Can throw when there is less than that.
ScreenVideoBytes ReadScreenVideo(const std::vector<std::string>& homes, const std::string& name, uint64_t room,
                                 ScreenVideoFile* file, std::string* why);

// The names of the .bk2 files in the Screens folder of `home`, in order; one whose name cannot be written is left out.
// Never throws.
std::vector<std::string> ScreenVideosIn(const std::string& home);

}  // namespace gta6d
