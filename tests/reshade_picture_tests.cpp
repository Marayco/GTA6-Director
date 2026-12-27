// core/reshade_picture.h: what is in a picture, from ReShade's events before its present call.

#include "check.h"
#include "core/reshade_picture.h"

using namespace gta6d;

namespace {

using Frame = ReShadePicture::Frame;
constexpr uint64_t kStep = 16;

// One picture with its effects on, and its menu and texts over them.
Frame With(ReShadePicture* its, uint64_t now, bool copied = true, bool wanted = true) {
  its->Drew();
  its->Finished(copied, wanted);
  its->Ended();
  return its->Presented(now);
}

Frame Without(ReShadePicture* its, uint64_t now) {
  its->Ended();
  return its->Presented(now);
}

bool Nothing(const Frame& frame) { return !frame.tells && !frame.menu && !frame.effects && !frame.copied && !frame.waits && !frame.uncopied && !frame.gave_up; }

void TestNoEvents() {
  ReShadePicture its;
  for (uint64_t now = 0; now < 5000; now += kStep) CHECK(Nothing(its.Presented(now)));
}

void TestEffectsAreSeen() {
  ReShadePicture its;
  const Frame frame = With(&its, 5000);
  CHECK(frame.tells && frame.effects && frame.copied && !frame.waits && !frame.menu);
  // A picture of somebody else's in between has none of it, and the state goes on.
  const Frame between = its.Presented(5008);
  CHECK(between.tells && between.effects && !between.copied && !between.waits);
  // Finished with no technique ticked.
  ReShadePicture idle;
  idle.Finished(true, true);
  idle.Ended();
  const Frame none = idle.Presented(5000);
  CHECK(none.tells && !none.effects && none.copied && !none.waits);
}

void TestLoadingIsWaitedFor() {
  ReShadePicture its;
  // On from the start without effects: nothing says that any come.
  CHECK(!Without(&its, 0).waits);
  With(&its, kStep);
  uint64_t now = 2 * kStep;
  for (; now < 3000; now += kStep) {
    const Frame frame = Without(&its, now);
    CHECK(frame.waits && frame.effects && !frame.copied);
  }
  const Frame back = With(&its, now);
  CHECK(!back.waits && back.effects && back.copied);
}

void TestLoadingIsNotWaitedForForever() {
  ReShadePicture its;
  With(&its, 0);
  uint64_t now = kStep;
  while (Without(&its, now).waits && now < 100000) now += kStep;
  CHECK(now >= ReShadePicture::kLoadMs && now <= ReShadePicture::kLoadMs + 2 * kStep);
  CHECK(!Without(&its, now + kStep).waits);
  CHECK(!Without(&its, now + 2 * kStep).effects);
  // They come after all, and are waited for the next time.
  now += 5000;
  With(&its, now);
  CHECK(Without(&its, now + kStep).waits);
}

void TestSwitchedOffIsNotLoading() {
  ReShadePicture its;
  With(&its, 0);
  // The key is looked at after the effects of that picture.
  its.Drew();
  its.Finished(true, true);
  its.Switched(false);
  its.Ended();
  CHECK(!its.Presented(kStep).waits);
  for (uint64_t now = 2 * kStep; now < 3000; now += kStep) CHECK(!Without(&its, now).waits);
  CHECK(!Without(&its, 3000).effects);
  its.Switched(true);
  CHECK(!Without(&its, 3000 + kStep).waits);
  CHECK(With(&its, 3000 + 2 * kStep).effects);
  // Switched off while they load.
  CHECK(Without(&its, 3000 + 3 * kStep).waits);
  its.Switched(false);
  CHECK(!Without(&its, 3000 + 4 * kStep).waits);
}

void TestTheMenu() {
  ReShadePicture its;
  With(&its, 0);
  its.Menu(true);
  CHECK(With(&its, kStep).menu);
  CHECK(Without(&its, 2 * kStep).menu);
  its.Menu(false);
  CHECK(!With(&its, 3 * kStep).menu);
  // Its events stop while the menu is open: whether it was closed is not heard.
  its.Menu(true);
  CHECK(With(&its, 4 * kStep).menu);
  CHECK(its.Presented(4 * kStep + ReShadePicture::kQuietMs).menu);
  CHECK(Nothing(its.Presented(4 * kStep + ReShadePicture::kQuietMs + 1)));
  CHECK(!With(&its, 5000).menu);
}

void TestAMissingCopyIsWaitedForAWhile() {
  ReShadePicture its;
  // The first picture is not copied: there was nothing to copy into yet.
  CHECK(With(&its, 0, false, true).waits);
  CHECK(!With(&its, kStep, true, true).waits);
  // Nobody wanted one.
  CHECK(!With(&its, 2 * kStep, false, false).waits);
  // It cannot be had.
  int waited = 0;
  for (int i = 0; i < 200; ++i) waited += With(&its, 100 + i * kStep, false, true).waits ? 1 : 0;
  CHECK(waited == ReShadePicture::kMostMissed - 1);
  With(&its, 5000, true, true);
  CHECK(With(&its, 5000 + kStep, false, true).waits);
}

void TestAskedForAfterTheEffects() {
  ReShadePicture its;
  // Nobody wanted a copy when the effects were finished: who asks later is not given this picture.
  const Frame frame = With(&its, 0, false, false);
  CHECK(frame.uncopied && !frame.waits);
  CHECK(!With(&its, kStep, true, true).uncopied);
  CHECK(!Without(&its, 2 * kStep).uncopied);
  // No copy can be had: nobody is held for one.
  for (int i = 0; i < ReShadePicture::kMostMissed; ++i) With(&its, 100 + i * kStep, false, true);
  CHECK(!With(&its, 1000, false, false).uncopied);
}

void TestEffectsDrawnElsewhere() {
  ReShadePicture its;
  for (uint64_t now = 0; now < 1000; now += kStep) {
    its.Drew();
    its.FinishedElsewhere();
    its.Ended();
    const Frame frame = its.Presented(now);
    CHECK(frame.tells && frame.effects && !frame.copied && !frame.waits && !frame.uncopied);
  }
}

void TestGivingUpIsSaidOnce() {
  ReShadePicture its;
  With(&its, 0);
  int said = 0;
  for (uint64_t now = kStep; now < 2 * ReShadePicture::kLoadMs; now += kStep) said += Without(&its, now).gave_up ? 1 : 0;
  CHECK(said == 1);
}

void TestAStallIsNoSilence() {
  ReShadePicture its;
  With(&its, 0);
  const Frame late = With(&its, 60000);
  CHECK(late.tells && late.copied && !late.waits);
}

bool Is(const Chord& chord, int key, bool ctrl = false, bool shift = false, bool alt = false) {
  return chord.key == key && chord.ctrl == ctrl && chord.shift == shift && chord.alt == alt;
}

void TestTheMenuKey() {
  CHECK(Is(ReShadeMenuKey(""), 0x24));
  CHECK(Is(ReShadeMenuKey("36,0,0,0"), 0x24));
  CHECK(Is(ReShadeMenuKey("113,1,0,0"), 113, true));
  CHECK(Is(ReShadeMenuKey("113,0,1,1"), 113, false, true, true));
  CHECK(Is(ReShadeMenuKey(std::string_view("113\0" "1\0" "0\0" "0\0", 10)), 113, true));
  CHECK(Is(ReShadeMenuKey("45"), 45));
  CHECK(Is(ReShadeMenuKey("0,0,0,0"), 0));   // none
  CHECK(Is(ReShadeMenuKey("300"), 0x24));
  CHECK(Is(ReShadeMenuKey("99999999999999"), 0x24));
  CHECK(Is(ReShadeMenuKey(",1"), 0x24));
  CHECK(Is(ReShadeMenuKey("Home"), 0x24));
}

}  // namespace

int main() {
  TestNoEvents();
  TestEffectsAreSeen();
  TestLoadingIsWaitedFor();
  TestLoadingIsNotWaitedForForever();
  TestSwitchedOffIsNotLoading();
  TestTheMenu();
  TestAMissingCopyIsWaitedForAWhile();
  TestAskedForAfterTheEffects();
  TestEffectsDrawnElsewhere();
  TestGivingUpIsSaidOnce();
  TestAStallIsNoSilence();
  TestTheMenuKey();
  return test::Finish("reshade_picture_tests");
}
