// core/interface_layer: which draw is the game's interface, from what happens to the window's picture.

#include <cmath>
#include <initializer_list>
#include <vector>

#include "check.h"
#include "core/interface_layer.h"
#include "core/tequila_screen.h"

using namespace gta6d;

namespace {

constexpr uint64_t kScene = 0x100, kInterface = 0x200, kOverlay = 0x300, kOther = 0x400;

// One frame as the runner makes it: the scene copied or drawn, then the interface. True when the interface was left out.
bool Frame(LayerFinder* finder, bool copied, bool hide, uint64_t interface_draw = kInterface) {
  if (copied) finder->Copied();
  else CHECK(!finder->Draw(kScene, 2, hide));
  const bool out = finder->Draw(interface_draw, 2, hide);
  finder->FrameDone();
  return out;
}

void Learn(LayerFinder* finder, bool copied = true) {
  for (int i = 0; i < LayerFinder::kFramesToKnow; ++i) CHECK(!Frame(finder, copied, true));
}

void TestItIsKnownAfterAWhile() {
  for (const bool copied : {true, false}) {
    LayerFinder finder;
    for (int i = 0; i < LayerFinder::kFramesToKnow; ++i) {
      CHECK(!finder.knows());
      CHECK(!Frame(&finder, copied, true));   // not known yet: nothing is left out
    }
    CHECK(finder.knows() && finder.pipeline() == kInterface);
    CHECK(finder.counts().copied == copied);
    CHECK(Frame(&finder, copied, true));
    CHECK(!Frame(&finder, copied, false));
    CHECK(finder.counts().left_out == 1 && finder.counts().one == finder.counts().frames);
  }
}

void TestTheSceneIsNeverLeftOut() {
  // The scene drawn with the very pipeline the interface is drawn with.
  LayerFinder finder;
  for (int i = 0; i < 40; ++i) {
    CHECK(!finder.Draw(kInterface, 2, true));
    const bool out = finder.Draw(kInterface, 2, true);
    CHECK(out == (i >= LayerFinder::kFramesToKnow));
    finder.FrameDone();
  }
  // One layer only (a menu): it is the picture.
  CHECK(!finder.Draw(kInterface, 2, true));
  finder.FrameDone();
  CHECK(finder.knows() && finder.counts().none == 1);
}

void TestTheRunnersOverlay() {
  LayerFinder finder;
  for (int i = 0; i < 40; ++i) {
    finder.Copied();
    const bool out = finder.Draw(kInterface, 3, true);
    CHECK(out == (i >= LayerFinder::kFramesToKnow));
    CHECK(!finder.Draw(kOverlay, 4, true));
    finder.FrameDone();
  }
  CHECK(finder.pipeline() == kInterface);
  // Alone over the scene it is not taken for the interface.
  LayerFinder alone;
  for (int i = 0; i < 40; ++i) {
    alone.Copied();
    CHECK(!alone.Draw(kOverlay, 4, true));
    alone.FrameDone();
  }
  CHECK(!alone.knows() && alone.counts().none == 40);
}

void TestTwoLayers() {
  LayerFinder finder;
  for (int i = 0; i < 100; ++i) {
    finder.Copied();
    CHECK(!finder.Draw(kInterface, 2, true));
    CHECK(!finder.Draw(kOther, 2, true));
    finder.FrameDone();
  }
  CHECK(!finder.knows() && finder.counts().more == 100);
  // The second goes: then it is known, and stays known when that comes back.
  Learn(&finder);
  CHECK(finder.knows());
  finder.Copied();
  CHECK(finder.Draw(kInterface, 2, true) && !finder.Draw(kOther, 2, true));
  finder.FrameDone();
  CHECK(finder.knows());
}

void TestTwoAlike() {
  LayerFinder finder;
  Learn(&finder);
  finder.Copied();
  CHECK(finder.Draw(kInterface, 2, true));
  CHECK(!finder.Draw(kInterface, 2, true));   // one at most
  finder.FrameDone();
  CHECK(!finder.knows() && finder.counts().forgot == 1);
  CHECK(!Frame(&finder, true, true));
}

void TestAnotherTakesItsPlace() {
  // The window's pictures made anew: the interface is drawn with another pipeline from then on.
  LayerFinder finder;
  Learn(&finder);
  for (int i = 0; i < LayerFinder::kFramesToKnow; ++i) {
    CHECK(finder.pipeline() == kInterface);
    CHECK(!Frame(&finder, true, true, kOther));
  }
  CHECK(finder.knows() && finder.pipeline() == kOther && Frame(&finder, true, true, kOther));
  finder.Forget();
  CHECK(!finder.knows() && finder.pipeline() == 0 && !Frame(&finder, true, true, kOther));
}

void TestFramesWithoutIt() {
  LayerFinder finder;
  for (int i = 0; i < LayerFinder::kFramesToKnow * 2; ++i) {
    finder.Copied();
    if (i % 2) CHECK(!finder.Draw(kInterface, -1, true));
    finder.FrameDone();
  }
  CHECK(finder.knows());
  finder.FrameDone();   // a frame nothing was seen of
  CHECK(finder.knows());
  // Draws in turn, each another: none is known.
  LayerFinder turns;
  for (int i = 0; i < 200; ++i) CHECK(!Frame(&turns, true, true, i % 2 ? kInterface : kOther));
  CHECK(!turns.knows());
}

void TestThePictureStays() {
  CHECK(StillThePicture(0.4f, 0.39f) && StillThePicture(0.4f, 0.45f));
  CHECK(!StillThePicture(0.4f, 0.0f) && !StillThePicture(0.4f, 0.1f));
  CHECK(!ClearlyBright(0.02f) && ClearlyBright(0.1f));
  CHECK(StillThePicture(0.004f, 0.0f) && !BrightEnough(0.004f) && BrightEnough(0.4f));   // let through, and nothing shown
  CHECK(!StillThePicture(NAN, 0.3f) && !StillThePicture(0.3f, NAN));
}

void TestTheScriptsStand() {
  ScriptsStand scripts;
  uint64_t ticks = 7;
  for (int i = 0; i < 20; ++i) CHECK(!scripts.Frame(++ticks, 16));
  // One frame that took 1.4 s: its picture comes that long after its scripts ran.
  CHECK(!scripts.Frame(++ticks, 1400));
  CHECK(!scripts.Frame(++ticks, 16));
  // Several pictures between two ticks, none of them late.
  for (int i = 0; i < 20; ++i) CHECK(!scripts.Frame(ticks, 16 * i));
  // The pause menu, 30 pictures a second: shown at 1 s, long before a notice is looked for.
  ++ticks;
  double shown = -1;
  for (int i = 0; i < 60 && shown < 0; ++i) {
    if (scripts.Frame(ticks, i * 1000.0 / 30)) shown = i * 1000.0 / 30;
  }
  CHECK(shown >= 1000 && shown < 1050);
  CHECK(scripts.Frame(ticks, 5000));
  CHECK(!scripts.Frame(++ticks, 16));   // and hidden again with the first tick
  ScriptsStand early;                   // before the scripts ran at all
  for (int i = 0; i < 20; ++i) CHECK(!early.Frame(0, -1));
}

// Which way the interface is left out: by the runner's draw that lays it over the scene, or by the game's own.
void TestTheWayItIsLeftOut() {
  constexpr uint64_t kLong = kPresentsToKnow;
  const HideWay kAll[] = {HideWay::None, HideWay::Layer, HideWay::Drawing};
  const auto unknown = [](uint64_t in_vain, bool drawing, HideWay now = HideWay::None, bool exports = false) {
    HideWays is;
    is.in_vain = in_vain;
    is.drawing = drawing;
    is.now = now;
    is.exports = exports;
    return ChooseHideWay(is);
  };
  const auto known = [](bool drawing, HideWay now = HideWay::None, bool exports = false, bool layer_proven = false,
                        bool drawing_proven = false) {
    HideWays is;
    is.layer_known = true;
    is.layer_proven = layer_proven;
    is.drawing = drawing;
    is.drawing_proven = drawing_proven;
    is.now = now;
    is.exports = exports;
    return ChooseHideWay(is);
  };
  // The game's own draw may not be left out, or there is none: the layer, or nothing, as ever.
  for (const HideWay now : kAll) {
    for (const bool exports : {false, true}) {
      CHECK(known(false, now, exports) == HideWay::Layer && known(false, now, exports, false, true) == HideWay::Layer);
      CHECK(unknown(0, false, now, exports) == HideWay::None && unknown(kLong * 10, false, now, exports) == HideWay::None);
    }
  }
  // It may: not before the layer was looked for long enough, and not begun where that is known.
  CHECK(unknown(0, true) == HideWay::None && unknown(kLong - 1, true) == HideWay::None && unknown(kLong, true) == HideWay::Drawing);
  CHECK(unknown(1, true, HideWay::Layer) == HideWay::None);
  for (const HideWay now : {HideWay::None, HideWay::Layer}) {
    for (const bool proven : {false, true}) CHECK(known(true, now, false, proven, true) == HideWay::Layer);
  }
  // The layer known at last. What is hidden stays hidden: the way that is proven is kept until the layer's is as well.
  CHECK(known(true, HideWay::Drawing, false, false, true) == HideWay::Drawing);
  CHECK(known(true, HideWay::Drawing, false, true, true) == HideWay::Layer);
  CHECK(known(true, HideWay::Drawing, false, false, false) == HideWay::Layer);   // nothing was hidden for certain
  // And lost again meanwhile, so that it was looked for only now: it goes on.
  CHECK(unknown(1, true, HideWay::Drawing) == HideWay::Drawing);
  // While pictures are made: the game's own draw to the end where they began with it, whatever becomes known ...
  for (const bool proven : {false, true}) {
    CHECK(known(true, HideWay::Drawing, true, proven, true) == HideWay::Drawing);
    CHECK(known(true, HideWay::Drawing, true, true, proven) == HideWay::Drawing);
    CHECK(known(true, HideWay::Layer, true, proven, true) == HideWay::Layer);
  }
  CHECK(unknown(1, true, HideWay::Drawing, true) == HideWay::Drawing);
  // ... and never begun in the middle: a layer that is lost comes back, or the rest of them have the interface.
  CHECK(unknown(1, true, HideWay::Layer, true) == HideWay::None);
  CHECK(unknown(kLong * 10, true, HideWay::None, true) == HideWay::None);
  CHECK(unknown(kLong * 10, true, HideWay::Layer, true) == HideWay::None);
  CHECK(known(true, HideWay::None, true) == HideWay::Layer);
  // Long enough for any layer there is: the finder knows it well before, also with three pictures made to each frame.
  CHECK(kPresentsToKnow > static_cast<uint64_t>(LayerFinder::kFramesToKnow) * 4);
}

// A game that hands over one picture: nothing is laid over the scene, and the way is its own draw, from the 600th present on.
void TestOnePictureOnly() {
  LayerFinder finder;
  HideWays is;
  is.drawing = true;
  uint64_t first = 0;
  const auto frame = [&](bool two) {
    if (two) {
      Frame(&finder, true, false);
    } else {
      finder.Copied();
      finder.FrameDone();
    }
    is.layer_known = finder.knows();
    is.in_vain = is.layer_known ? 0 : is.in_vain + 1;
    is.now = ChooseHideWay(is);
  };
  for (uint64_t present = 1; present <= 1000; ++present) {
    frame(false);
    if (is.now == HideWay::Drawing && !first) first = present;
  }
  CHECK(first == kPresentsToKnow && finder.counts().none == 1000);
  // Something is drawn like a layer from now on: the interface that is seen to be gone stays away, whatever that is.
  is.drawing_proven = true;
  for (int i = 0; i < LayerFinder::kFramesToKnow * 2; ++i) {
    frame(true);
    CHECK(is.now == HideWay::Drawing);
  }
  CHECK(finder.knows());
  // Its host hands over two: the game does not lay it over the scene itself any more, and the layer is what is left.
  is.drawing = false;
  frame(true);
  CHECK(is.now == HideWay::Layer);
}

// What goes with the interface, told in small parts of three pictures.
void TestWhatWentWithIt() {
  constexpr uint32_t kWidth = 324, kHeight = 180;   // neither ends with a whole part
  using Picture = std::vector<uint8_t>;
  const auto scene = [&](int moved) {
    Picture out(kWidth * kHeight * 3);
    for (uint32_t y = 0; y < kHeight; ++y) {
      for (uint32_t x = 0; x < kWidth; ++x) {
        for (int c = 0; c < 3; ++c) out[(y * kWidth + x) * 3 + c] = static_cast<uint8_t>(40 + (((x + moved) / 20 + y / 20) % 2) * 60);
      }
    }
    return out;
  };
  // Letters: every third column, white.
  const auto sign = [&](Picture picture, uint32_t left, uint32_t top, uint32_t width, uint32_t height) {
    for (uint32_t y = top; y < top + height; ++y) {
      for (uint32_t x = left; x < left + width; x += 3) {
        for (int c = 0; c < 3; ++c) picture[(y * kWidth + x) * 3 + c] = 255;
      }
    }
    return picture;
  };
  const auto parts = [&](const Picture& picture) { return InParts(picture.data(), kWidth, kHeight); };
  const PictureParts bare = parts(scene(0)), counter = parts(sign(scene(0), 240, 8, 80, 20));
  CHECK(bare.light.size() == 21u * 12u && bare.width == kWidth && bare.height == kHeight);
  const Picture white(kWidth * kHeight * 3, 255);
  for (const float one : parts(white).light) CHECK(one > 0.999f && one < 1.001f);

  // The money counter goes and comes back: seen, and only where it is.
  const WhatWent gone = Went(counter, bare, counter);
  CHECK(gone.stood() && gone.seen() && gone.parts == 252 && gone.alike == 252 && gone.went >= 8 && gone.went <= 12);
  // Left out by the plugin's word alone, and still in the picture: not seen. Nor when none was up.
  CHECK(Went(counter, counter, counter).stood() && !Went(counter, counter, counter).seen() && Went(counter, counter, counter).went == 0);
  CHECK(!Went(bare, bare, bare).seen());
  // Gone by itself meanwhile, as a message is after its time: it did not come back, so it does not count.
  CHECK(Went(counter, bare, bare).went == 0 && !Went(counter, bare, bare).seen());
  // One lamp that flickered.
  const PictureParts lamp = parts(sign(scene(0), 100, 100, 6, 6));
  CHECK(Went(bare, lamp, bare).went <= 1 && !Went(bare, lamp, bare).seen());
  // The whole picture moves: whatever is another says nothing.
  const WhatWent moving = Went(parts(scene(0)), parts(scene(7)), parts(scene(14)));
  CHECK(!moving.stood() && !moving.seen());
  // A picture of another size, or none, cannot be compared.
  const PictureParts other = InParts(white.data(), kWidth / 2, kHeight);
  CHECK(Went(counter, other, counter).parts == 0 && !Went(counter, other, counter).stood());
  CHECK(Went(counter, bare, PictureParts()).parts == 0);
  CHECK(!Went(PictureParts(), PictureParts(), PictureParts()).stood());
}

// A layer between the runner and the window: the frames are put together in its pictures, and only copies reach the window.
void TestThePicturesBehind() {
  const int own[3] = {}, scene = 0;
  PicturesBehind behind;
  CHECK(!behind.found() && behind.looks() && behind.count() == 0 && !behind.Has(nullptr));
  // What is copied alone is not one of them: a scene of the runner's own is copied into the window's picture too.
  for (int i = 0; i < 10; ++i) {
    behind.WindowFilled();
    behind.CopiedToWindow(&scene);
  }
  CHECK(behind.Has(&scene) && !behind.found());
  behind.HandedOver(&own[0]);   // never copied to the window: another window's, say
  CHECK(!behind.found());
  int copies = 0;
  while (behind.looks() && copies < 1000) {
    const int* one = &own[copies++ % 3];
    behind.HandedOver(one);
    behind.WindowFilled();
    behind.CopiedToWindow(one);
  }
  CHECK(behind.found() && copies >= PicturesBehind::kEnough && copies < 1000);
  CHECK(behind.Has(&own[0]) && behind.Has(&own[1]) && behind.Has(&own[2]) && behind.count() == 4);
  int told = 0;
  behind.Each([&](const void* one) { told += one ? 1 : 0; });
  CHECK(told == 4);
  // Made anew by that layer without a change of the window's: none is handed over any more, and they are looked for again.
  for (int i = 0; i + 1 < PicturesBehind::kLost; ++i) behind.WindowFilled();
  CHECK(behind.found());
  behind.WindowFilled();
  CHECK(!behind.found() && behind.looks() && behind.count() == 0);
  // Several of the window's for each of the runner's, as with frames made in between: they are not lost.
  behind.CopiedToWindow(&own[0]);
  for (int i = 0; i < 500; ++i) {
    if (i % 4 == 0) behind.HandedOver(&own[0]);
    behind.WindowFilled();
  }
  CHECK(behind.found());
  // More than are kept: the oldest go.
  int many[PicturesBehind::kMost + 1] = {};
  PicturesBehind full;
  for (const int& one : many) full.CopiedToWindow(&one);
  CHECK(!full.Has(&many[0]) && full.Has(&many[PicturesBehind::kMost]) && full.count() == PicturesBehind::kMost);
}

}  // namespace

int main() {
  uint32_t screen[23] = {4, 5, 0x45, 0, 0x44F00000, 0x44870000};  // 1920 x 1080
  CHECK(TequilaScreenFlags(screen, 23, 0, 0) == 0x45);
  CHECK(!TequilaScreenFlags(screen, 22, 0, 0));
  CHECK(!TequilaScreenFlags(screen, 23, 1, 0));
  CHECK(!TequilaScreenFlags(screen, 23, 0, 1));
  screen[2] = 0x44;
  CHECK(!TequilaScreenFlags(screen, 23, 0, 0));
  screen[2] = 1;
  screen[1] = 8;
  CHECK(!TequilaScreenFlags(screen, 23, 0, 0));
  screen[1] = 5;
  screen[4] = 0;
  CHECK(!TequilaScreenFlags(screen, 23, 0, 0));
  TestItIsKnownAfterAWhile();
  TestTheSceneIsNeverLeftOut();
  TestTheRunnersOverlay();
  TestTwoLayers();
  TestTwoAlike();
  TestAnotherTakesItsPlace();
  TestFramesWithoutIt();
  TestThePictureStays();
  TestTheScriptsStand();
  TestTheWayItIsLeftOut();
  TestOnePictureOnly();
  TestWhatWentWithIt();
  TestThePicturesBehind();
  return test::Finish("interface_layer_tests");
}
