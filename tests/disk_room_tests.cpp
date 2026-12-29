// The room a video has on its disk (core/disk_room.h): it ends while there is enough left to finish its file.

#include "check.h"
#include "core/disk_room.h"

using namespace gta6d;

namespace {

constexpr uint64_t kMB = 1ull << 20, kGB = 1ull << 30;

void AVideoEndsBeforeTheDiskIsFull() {
  CHECK(RoomLeft(512 * kMB, true) && RoomLeft(300 * kGB, true));
  CHECK(!RoomLeft(512 * kMB - 1, true) && !RoomLeft(0, true));
  CHECK(RoomLeft(0, false));   // a disk that does not say it
  // 50 million bits a second onto a disk that is filling up, looked at every two seconds: there is always room to finish.
  uint64_t free = 2 * kGB;
  int looks = 0;
  for (; looks < 200 && RoomLeft(free, true, 100 * kGB); ++looks) free -= VideoTakes(120, 60, 50000000);
  CHECK(looks > 100 && looks < 200 && free > 400 * kMB && free < kDiskSpare);
}

// Five seconds of video on a stick with 400 MB: it fits many times.
void AShortOneIsNotGivenUp() {
  CHECK(RoomLeft(400 * kMB, true, VideoTakes(300, 60, 50000000)));
  CHECK(!RoomLeft(400 * kMB, true, 200 * kMB) && !RoomLeft(400 * kMB, true, 390 * kMB));
  CHECK(!RoomLeft(60 * kMB, true, 0));
}

void ItIsSaidBeforeItBegins() {
  const uint64_t ten_minutes = VideoTakes(36000, 60, 50000000);
  CHECK(ten_minutes == 3750000000ull);
  CHECK(!MayNotFit(4 * kGB, true, ten_minutes) && MayNotFit(4 * kGB, true, ten_minutes + 100 * kMB) && MayNotFit(3 * kGB, true, ten_minutes));
  CHECK(!MayNotFit(kGB, false, ten_minutes));
  CHECK(!MayNotFit(400 * kMB, true, 31 * kMB) && MayNotFit(400 * kMB, true, 300 * kMB));
  // Pictures of their own take more: a minute in 4K.
  CHECK(FramesTake(3600, 3840, 2160, false) > 40 * kGB && FramesTake(3600, 3840, 2160, true) > 120 * kGB);
  CHECK(VideoTakes(-1, 0, 100) == 0 && FramesTake(-1, 10, 10, true) == 0);
}

}  // namespace

int main() {
  AVideoEndsBeforeTheDiskIsFull();
  AShortOneIsNotGivenUp();
  ItIsSaidBeforeItBegins();
  return test::Finish("disk_room_tests");
}
