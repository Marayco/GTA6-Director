#include "check.h"
#include "core/window_frame.h"

using namespace gta6d;

namespace {

// A 1280x720 client at (100, 131) on the screen, in a frame of Windows 11 at 100 %: 8 pixels
// of invisible sizing border on three sides and 31 of caption on top.
constexpr PixelRect kClient{100, 131, 1380, 851};
constexpr PixelRect kWindow{92, 100, 1388, 859};

bool Same(PixelRect a, PixelRect b) {
  return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}
bool Same(FrameInsets a, FrameInsets b) {
  return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

// The game hung for good (2026-12-07) after two full-screen size changes 1.7 s apart: its
// drawing threads waited on an idle graphics card inside the driver. A size change waits until
// the game has caught up with the one before.
void TestTheFirstSizeChangeNeedsNoWait() {
  SizeSettle never{};
  CHECK(MaySizeAgain(never, 1000, false, 0));
}

void TestASizeChangeWaitsForTheGameToCatchUp() {
  const SizeSettle last{10000, 500};
  // Long enough after, but the picture is not the client's size yet, or too few frames came.
  CHECK(!MaySizeAgain(last, 10000 + kSettleLeastMs + 100, false, 900));
  CHECK(!MaySizeAgain(last, 10000 + kSettleLeastMs + 100, true, 500 + kSettlePresents - 1));
  CHECK(MaySizeAgain(last, 10000 + kSettleLeastMs + 100, true, 500 + kSettlePresents));
}

void TestASizeChangeWaitsAMomentEvenWhenTheGameCaughtUp() {
  const SizeSettle last{10000, 500};
  CHECK(!MaySizeAgain(last, 10000 + kSettleLeastMs - 1, true, 5000));
}

void TestASizeChangeGoesWhenTheGameNeverCatchesUp() {
  // Minimised or not presenting for another reason: the click is not held for ever.
  const SizeSettle last{10000, 500};
  CHECK(!MaySizeAgain(last, 10000 + kSettleMostMs - 1, false, 500));
  CHECK(MaySizeAgain(last, 10000 + kSettleMostMs, false, 500));
}

void TestInsetsAreHowFarTheFrameStandsOutOfTheClient() {
  const FrameInsets insets = InsetsOf(kWindow, kClient);
  CHECK(Same(insets, FrameInsets{8, 31, 8, 8}));
}

void TestTheWindowAroundAClientIsTheClientWithItsInsets() {
  CHECK(Same(WindowAround(kClient, FrameInsets{8, 31, 8, 8}), kWindow));
}

void TestWithoutAFrameTheWindowIsTheClient() {
  const PixelRect window = WindowAround(kClient, FrameInsets{});
  CHECK(Same(window, kClient));
  CHECK(window.width() == 1280);
  CHECK(window.height() == 720);
}

void TestTheClientKeepsItsPlaceAndSizeThroughBorderlessAndBack() {
  const FrameInsets insets = InsetsOf(kWindow, kClient);
  const PixelRect borderless = WindowAround(kClient, FrameInsets{});
  CHECK(Same(borderless, kClient));
  // The frame comes back around the client where it is, so the window is where it was.
  CHECK(Same(WindowAround(borderless, insets), kWindow));
}

void TestAfterADragTheFrameComesBackAroundTheMovedClient() {
  const FrameInsets insets = InsetsOf(kWindow, kClient);
  const PixelRect moved{kClient.left - 300, kClient.top + 40, kClient.right - 300, kClient.bottom + 40};
  const PixelRect window = WindowAround(moved, insets);
  CHECK(Same(window, PixelRect{kWindow.left - 300, kWindow.top + 40, kWindow.right - 300, kWindow.bottom + 40}));
  CHECK(window.width() == kWindow.width());
}

void TestTheWindowFollowsTheCursor() {
  const PixelPoint at = DragPosition({100, 50}, {300, 60}, {350, 40});
  CHECK(at.x == 150);
  CHECK(at.y == 30);
}

void TestAPressWithoutMovementLeavesTheWindowWhereItIs() {
  const PixelPoint at = DragPosition({100, 50}, {300, 60}, {300, 60});
  CHECK(at.x == 100);
  CHECK(at.y == 50);
}

void TestDraggingWorksLeftOfAndAboveThePrimaryScreen() {
  const PixelPoint at = DragPosition({-1500, 100}, {-1400, 110}, {-1600, -200});
  CHECK(at.x == -1700);
  CHECK(at.y == -210);
}

void TestTheGrabbedPointStaysUnderTheCursor() {
  const PixelPoint window{40, 70};
  const PixelPoint press{612, 84};
  const PixelPoint cursors[] = {{0, 0}, {1919, 1079}, {-800, 300}, {613, 84}};
  for (const PixelPoint& now : cursors) {
    const PixelPoint at = DragPosition(window, press, now);
    CHECK(now.x - at.x == press.x - window.x);
    CHECK(now.y - at.y == press.y - window.y);
  }
}

// --- the picture's size -----------------------------------------------------------------

// The person's screens (2026-12-06): two of 1920x1080, the second left of the first; the
// taskbar takes the bottom 48 pixels of the first and the top two are kept free.
constexpr PixelRect kScreen{0, 0, 1920, 1080};
constexpr PixelRect kWork{0, 2, 1920, 1032};
constexpr PixelRect kLeftScreen{-1920, -47, 0, 1033};
// The game's picture as it was, without its frame: 1280x720 at (458, 168).
constexpr PixelRect kPicture{458, 168, 1738, 888};

void TestALargerPictureGrowsAroundItsMiddle() {
  const PixelRect out = ResizedClient(kPicture, FrameInsets{}, 1600, 900, kScreen, kWork);
  CHECK(Same(out, PixelRect{298, 78, 1898, 978}));
  CHECK(out.width() == 1600);
  CHECK(out.height() == 900);
}

void TestASmallerPictureShrinksAroundItsMiddle() {
  const PixelRect from{298, 78, 1898, 978};
  CHECK(Same(ResizedClient(from, FrameInsets{}, 1280, 720, kScreen, kWork), kPicture));
}

void TestTheSameSizeStaysWhereItIs() {
  CHECK(Same(ResizedClient(kPicture, FrameInsets{}, 1280, 720, kScreen, kWork), kPicture));
}

void TestAGrownPictureIsMovedBackOntoTheWorkArea() {
  // Near the bottom right corner: grown around its middle it would reach past the screen's
  // right edge and under the taskbar.
  const PixelRect near_corner{600, 300, 1880, 1020};
  const PixelRect out = ResizedClient(near_corner, FrameInsets{}, 1600, 900, kScreen, kWork);
  CHECK(Same(out, PixelRect{320, 132, 1920, 1032}));
}

void TestThePictureAsLargeAsTheScreenCoversIt() {
  // Taller than the work area: it covers the taskbar, as a borderless full screen does.
  CHECK(Same(ResizedClient(kPicture, FrameInsets{}, 1920, 1080, kScreen, kWork), kScreen));
}

void TestTheFrameStaysOnTheScreenWithThePicture() {
  // With the game's frame on (the editor is down), the frame must fit on the work area too.
  const FrameInsets frame{8, 31, 8, 8};
  const PixelRect out = ResizedClient(kClient, frame, 1600, 900, kScreen, kWork);
  CHECK(Same(out, PixelRect{8, 41, 1608, 941}));
  const PixelRect window = WindowAround(out, frame);
  CHECK(window.left >= kWork.left && window.top >= kWork.top && window.right <= kWork.right &&
        window.bottom <= kWork.bottom);
}

void TestAPictureLargerThanTheScreenStartsAtItsCorner() {
  CHECK(Same(ResizedClient(kPicture, FrameInsets{}, 2560, 1440, kScreen, kWork), PixelRect{0, 0, 2560, 1440}));
  const PixelRect left{-1500, 100, -220, 820};
  CHECK(Same(ResizedClient(left, FrameInsets{}, 2560, 1440, kLeftScreen, kLeftScreen),
             PixelRect{-1920, -47, 640, 1393}));
}

void TestAPictureOnTheLeftScreenStaysOnIt() {
  const PixelRect left{-1500, 100, -220, 820};
  const PixelRect out = ResizedClient(left, FrameInsets{}, 1920, 1080, kLeftScreen, kLeftScreen);
  CHECK(Same(out, kLeftScreen));
}

// --- full screen ----------------------------------------------------------------------------

void TestFullScreenFillsTheWorkAreaAndLeavesTheTaskbarInView() {
  const FullScreenMove move = ToggledFullScreen(kPicture, FrameInsets{}, kScreen, kWork, PixelRect{});
  CHECK(move.entering);
  CHECK(Same(move.client, kWork));
  CHECK(move.client.bottom <= kWork.bottom);   // the taskbar's 48 pixels stay clear
}

void TestAPictureThatFillsTheWorkAreaIsFullScreen() {
  CHECK(FillsScreen(kWork, kScreen, kWork));
  CHECK(!FillsScreen(kPicture, kScreen, kWork));
  // One pixel short of it is a window that happens to be large.
  CHECK(!FillsScreen(PixelRect{0, 2, 1920, 1031}, kScreen, kWork));
}

void TestOneThatCoversTheWholeScreenIsFullScreenToo() {
  // The game's own full screen, or the editor's before 0.14.3: it goes back too, not further.
  CHECK(FillsScreen(kScreen, kScreen, kWork));
  const FullScreenMove move = ToggledFullScreen(kScreen, FrameInsets{}, kScreen, kWork, kPicture);
  CHECK(!move.entering);
  CHECK(Same(move.client, kPicture));
}

void TestFullScreenGoesBackToWhereAndAsLargeAsThePictureWas() {
  const FullScreenMove in = ToggledFullScreen(kPicture, FrameInsets{}, kScreen, kWork, PixelRect{});
  const FullScreenMove out = ToggledFullScreen(in.client, FrameInsets{}, kScreen, kWork, kPicture);
  CHECK(!out.entering);
  CHECK(Same(out.client, kPicture));
}

void TestWithNothingToGoBackToItIs1280x720AroundTheMiddle() {
  const FullScreenMove move = ToggledFullScreen(kWork, FrameInsets{}, kScreen, kWork, PixelRect{});
  CHECK(!move.entering);
  CHECK(Same(move.client, PixelRect{320, 157, 1600, 877}));
}

void TestATaskbarOnAnySideStaysInView() {
  const PixelRect left_bar{48, 0, 1920, 1080};
  const PixelRect top_bar{0, 48, 1920, 1080};
  CHECK(Same(ToggledFullScreen(kPicture, FrameInsets{}, kScreen, left_bar, PixelRect{}).client, left_bar));
  CHECK(Same(ToggledFullScreen(kPicture, FrameInsets{}, kScreen, top_bar, PixelRect{}).client, top_bar));
}

void TestWithoutATaskbarFullScreenCoversTheScreen() {
  // The left screen has none (its work area is the whole of it), and neither has a screen whose
  // taskbar hides itself.
  const PixelRect left{-1500, 100, -220, 820};
  const FullScreenMove move = ToggledFullScreen(left, FrameInsets{}, kLeftScreen, kLeftScreen, PixelRect{});
  CHECK(move.entering);
  CHECK(Same(move.client, kLeftScreen));
  CHECK(FillsScreen(kLeftScreen, kLeftScreen, kLeftScreen));
}

// --- resizing by the edges ----------------------------------------------------------------

using namespace window_edge;

void TestTheMiddleOfTheWindowIsNoEdge() {
  CHECK(EdgesAt(640, 360, 1280, 720, 6, 16) == 0);
  CHECK(EdgesAt(6, 360, 1280, 720, 6, 16) == 0);       // just inside the band
}

void TestEachSideHasItsBand() {
  CHECK(EdgesAt(0, 360, 1280, 720, 6, 16) == kLeft);
  CHECK(EdgesAt(5.5f, 360, 1280, 720, 6, 16) == kLeft);
  CHECK(EdgesAt(1279, 360, 1280, 720, 6, 16) == kRight);
  CHECK(EdgesAt(1274.5f, 360, 1280, 720, 6, 16) == kRight);
  CHECK(EdgesAt(640, 0, 1280, 720, 6, 16) == kTop);
  CHECK(EdgesAt(640, 719, 1280, 720, 6, 16) == kBottom);
}

void TestCornersReachAlongBothSides() {
  // A corner is easier to hit than the band: it reaches `corner` pixels along each side.
  CHECK(EdgesAt(0, 0, 1280, 720, 6, 16) == (kLeft | kTop));
  CHECK(EdgesAt(12, 2, 1280, 720, 6, 16) == (kLeft | kTop));
  CHECK(EdgesAt(2, 12, 1280, 720, 6, 16) == (kLeft | kTop));
  CHECK(EdgesAt(1279, 0, 1280, 720, 6, 16) == (kRight | kTop));
  CHECK(EdgesAt(0, 719, 1280, 720, 6, 16) == (kLeft | kBottom));
  CHECK(EdgesAt(1270, 716, 1280, 720, 6, 16) == (kRight | kBottom));
  CHECK(EdgesAt(20, 2, 1280, 720, 6, 16) == kTop);    // past the corner's reach
}

void TestOutsideTheWindowIsNoEdge() {
  CHECK(EdgesAt(-1, 360, 1280, 720, 6, 16) == 0);
  CHECK(EdgesAt(1280, 360, 1280, 720, 6, 16) == 0);
  CHECK(EdgesAt(640, 720, 1280, 720, 6, 16) == 0);
  CHECK(EdgesAt(0, 0, 0, 0, 6, 16) == 0);
}

void TestAPictureThatFillsItsScreenHasNoEdges() {
  // Like a maximised window: the pointer pushed into the screen's top right corner is on Close,
  // not on two sides to drag.
  CHECK(EdgesAt(1919, 0, 1920, 1030, 5, 18, true) == 0);
  CHECK(EdgesAt(0, 500, 1920, 1030, 5, 18, true) == 0);
  CHECK(EdgesAt(960, 1029, 1920, 1030, 5, 18, true) == 0);
  // The same points of a window that does not fill its screen are its sides.
  CHECK(EdgesAt(1919, 0, 1920, 1030, 5, 18, false) == (kRight | kTop));
  CHECK(EdgesAt(0, 500, 1920, 1030, 5, 18, false) == kLeft);
}

void TestDraggingTheRightEdgeWidensTheClient() {
  const PixelRect out = DraggedClient(kPicture, kRight, {1737, 500}, {1837, 540}, 960, 540);
  CHECK(Same(out, PixelRect{458, 168, 1838, 888}));
}

void TestDraggingTheLeftEdgeMovesItAndKeepsTheRight() {
  const PixelRect out = DraggedClient(kPicture, kLeft, {458, 500}, {358, 520}, 960, 540);
  CHECK(Same(out, PixelRect{358, 168, 1738, 888}));
}

void TestACornerMovesBothOfItsSides() {
  const PixelRect out = DraggedClient(kPicture, kRight | kBottom, {1737, 887}, {1897, 977}, 960, 540);
  CHECK(Same(out, PixelRect{458, 168, 1898, 978}));
  const PixelRect top_left = DraggedClient(kPicture, kLeft | kTop, {458, 168}, {300, 100}, 960, 540);
  CHECK(Same(top_left, PixelRect{300, 100, 1738, 888}));
}

void TestTheClientDoesNotShrinkBelowTheSmallest() {
  // The right edge dragged far to the left stops 960 pixels from the left one.
  CHECK(Same(DraggedClient(kPicture, kRight, {1737, 500}, {200, 500}, 960, 540), PixelRect{458, 168, 1418, 888}));
  // The top edge dragged far down stops 540 pixels above the bottom one.
  CHECK(Same(DraggedClient(kPicture, kTop, {900, 168}, {900, 2000}, 960, 540), PixelRect{458, 348, 1738, 888}));
  // The left edge dragged past the right one stops too.
  CHECK(Same(DraggedClient(kPicture, kLeft, {458, 500}, {3000, 500}, 960, 540), PixelRect{778, 168, 1738, 888}));
}

// GTA VI under Vodka keeps its picture 1920x1080 in any window: a drag keeps the window 16:9.
void TestADragKeepsThePicturesShape() {
  // The right edge 192 wider: 828 high, the top where it was.
  const PixelRect wider = DraggedClient(kPicture, kRight, {1737, 500}, {1929, 500}, 640, 360);
  CHECK(Same(KeptShape(wider, kPicture, kRight, 1920, 1080), PixelRect{458, 168, 1930, 996}));
  // The bottom 108 lower: as wide again, the left where it was.
  const PixelRect taller = DraggedClient(kPicture, kBottom, {900, 887}, {900, 995}, 640, 360);
  CHECK(Same(KeptShape(taller, kPicture, kBottom, 1920, 1080), PixelRect{458, 168, 1930, 996}));
  // The top edge up: the width follows to the right, the bottom stays.
  const PixelRect up = DraggedClient(kPicture, kTop, {900, 168}, {900, 60}, 640, 360);
  CHECK(Same(KeptShape(up, kPicture, kTop, 1920, 1080), PixelRect{458, 60, 1930, 888}));
  // The top left corner: it went further for its width, so the top follows it and the bottom right stays.
  const PixelRect corner = DraggedClient(kPicture, kLeft | kTop, {458, 168}, {300, 100}, 640, 360);
  CHECK(Same(KeptShape(corner, kPicture, kLeft | kTop, 1920, 1080), PixelRect{300, 79, 1738, 888}));
  // No shape known, or nothing held: as dragged.
  CHECK(Same(KeptShape(wider, kPicture, kRight, 0, 0), wider));
  CHECK(Same(KeptShape(wider, kPicture, 0, 1920, 1080), wider));
}

void TestNoEdgesLeavesTheClientAsItIs() {
  CHECK(Same(DraggedClient(kPicture, 0, {600, 400}, {900, 100}, 960, 540), kPicture));
}

}  // namespace

int main() {
  TestInsetsAreHowFarTheFrameStandsOutOfTheClient();
  TestTheWindowAroundAClientIsTheClientWithItsInsets();
  TestWithoutAFrameTheWindowIsTheClient();
  TestTheClientKeepsItsPlaceAndSizeThroughBorderlessAndBack();
  TestAfterADragTheFrameComesBackAroundTheMovedClient();
  TestTheWindowFollowsTheCursor();
  TestAPressWithoutMovementLeavesTheWindowWhereItIs();
  TestDraggingWorksLeftOfAndAboveThePrimaryScreen();
  TestTheGrabbedPointStaysUnderTheCursor();
  TestALargerPictureGrowsAroundItsMiddle();
  TestASmallerPictureShrinksAroundItsMiddle();
  TestTheSameSizeStaysWhereItIs();
  TestAGrownPictureIsMovedBackOntoTheWorkArea();
  TestThePictureAsLargeAsTheScreenCoversIt();
  TestTheFrameStaysOnTheScreenWithThePicture();
  TestAPictureLargerThanTheScreenStartsAtItsCorner();
  TestAPictureOnTheLeftScreenStaysOnIt();
  TestFullScreenFillsTheWorkAreaAndLeavesTheTaskbarInView();
  TestAPictureThatFillsTheWorkAreaIsFullScreen();
  TestOneThatCoversTheWholeScreenIsFullScreenToo();
  TestFullScreenGoesBackToWhereAndAsLargeAsThePictureWas();
  TestWithNothingToGoBackToItIs1280x720AroundTheMiddle();
  TestATaskbarOnAnySideStaysInView();
  TestWithoutATaskbarFullScreenCoversTheScreen();
  TestTheMiddleOfTheWindowIsNoEdge();
  TestEachSideHasItsBand();
  TestCornersReachAlongBothSides();
  TestOutsideTheWindowIsNoEdge();
  TestAPictureThatFillsItsScreenHasNoEdges();
  TestDraggingTheRightEdgeWidensTheClient();
  TestDraggingTheLeftEdgeMovesItAndKeepsTheRight();
  TestACornerMovesBothOfItsSides();
  TestTheClientDoesNotShrinkBelowTheSmallest();
  TestNoEdgesLeavesTheClientAsItIs();
  TestADragKeepsThePicturesShape();
  TestTheFirstSizeChangeNeedsNoWait();
  TestASizeChangeWaitsForTheGameToCatchUp();
  TestASizeChangeWaitsAMomentEvenWhenTheGameCaughtUp();
  TestASizeChangeGoesWhenTheGameNeverCatchesUp();
  return test::Finish("window_frame_tests");
}
