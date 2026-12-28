// core/interface_layer: which draw is the game's interface, from what happens to the window's picture.

#include <cmath>
#include <initializer_list>

#include "check.h"
#include "core/interface_layer.h"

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
  TestItIsKnownAfterAWhile();
  TestTheSceneIsNeverLeftOut();
  TestTheRunnersOverlay();
  TestTwoLayers();
  TestTwoAlike();
  TestAnotherTakesItsPlace();
  TestFramesWithoutIt();
  TestThePictureStays();
  TestTheScriptsStand();
  TestThePicturesBehind();
  return test::Finish("interface_layer_tests");
}
