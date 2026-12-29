#pragma once

// The room a video has on its disk. An MP4 has its index written last, and on a disk that is full by then the whole file plays
// nowhere: hours of work are gone. So the video ends while there is room yet, and what was made of it is finished and kept.
// Nothing here looks at a disk.

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string_view>

namespace gta6d {

inline constexpr uint64_t kDiskSpare = 512ull << 20;       // bytes: with less free a video goes on only where the rest of it fits
inline constexpr double kDiskLooks = 2.0;                  // seconds from one look at it to the next
inline constexpr const char* kDiskNearlyFull = "the disk is nearly full";   // "the disk": trying again is of no use

// Whether so many more bytes of a video fit: they are a guess, which may be a tenth too small, and its index comes after them.
inline bool FitsOnTheDisk(uint64_t available, uint64_t bytes) {
  constexpr uint64_t kIndex = 64ull << 20;   // that, and what is written from one look to the next
  return available >= kIndex && bytes <= (available - kIndex) / 11 * 10;
}
// Whether a video may go on: `available` bytes are free, where that is `known`; one that cannot be asked is taken for large
// enough. `to_come`: what it still writes, about, where that is known: one that just fits is made whole.
inline bool RoomLeft(uint64_t available, bool known, uint64_t to_come = std::numeric_limits<uint64_t>::max()) {
  return !known || available >= kDiskSpare || FitsOnTheDisk(available, to_come);
}
// Whether it may not fit, before it begins: that is said and no more.
inline bool MayNotFit(uint64_t available, bool known, uint64_t bytes) { return known && !FitsOnTheDisk(available, bytes); }

// A video of the render queue that ended early is made from its start again, and what there is of it goes. Not where `why` it ended
// is its disk: that would be so again, so its first part, of so many `pictures`, is kept as that of any other video is. But while
// more scenes are `waiting` for their turn it goes all the same: they are made in the room it leaves, and are whole.
inline bool KeepsItsFirstPart(std::string_view why, int64_t pictures, int waiting) {
  return pictures > 0 && waiting <= 0 && why.find("the disk") != std::string_view::npos;
}

// What so many pictures take on the disk, about: in a video file by its bits a second, as files of their own by their size, of
// which a PNG saves about a half, and a quarter where a channel has 16 bits.
inline uint64_t VideoTakes(int pictures, int fps, uint32_t bits_per_second) {
  return static_cast<uint64_t>(static_cast<double>(std::max(0, pictures)) / std::max(1, fps) * bits_per_second / 8);
}
inline uint64_t FramesTake(int pictures, uint32_t width, uint32_t height, bool deep) {
  return static_cast<uint64_t>(std::max(0, pictures)) * width * height * (deep ? 9 : 3) / 2;
}

}  // namespace gta6d
