#include <algorithm>
#include <cmath>
#include <vector>

#include "check.h"
#include "core/cast.h"
#include "core/film.h"
#include "core/grade.h"

using namespace gta6d;

#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) <= (eps))

namespace {

constexpr float kAspect = 16.0f / 9.0f;

Candidate Soldier(uint64_t id, float x, float y, float z) {
  Candidate soldier;
  soldier.id = id;
  soldier.position[0] = x;
  soldier.position[1] = y;
  soldier.position[2] = z;
  return soldier;
}

// A camera at the origin, 1.2 m above the soldiers' feet, looking along -z (yaw 0).
CameraView Ahead() {
  CameraView view;
  view.position[1] = 1.2f;
  return view;
}

bool Near(float a, float b, float within = 0.002f) { return a > b - within && a < b + within; }

// A point straight ahead is in the middle of the picture; one at the top edge of the field of view
// is at the top; one at the side edge, at the side.
void TestAPointShowsWhereTheLensPutsIt() {
  const CameraView view = Ahead();
  float u = -1, v = -1;
  const float middle[3] = {0.0f, 1.2f, -10.0f};
  CHECK(PictureOf(view, kAspect, middle, &u, &v));
  CHECK(Near(u, 0.5f) && Near(v, 0.5f));
  const float top[3] = {0.0f, 1.2f + 10.0f * 0.52056705f, -10.0f};   // tan(27.5 degrees)
  CHECK(PictureOf(view, kAspect, top, &u, &v));
  CHECK(Near(u, 0.5f) && Near(v, 0.0f));
  const float side[3] = {10.0f * 0.52056705f * kAspect, 1.2f, -10.0f};
  CHECK(PictureOf(view, kAspect, side, &u, &v));
  CHECK(Near(u, 1.0f) && Near(v, 0.5f));
  const float behind[3] = {0.0f, 1.2f, 10.0f};
  CHECK(!PictureOf(view, kAspect, behind, &u, &v));
  float uv[4];
  const float left[3] = {-100,1.2f,-10}, right[3] = {100,1.2f,-10};
  CHECK(PictureSegment(view,kAspect,left,right,uv));
  CHECK(Near(uv[0],0) && Near(uv[2],1));
  CHECK(PictureSegment(view,kAspect,behind,side,uv));
  CHECK(Near(uv[2],1));
  CHECK(!PictureSegment(view,kAspect,behind,behind,uv));
}

// Rolled to the right (its right side down), the picture turns the other way: what is on the
// right shows higher in it, as it does when a person tips their head to the right.
void TestTheRollTurnsThePicture() {
  CameraView view = Ahead();
  view.roll = 0.5f;
  float u = 0, v = 0;
  const float right[3] = {3.0f, 1.2f, -10.0f};
  CHECK(PictureOf(view, kAspect, right, &u, &v));
  CHECK(u > 0.5f && v < 0.5f);
}

// A click below the middle of a level camera's picture is on the ground in front of it; a click
// above the horizon is on nothing.
void TestAClickBelowTheHorizonIsOnTheGround() {
  const CameraView view = Ahead();
  float point[3] = {};
  CHECK(GroundAt(view, kAspect, 0.5f, 0.75f, 0.0f, 500.0f, point));
  // A quarter of the picture down is half of tan(27.5 degrees) below the axis: 1.2 m down over
  // 4.61 m ahead.
  CHECK(Near(point[0], 0.0f, 0.01f) && Near(point[1], 0.0f, 0.001f) && Near(point[2], -4.61f, 0.02f));
  CHECK(!GroundAt(view, kAspect, 0.5f, 0.25f, 0.0f, 500.0f, point));
  // Just below the horizon the ground is kilometres away: beyond `farthest`, it is not taken.
  CHECK(!GroundAt(view, kAspect, 0.5f, 0.5005f, 0.0f, 500.0f, point));
}

// Wherever the camera is and however it is turned, the ground point of a click shows where the
// click was.
void TestTheGroundPointOfAClickShowsWhereTheClickWas() {
  CameraView view;
  view.position[0] = -951.7f;
  view.position[1] = 202.6f;
  view.position[2] = 172.4f;
  view.yaw = 1.5708f;
  view.pitch = -0.3f;
  view.roll = 0.2f;
  view.fov = 40.0f;
  const float clicks[][2] = {{0.5f, 0.6f}, {0.2f, 0.9f}, {0.8f, 0.55f}, {0.05f, 0.95f}};
  for (const auto& click : clicks) {
    float point[3] = {};
    CHECK(GroundAt(view, kAspect, click[0], click[1], 199.0f, 500.0f, point));
    CHECK(Near(point[1], 199.0f, 0.001f));
    float u = 0, v = 0;
    CHECK(PictureOf(view, kAspect, point, &u, &v));
    CHECK(Near(u, click[0]) && Near(v, click[1]));
  }
}

// A click on a soldier's figure takes him; of two the click is on, the nearer; a click beside
// them, none.
void TestAClickTakesTheSoldierItIsOn() {
  const CameraView view = Ahead();
  const std::vector<Candidate> soldiers = {Soldier(1, 0.0f, 0.0f, -20.0f), Soldier(2, 0.1f, 0.0f, -8.0f),
                                           Soldier(3, 4.0f, 0.0f, -10.0f)};
  float u = 0, v = 0;
  const float chest[3] = {0.1f, 1.2f, -8.0f};
  CHECK(PictureOf(view, kAspect, chest, &u, &v));
  CHECK(SoldierAt(view, kAspect, u, v, soldiers, 0.01f) == 2);
  const float third[3] = {4.0f, 0.3f, -10.0f};   // at his shins
  CHECK(PictureOf(view, kAspect, third, &u, &v));
  CHECK(SoldierAt(view, kAspect, u, v, soldiers, 0.01f) == 3);
  const float beside[3] = {2.0f, 1.0f, -10.0f};   // between the two, two metres from either
  CHECK(PictureOf(view, kAspect, beside, &u, &v));
  CHECK(SoldierAt(view, kAspect, u, v, soldiers, 0.01f) == 0);
  const float above[3] = {4.0f, 2.4f, -10.0f};    // a little over his head: within a generous reach
  CHECK(PictureOf(view, kAspect, above, &u, &v));
  CHECK(SoldierAt(view, kAspect, u, v, soldiers, 0.01f) == 0);
  CHECK(SoldierAt(view, kAspect, u, v, soldiers, 0.06f) == 3);
  CHECK(SoldierAt(view, kAspect, 0.5f, 0.5f, {Soldier(1, 0.0f, 0.0f, 10.0f)}, 0.05f) == 0);   // behind
}

// An actor's facing is his motion machine's stored rotation, a turn about the vertical axis
// (measured live 2026-12-07: a soldier the client showed at heading 11.3 degrees had the rotation
// (0, 0.9952, 0, -0.0975); written as (0, 0.6348, 0, -0.7727) he turned to 101.1 and stayed).
void TestAHeadingIsTheRotationTheGameKeeps() {
  constexpr float kDegree = 3.14159265f / 180.0f;
  float q[4];
  HeadingRotation(11.3f * kDegree, q);
  const float sign = q[3] < 0 ? 1.0f : -1.0f;   // q and -q are the same turn
  CHECK_NEAR(q[0], 0.0f, 1e-6f);
  CHECK_NEAR(q[1] * sign, 0.9952f, 2e-3f);   // the heading was read to 0.1 degree
  CHECK_NEAR(q[2], 0.0f, 1e-6f);
  CHECK_NEAR(q[3] * sign, -0.0975f, 2e-3f);
  const float turned[4] = {0.0f, 0.6348f, 0.0f, -0.7727f};
  CHECK_NEAR(HeadingOfRotation(turned), 101.1f * kDegree, 2e-3f);
  const float negated[4] = {0.0f, -0.6348f, 0.0f, 0.7727f};
  CHECK_NEAR(HeadingOfRotation(negated), 101.1f * kDegree, 2e-3f);
  for (float h : {-3.0f, -1.0f, 0.0f, 0.5f, 2.0f, 3.1f}) {
    HeadingRotation(h, q);
    CHECK_NEAR(HeadingApart(HeadingOfRotation(q), h), 0.0f, 1e-5f);
  }
}

// Facing a point: a soldier's forward is (-sin h, 0, -cos h).
void TestAnActorCanBeTurnedTowardAPoint() {
  const float at[3] = {10.0f, 200.0f, 10.0f};
  const float ahead[3] = {10.0f, 205.0f, 0.0f};   // straight down -z: heading 0, whatever the height
  CHECK_NEAR(FacingToward(at, ahead), 0.0f, 1e-6f);
  const float left[3] = {0.0f, 200.0f, 10.0f};    // down -x: forward (-1, 0, 0), heading +pi/2
  CHECK_NEAR(FacingToward(at, left), 3.14159265f / 2, 1e-6f);
}

// The keeper turns an actor back only when he has strayed from his facing, whichever way round.
void TestHeadingsAreComparedTheShortWayRound() {
  CHECK_NEAR(HeadingApart(3.1f, -3.1f), 2 * 3.14159265f - 6.2f, 1e-5f);
  CHECK_NEAR(HeadingApart(-3.1f, 3.1f), 2 * 3.14159265f - 6.2f, 1e-5f);
  CHECK_NEAR(HeadingApart(0.25f, 0.0f), 0.25f, 1e-6f);
  CHECK_NEAR(HeadingApart(0.0f, 0.25f), 0.25f, 1e-6f);
  CHECK_NEAR(HeadingApart(10.0f, 10.0f - 4 * 3.14159265f), 0.0f, 1e-4f);
}

// The line of sight through a point of the picture leads back to that point, however the camera
// is turned and rolled: what the game's ray cast is given to find the ground under the pointer.
void TestALineOfSightGoesThroughThePointClicked() {
  CameraView view;
  view.position[0] = -951.7f, view.position[1] = 202.6f, view.position[2] = 172.4f;
  view.yaw = 2.1f, view.pitch = -0.4f, view.roll = 0.6f, view.fov = 69.0f;
  const float clicks[][2] = {{0.5f, 0.5f}, {0.1f, 0.9f}, {0.85f, 0.2f}};
  for (const auto& click : clicks) {
    float origin[3] = {}, direction[3] = {};
    RayThrough(view, kAspect, click[0], click[1], origin, direction);
    CHECK_NEAR(origin[0], view.position[0], 0.0001f);
    CHECK_NEAR(origin[1], view.position[1], 0.0001f);
    CHECK_NEAR(origin[2], view.position[2], 0.0001f);
    CHECK_NEAR(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2], 1.0f, 0.0001f);
    const float point[3] = {origin[0] + direction[0] * 7, origin[1] + direction[1] * 7, origin[2] + direction[2] * 7};
    float u = 0, v = 0;
    CHECK(PictureOf(view, kAspect, point, &u, &v));
    CHECK(Near(u, click[0]) && Near(v, click[1]));
  }
}

// The figure shown where a new actor will stand: its feet on the spot, its head above them, and
// with the camera upside down, below them in the picture.
void TestAFigureStandsOnItsSpot() {
  CameraView view = Ahead();
  const float feet[3] = {1.0f, 0.0f, -6.0f};
  Figure figure;
  CHECK(FigureInPicture(view, kAspect, feet, &figure));
  CHECK(figure.body.size() >= 12 && figure.body.size() % 2 == 0);
  float u = 0, v = 0;
  CHECK(PictureOf(view, kAspect, feet, &u, &v));
  float lowest = -9, left = 9, right = -9;
  for (size_t i = 0; i < figure.body.size(); i += 2) {
    lowest = std::max(lowest, figure.body[i + 1]);
    left = std::min(left, figure.body[i]), right = std::max(right, figure.body[i]);
  }
  CHECK_NEAR(lowest, v, 0.002f);                  // he stands on the spot
  CHECK(left < u && right > u);                   // astride it
  CHECK(figure.head[1] < lowest - 0.1f);          // his head above his feet
  CHECK(figure.head_radius > 0.005f && figure.head_radius < 0.05f);
  const float top[3] = {1.0f, 1.8f, -6.0f};
  float tu = 0, tv = 0;
  CHECK(PictureOf(view, kAspect, top, &tu, &tv));
  CHECK_NEAR(figure.head[1] - figure.head_radius, tv, 0.004f);   // 1.8 m tall
  view.roll = 3.14159265f;
  CHECK(FigureInPicture(view, kAspect, feet, &figure));
  float highest = 9;
  for (size_t i = 0; i < figure.body.size(); i += 2) highest = std::min(highest, figure.body[i + 1]);
  CHECK(figure.head[1] > highest + 0.1f);         // upside down with the camera
  const float behind[3] = {0, 0, 6};
  CHECK(!FigureInPicture(view, kAspect, behind, &figure));
}

}  // namespace

// Recast: an actor given another kind lets go of the soldier the
// director made for his old one, and the keeper makes him one of his new kind; an undo gives the old
// kind back the same way. One of the level's own soldiers, or an actor of no kind, keeps whoever he
// has: nothing says that soldier is of another kind.
void TestAnActorRecastLetsGoOfASoldierOfAnotherKind() {
  const char* assault = "Game/GlacierSP/Kits/Mission01/Gameplay/PDAISC_Squad_Assault_M01";
  const char* medic = "Game/GlacierSP/Kits/Mission01/Gameplay/PDAISC_Squad_Medic_M01";
  CHECK(LetGoOfSoldier(medic, true, assault));     // made as an assault, now a medic
  CHECK(!LetGoOfSoldier(assault, true, assault));  // of his kind
  CHECK(!LetGoOfSoldier("", true, assault));       // no kind: whoever he has
  CHECK(!LetGoOfSoldier(medic, false, ""));        // one of the level's: not known to be another kind
  CHECK(!LetGoOfSoldier(medic, true, ""));         // made, but of a kind not known
}

// The game was slow once, and the actor was never asked for again, nor another film's actor with the same number. Fails if
// one failure is for good, or is the next film's too.
void TestAPersonNotMadeIsAskedForAgain() {
  CHECK(AfterNotMade(PersonNotMade{}, "cs_abel", 7, 1000) == NotMade::kAsk);
  PersonNotMade failed = NotMadeAgain(PersonNotMade{}, "cs_abel", 7, 1000);
  CHECK(failed.times == 1);
  CHECK(AfterNotMade(failed, "cs_abel", 7, 1000) == NotMade::kLater);
  CHECK(AfterNotMade(failed, "cs_abel", 7, 1000 + kPersonAskAgainMs - 1) == NotMade::kLater);
  CHECK(AfterNotMade(failed, "cs_abel", 7, 1000 + kPersonAskAgainMs) == NotMade::kAsk);
  CHECK(AfterNotMade(failed, "cs_abel", 8, 1000) == NotMade::kAsk);    // another film's actor of that number
  CHECK(AfterNotMade(failed, "ig_lucia", 7, 1000) == NotMade::kAsk);   // played by another
  for (int i = 1; i < kPersonAsks; ++i) failed = NotMadeAgain(failed, "cs_abel", 7, 50000);
  CHECK(AfterNotMade(failed, "cs_abel", 7, 5000000) == NotMade::kGivenUp);
  CHECK(AfterNotMade(failed, "cs_abel", 8, 5000000) == NotMade::kAsk);
  CHECK(NotMadeAgain(failed, "ig_lucia", 7, 50000).times == 1);        // another begins anew
}

// What is drawn over a fisheye's picture lies where that picture shows it, and a click on it finds the same place: bent by
// the same formula the look bends the picture by.
void TestAFisheyeBendsWhatIsDrawnOverIt() {
  for (const bool upright : {false, true}) {
    for (const float fisheye : {0.1f, 0.5f, 1.0f}) {
      CameraView view = Ahead();
      view.fov = 114.0f;
      CameraView straight = view;
      view.fisheye = fisheye;
      view.upright = upright;
      const float ratio = kAspect * 16.0f / 9.0f;
      const float wide = upright ? std::max(ratio, 1.0f) : 1.0f, tall = upright ? std::max(1.0f / ratio, 1.0f) : 1.0f;
      for (const float x : {-9.0f, -2.0f, 0.0f, 0.4f, 6.0f}) {
        for (const float y : {-2.0f, 1.7f, 4.0f}) {
          const float world[3] = {x, y, -5.0f};
          float u = 0, v = 0, su = 0, sv = 0, fu = 0, fv = 0;
          CHECK(PictureOf(view, kAspect, world, &u, &v) && PictureOf(straight, kAspect, world, &su, &sv));
          FisheyeWarp((u - 0.5f) * wide + 0.5f, (v - 0.5f) * tall + 0.5f, fisheye, upright ? 9.0f / 16.0f : kAspect, &fu, &fv);
          CHECK_NEAR((fu - 0.5f) / wide + 0.5f, su, 2e-4f);
          CHECK_NEAR((fv - 0.5f) / tall + 0.5f, sv, 2e-4f);
          float origin[3], direction[3];
          RayThrough(view, kAspect, u, v, origin, direction);
          const float t = (world[2] - origin[2]) / direction[2];
          CHECK_NEAR(origin[0] + direction[0] * t, x, 0.02f);
          CHECK_NEAR(origin[1] + direction[1] * t, y, 0.02f);
          const float feet[3] = {x, y - 0.9f, -5.0f}, middle[3] = {x, y, -5.0f};
          CHECK(PictureOf(view, kAspect, middle, &u, &v));
          CHECK(SoldierAt(view, kAspect, u, v, {Soldier(7, feet[0], feet[1], feet[2])}, 0.0f) == 7);   // the click on his body
        }
      }
    }
  }
}

// An actor who dies is made anew in every play. Fails if three failures hours apart, with all the times it was made between them, are
// as many as three in a row; or if a car the game refused once is gone for good, or comes into the middle of a video.
void TestFailuresCountOneAfterAnother() {
  NotMadeBook book;
  CHECK(book.Now(4, "cs_abel", 7, 0, false) == NotMade::kAsk && book.Now(4, "cs_abel", 7, 0, true) == NotMade::kAsk);
  uint64_t now = 1000;
  for (int i = 0; i < 2 * kPersonAsks; ++i, now += 3600000) {
    CHECK(book.Failed(4, "cs_abel", 7, now, "it was slow"));
    CHECK(book.Now(4, "cs_abel", 7, now, false) == NotMade::kLater);
    CHECK(book.Why(4, "cs_abel", 7) && *book.Why(4, "cs_abel", 7) == "it was slow");
    book.Made(4);
    CHECK(book.Now(4, "cs_abel", 7, now, false) == NotMade::kAsk && !book.Why(4, "cs_abel", 7));
  }
  // In a row: three times, some seconds apart.
  CHECK(book.Failed(4, "car#0", 7, now, "a"));
  now += kPersonAskAgainMs;
  CHECK(book.Now(4, "car#0", 7, now, false) == NotMade::kAsk);
  CHECK(book.Now(4, "car#0", 7, now, true) == NotMade::kLater);   // not into a video that is being made
  CHECK(book.Now(5, "car#0", 7, now, false) == NotMade::kAsk);    // not given up across the film until kPersonAsks failures
  CHECK(book.Failed(4, "car#0", 7, now, "b") && !book.Failed(4, "car#0", 7, now + kPersonAskAgainMs, "c"));
  CHECK(book.Now(4, "car#0", 7, now + 10 * kPersonAskAgainMs, false) == NotMade::kGivenUp && *book.Why(4, "car#0", 7) == "c");
  // Asked for again by hand (another take of it), as another kind, in another film: it has not been asked for at all.
  CHECK(book.Now(4, "car#1", 7, now, false) == NotMade::kAsk && !book.Why(4, "car#1", 7));
  CHECK(book.Now(4, "car#0", 8, now, true) == NotMade::kAsk && !book.Why(4, "car#0", 8));
  // Another item of the same given-up kind in the same film is also given up, with the same reason; another kind is not.
  CHECK(book.Now(5, "car#0", 7, now, false) == NotMade::kGivenUp && book.Why(5, "car#0", 7) && *book.Why(5, "car#0", 7) == "c");
  CHECK(book.Now(5, "other#0", 7, now, false) == NotMade::kAsk && !book.Why(5, "other#0", 7));
  book.Clear();
  CHECK(book.Now(4, "car#0", 7, now, false) == NotMade::kAsk);
  CHECK(book.Now(5, "car#0", 7, now, false) == NotMade::kAsk && !book.Why(5, "car#0", 7));
}

// An ask the game does not finish goes on after it was given up. Fails if the car is asked for again meanwhile: two of it are made on one
// mark, and each ask holds up every other vehicle for as long as the first did.
void TestAnUnfinishedOneIsNotAskedForTwice() {
  NotMadeBook book;
  uint32_t at_it = 31;   // the ask the game is still at
  const auto runs = [&](uint32_t late) { return late == at_it; };
  uint64_t now = 1000;
  CHECK(book.Failed(4, "car#0", 7, now, "not finished", 31));
  for (int i = 0; i < 100; ++i, now += kPersonAskAgainMs) {
    book.Ended(runs);
    CHECK(book.Now(4, "car#0", 7, now, false) == NotMade::kGivenUp && book.Now(4, "car#0", 7, now, true) == NotMade::kGivenUp);
  }
  CHECK(book.Now(4, "car#1", 7, now, false) == NotMade::kAsk);   // but by hand, and in another film
  CHECK(book.Now(4, "car#0", 8, now, false) == NotMade::kAsk);
  at_it = 0;
  book.Ended(runs);
  CHECK(book.Now(4, "car#0", 7, now, false) == NotMade::kAsk && book.Why(4, "car#0", 7) && *book.Why(4, "car#0", 7) == "not finished");
  // One that ends soon is asked for again no sooner than one that was refused; and it counts among the asks.
  at_it = 32;
  CHECK(book.Failed(4, "car#0", 7, now, "not finished", 32));
  at_it = 0;
  book.Ended(runs);
  CHECK(book.Now(4, "car#0", 7, now + 500, false) == NotMade::kLater);
  CHECK(book.Now(4, "car#0", 7, now + kPersonAskAgainMs, false) == NotMade::kAsk);
  CHECK(!book.Failed(4, "car#0", 7, now + kPersonAskAgainMs, "refused"));
  CHECK(book.Now(4, "car#0", 7, now + 50 * kPersonAskAgainMs, false) == NotMade::kGivenUp);
}

// A film that somebody plays waits for one the game was too slow to make until it is given up. Fails with the cover's rule: it went
// without six people who came fifteen seconds later.
void TestPlayWaitsForTheNextAsk() {
  NotMadeBook book;
  uint64_t now = 5000;
  const auto waits = [&](bool being_made) { return PlayWaitsFor(being_made, book.Now(4, "cs_abel", 7, now, false)); };
  CHECK(waits(false) && waits(true));
  for (int asks = 1; asks < kPersonAsks; ++asks) {
    book.Failed(4, "cs_abel", 7, now, "the game did not finish making it");
    CHECK(waits(false));
    now += kPersonAskAgainMs;
    CHECK(waits(false) && waits(true));
  }
  book.Failed(4, "cs_abel", 7, now, "the game did not finish making it");
  CHECK(!waits(false));
}

// The cover over a scene just opened. Fails if a car the game refused keeps it up for its next two asks, 20 s and more.
void TestTheCoverGoesWithoutARefusedCar() {
  NotMadeBook book;
  uint64_t now = 5000;
  const auto stays = [&](bool being_made) { return CoverWaitsFor(being_made, book.Now(4, "car#0", 7, now, false)); };
  CHECK(stays(false) && stays(true));   // not asked for yet, and being made
  book.Failed(4, "car#0", 7, now, "refused");
  CHECK(!stays(false));
  now += kPersonAskAgainMs;
  CHECK(stays(false) && stays(true));
  book.Failed(4, "car#0", 7, now, "refused");
  book.Failed(4, "car#0", 7, now, "refused");
  now += kPersonAskAgainMs;
  CHECK(!stays(false));
}

// Mission-only models that never spawn in a film (e.g. 18 actors of the same uncreatable kit) are given up for the whole film
// once kPersonAsks failures accumulate without any succeeding, so untried clones do not each stall sync for minutes.
void TestUncreatableKitPropagatesAcrossActors() {
  NotMadeBook book;
  uint64_t now = 1000;
  const std::string kMale = "m_ban_final_m_00";
  const std::string kFemale = "m_ban_final_f_00";
  const std::string kWhy = "the game did not finish making it";

  // Failures across distinct actors of the same (film, kit) accumulate up to kPersonAsks.
  CHECK(book.Failed(1, kMale, 7, now, kWhy));
  CHECK(book.Now(4, kMale, 7, now, false) == NotMade::kAsk && !book.Why(4, kMale, 7));
  CHECK(book.Failed(2, kMale, 7, now, kWhy));
  CHECK(book.Now(4, kMale, 7, now, false) == NotMade::kAsk && !book.Why(4, kMale, 7));
  CHECK(!book.Failed(3, kMale, 7, now, kWhy));

  // Every actor of that kit in film 7 — failed or untried, pictures or not — is now immediately given up, with the reason.
  for (int item : {1, 2, 3, 4, 18}) {
    CHECK(book.Now(item, kMale, 7, now + 100 * kPersonAskAgainMs, false) == NotMade::kGivenUp);
    CHECK(book.Now(item, kMale, 7, now + 100 * kPersonAskAgainMs, true) == NotMade::kGivenUp);
    const std::string* why = book.Why(item, kMale, 7);
    CHECK(why && *why == kWhy);
  }
  // Other kits in the same film, and the same kit in another film, are unaffected.
  CHECK(book.Now(4, kFemale, 7, now, false) == NotMade::kAsk && !book.Why(4, kFemale, 7));
  CHECK(book.Now(1, kMale, 8, now, false) == NotMade::kAsk && !book.Why(1, kMale, 8));

  // Recasting a given-up actor and calling 1-arg Made(item) clears that item without un-giving-up the broken kit for others.
  book.Made(1);
  CHECK(book.Now(1, kFemale, 7, now, false) == NotMade::kAsk);
  CHECK(book.Now(4, kMale, 7, now, false) == NotMade::kGivenUp && book.Why(4, kMale, 7) && *book.Why(4, kMale, 7) == kWhy);

  // An item that previously failed under another kit still gets the kit-level Why when queried under the given-up kit.
  CHECK(book.Failed(9, kFemale, 7, now, "other error"));
  CHECK(book.Now(9, kMale, 7, now, false) == NotMade::kGivenUp);
  CHECK(book.Why(9, kMale, 7) && *book.Why(9, kMale, 7) == kWhy);

  // Empty kit never propagates across items.
  for (int i = 0; i < kPersonAsks; ++i) book.Failed(20, "", 7, now + static_cast<uint64_t>(i) * kPersonAskAgainMs, "empty");
  CHECK(book.Now(20, "", 7, now + 10 * kPersonAskAgainMs, false) == NotMade::kGivenUp);
  CHECK(book.Now(21, "", 7, now + 10 * kPersonAskAgainMs, false) == NotMade::kAsk && !book.Why(21, "", 7));

  // A kit that has already succeeded in the film does not propagate failures to other items, though a single failing item still gives up.
  book.Made(30, "s_m_y_cop_01", 7);
  CHECK(book.Failed(31, "s_m_y_cop_01", 7, now, "busy"));
  CHECK(book.Failed(32, "s_m_y_cop_01", 7, now, "busy"));
  CHECK(book.Failed(33, "s_m_y_cop_01", 7, now, "busy"));
  CHECK(book.Now(34, "s_m_y_cop_01", 7, now, false) == NotMade::kAsk && !book.Why(34, "s_m_y_cop_01", 7));
  CHECK(book.Failed(31, "s_m_y_cop_01", 7, now + kPersonAskAgainMs, "busy"));
  CHECK(!book.Failed(31, "s_m_y_cop_01", 7, now + 2 * kPersonAskAgainMs, "busy"));
  CHECK(book.Now(31, "s_m_y_cop_01", 7, now + 10 * kPersonAskAgainMs, false) == NotMade::kGivenUp);
  CHECK(book.Now(34, "s_m_y_cop_01", 7, now + 10 * kPersonAskAgainMs, false) == NotMade::kAsk);

  // Explicit Made(item, kit, film) clears a given-up kit too; Clear() resets everything.
  CHECK(!book.KnownGood(kMale, 7));
  book.Made(1, kMale, 7);
  CHECK(book.KnownGood(kMale, 7));
  CHECK(book.Now(4, kMale, 7, now, false) == NotMade::kAsk && !book.Why(4, kMale, 7));
  for (int i = 0; i < kPersonAsks; ++i) book.Failed(40, kFemale, 7, now + static_cast<uint64_t>(i) * kPersonAskAgainMs, "nope");
  CHECK(book.Now(41, kFemale, 7, now, false) == NotMade::kGivenUp);
  book.Clear();
  CHECK(!book.KnownGood(kMale, 7));
  CHECK(book.Now(41, kFemale, 7, now, false) == NotMade::kAsk && !book.Why(41, kFemale, 7));

  // A single hanging (late != 0) task for an unproven kit holds off all clones until that task finishes,
  // whereas a KnownGood kit is not held off across other items by one slow clone.
  uint32_t late_ask = 91;
  const auto late_runs = [&](uint32_t late) { return late == late_ask; };
  CHECK(book.Failed(50, kMale, 7, now, kWhy, late_ask));
  CHECK(book.Now(51, kMale, 7, now, false) == NotMade::kGivenUp);
  CHECK(book.Why(51, kMale, 7) && *book.Why(51, kMale, 7) == kWhy);
  book.Ended(late_runs);
  CHECK(book.Now(51, kMale, 7, now, false) == NotMade::kGivenUp);
  late_ask = 0;
  book.Ended(late_runs);
  CHECK(book.Now(51, kMale, 7, now, false) == NotMade::kAsk);

  book.Made(60, "s_m_y_cop_01", 7);
  CHECK(book.KnownGood("s_m_y_cop_01", 7));
  CHECK(book.Failed(61, "s_m_y_cop_01", 7, now, kWhy, 92));
  CHECK(book.Now(61, "s_m_y_cop_01", 7, now, false) == NotMade::kGivenUp);
  CHECK(book.Now(62, "s_m_y_cop_01", 7, now, false) == NotMade::kAsk);
}

int main() {
  TestUncreatableKitPropagatesAcrossActors();
  TestAnUnfinishedOneIsNotAskedForTwice();
  TestTheCoverGoesWithoutARefusedCar();
  TestPlayWaitsForTheNextAsk();
  TestFailuresCountOneAfterAnother();
  TestAFisheyeBendsWhatIsDrawnOverIt();
  TestAPersonNotMadeIsAskedForAgain();
  TestAnActorRecastLetsGoOfASoldierOfAnotherKind();
  TestALineOfSightGoesThroughThePointClicked();
  TestAFigureStandsOnItsSpot();
  TestAHeadingIsTheRotationTheGameKeeps();
  TestAnActorCanBeTurnedTowardAPoint();
  TestHeadingsAreComparedTheShortWayRound();
  TestAPointShowsWhereTheLensPutsIt();
  TestTheRollTurnsThePicture();
  TestAClickBelowTheHorizonIsOnTheGround();
  TestTheGroundPointOfAClickShowsWhereTheClickWas();
  TestAClickTakesTheSoldierItIsOn();
  return test::Finish("cast_tests");
}
