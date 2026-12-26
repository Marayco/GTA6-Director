// How many pictures are shown for each frame of the game (core/pictures_each.h).

#include "check.h"
#include "core/pictures_each.h"

namespace gta6d {
namespace {

// `ticks` of a game that shows `each` pictures for each frame, `late` more or fewer by turns.
void Play(PicturesEach* count, uint64_t* shown, uint32_t* frame, int ticks, int each, int late = 0) {
  for (int i = 0; i < ticks; ++i) {
    *frame += 1;
    *shown += static_cast<uint64_t>(each + (i % 2 ? late : -late));
    count->Tell(*shown, *frame);
  }
}

void OneForEachFrameIsTheRule() {
  PicturesEach count;
  uint64_t shown = 1000;
  uint32_t frame = 50;
  CHECK(count.Get() == 1);   // not known yet
  Play(&count, &shown, &frame, 100, 1);
  CHECK(count.Get() == 1);
  Play(&count, &shown, &frame, 100, 1, 1);   // none, then two at once
  CHECK(count.Get() == 1);
}

void MadeUpPicturesAreCounted() {
  for (int each = 2; each <= 4; ++each) {
    PicturesEach count;
    uint64_t shown = 0;
    uint32_t frame = 1;
    Play(&count, &shown, &frame, 100, each, 1);
    CHECK(count.Get() == each);
  }
  // Turned on while the game runs, and off again.
  PicturesEach count;
  uint64_t shown = 0;
  uint32_t frame = 1;
  Play(&count, &shown, &frame, 100, 1);
  Play(&count, &shown, &frame, 100, 2);
  CHECK(count.Get() == 2);
  Play(&count, &shown, &frame, 100, 1);
  CHECK(count.Get() == 1);
}

// In a menu pictures are shown and the game's scripts stand; its frames may stand as well.
void AMenuIsNoSuchThing() {
  PicturesEach count;
  uint64_t shown = 0;
  uint32_t frame = 1;
  Play(&count, &shown, &frame, 100, 1);
  shown += 900;
  Play(&count, &shown, &frame, 5, 1);
  CHECK(count.Get() == 1);
  shown += 40;
  Play(&count, &shown, &frame, 40, 1);
  CHECK(count.Get() == 1);
}

// Frames that no script ran in are frames all the same.
void FramesWithoutATickCount() {
  PicturesEach count;
  uint64_t shown = 0;
  uint32_t frame = 1;
  for (int i = 0; i < 100; ++i) {
    frame += 3;
    shown += 3;
    count.Tell(shown, frame);
  }
  CHECK(count.Get() == 1);
}

void WhatIsNotReadIsNotCounted() {
  PicturesEach count;
  uint64_t shown = 0;
  uint32_t frame = 1;
  Play(&count, &shown, &frame, 100, 2);
  for (int i = 0; i < 100; ++i) count.Tell(shown += 2, 0);   // the game's counter could not be read
  CHECK(count.Get() == 1);
  frame = 5;   // and begins again lower
  Play(&count, &shown, &frame, 100, 2);
  CHECK(count.Get() == 2);
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::OneForEachFrameIsTheRule();
  gta6d::MadeUpPicturesAreCounted();
  gta6d::AMenuIsNoSuchThing();
  gta6d::FramesWithoutATickCount();
  gta6d::WhatIsNotReadIsNotCounted();
  return test::Finish("pictures_each_tests");
}
