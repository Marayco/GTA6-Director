// The room a video has on its disk (core/disk_room.h): it ends while there is enough left to finish its file.

#include <string>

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
  CHECK(RoomLeft(400 * kMB, true, 200 * kMB) && !RoomLeft(400 * kMB, true, 310 * kMB) && !RoomLeft(400 * kMB, true, 390 * kMB));
  CHECK(!RoomLeft(60 * kMB, true, 0));
}

// Ten minutes at 50 million bits a second, `spare` bytes more than they take free as they begin, and an encoder that writes `more`
// times what it was asked for. How many of its pictures are made, and what is free then.
int Made(uint64_t spare, double more, uint64_t* free) {
  constexpr int kPictures = 36000, kALook = 120;
  *free = VideoTakes(kPictures, 60, 50000000) + spare;
  int made = 0;
  for (; made < kPictures && RoomLeft(*free, true, VideoTakes(kPictures - made, 60, 50000000)); made += kALook) {
    *free -= static_cast<uint64_t>(static_cast<double>(VideoTakes(kALook, 60, 50000000)) * more);
  }
  return made;
}

void OneThatJustFitsIsMadeWhole() {
  uint64_t free = 0;
  CHECK(Made(200 * kMB, 1, &free) == 36000 && free > 190 * kMB);
  CHECK(Made(250000000, 1, &free) == 36000);   // 4.0 GB free for 3.75
  CHECK(Made(110 * kMB, 1, &free) == 36000);
  // One that would not fit, or whose guess was too small, ends while its file can be finished.
  CHECK(Made(20 * kMB, 1, &free) < 36000 && free > 60 * kMB);
  for (const double more : {1.1, 1.3, 2.0}) CHECK(Made(200 * kMB, more, &free) < 36000 && free > 40 * kMB);
}

void ItIsSaidBeforeItBegins() {
  const uint64_t ten_minutes = VideoTakes(36000, 60, 50000000);
  CHECK(ten_minutes == 3750000000ull);
  CHECK(!MayNotFit(4 * kGB, true, ten_minutes) && MayNotFit(4 * kGB, true, ten_minutes + 100 * kMB) && MayNotFit(3 * kGB, true, ten_minutes));
  CHECK(!MayNotFit(kGB, false, ten_minutes));
  CHECK(!MayNotFit(400 * kMB, true, 300 * kMB) && MayNotFit(400 * kMB, true, 310 * kMB));
  // Pictures of their own take more: a minute in 4K.
  CHECK(FramesTake(3600, 3840, 2160, false) > 40 * kGB && FramesTake(3600, 3840, 2160, true) > 120 * kGB);
  CHECK(VideoTakes(-1, 0, 100) == 0 && FramesTake(-1, 10, 10, true) == 0);
}

// The render queue: a scene that ended for its disk is not tried again, and its first part stays.
void AQueueKeepsWhatItHasOfTheLastOne() {
  const std::string full = std::string("The video stopped at frame 900 of 36000: ") + kDiskNearlyFull + ".";
  CHECK(KeepsItsFirstPart(full, 900, 0));
  CHECK(!KeepsItsFirstPart(full, 900, 2));   // the two after it may fit without it
  CHECK(!KeepsItsFirstPart(full, 0, 0));
  CHECK(!KeepsItsFirstPart("The video stopped at frame 900 of 36000: the free camera was left.", 900, 0));   // it is made again
  CHECK(!KeepsItsFirstPart("", 900, 0));     // the person stopped it
}

}  // namespace

int main() {
  AVideoEndsBeforeTheDiskIsFull();
  AShortOneIsNotGivenUp();
  OneThatJustFitsIsMadeWhole();
  ItIsSaidBeforeItBegins();
  AQueueKeepsWhatItHasOfTheLastOne();
  return test::Finish("disk_room_tests");
}
