// When the game is told that its camera has cut (core/cut_told.h).

#include "core/cut_told.h"

#include <cmath>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

FlyPose At(float x, float y = 0, float z = 0, float yaw = 0, float pitch = 0) {
  FlyPose pose;
  pose.position[0] = x;
  pose.position[1] = y;
  pose.position[2] = z;
  pose.yaw = yaw;
  pose.pitch = pitch;
  return pose;
}

// A view the film puts, in a world that stands or runs.
bool Placed(CutsTold& cuts, const FlyPose& pose, bool cut, bool stands) { return cuts.Step({pose, true, cut, stands}).cut; }
// ... or a hand flies: whether its light begins anew. A cut is never told, or all the game keeps of the pictures would go.
bool Flown(CutsTold& cuts, const FlyPose& pose, bool stands, float ran = 0) {
  const CutsTold::Told told = cuts.Step({pose, false, false, stands, ran});
  CHECK(!told.cut);
  return told.anew;
}
// The camera rests in a world that stands, let run by `ran` seconds in each tick: how often its light begins anew.
int Rests(CutsTold& cuts, const FlyPose& pose, int ticks, float ran = 0, bool placed = false) {
  int begun = 0;
  for (int i = 0; i < ticks; ++i) {
    const CutsTold::Told told = cuts.Step({pose, placed, false, true, ran});
    CHECK(!told.cut);
    begun += told.anew ? 1 : 0;
  }
  return begun;
}

// From a recorded view of 2026-12-28, the playhead dragged through it with the world standing: 2.7 m in all, none of its
// steps as far as 60 cm, from a dark room to a white yard. The brightness never followed.
void EachStepOfADragIsACut() {
  const std::vector<FlyPose> steps = {
      At(-349.903f, 3.712f, -1675.649f, 1.058f, -0.098f), At(-350.372f, 3.692f, -1675.775f, 1.049f, -0.075f),
      At(-350.750f, 3.697f, -1675.894f, 1.047f, -0.070f), At(-351.285f, 3.707f, -1676.112f, 1.047f, -0.070f),
      At(-351.486f, 3.716f, -1676.226f, 1.047f, -0.070f), At(-351.732f, 3.745f, -1676.425f, 1.047f, -0.135f),
      At(-351.716f, 3.730f, -1676.580f, 1.095f, -0.143f), At(-352.217f, 3.738f, -1676.899f, 1.260f, -0.137f)};
  CutsTold cuts;
  Placed(cuts, At(-340, 5, -1670), false, true);
  int told = 0;
  for (const FlyPose& step : steps) {
    told += Placed(cuts, step, true, true) ? 1 : 0;
    // The hand rests: the film puts the same view again, and nothing is told of a camera that stands.
    for (int i = 0; i < 5; ++i) CHECK(!Placed(cuts, step, false, true));
    CHECK(!Placed(cuts, step, true, true));
  }
  CHECK(told == static_cast<int>(steps.size()));
}

// Played, or made into a video: the cut of the film once, in the tick of its first view, and nothing for how far a shot goes.
void ACutOfTheFilmIsToldOnce() {
  CutsTold cuts;
  int told = 0;
  for (int i = 0; i < 60; ++i) told += Placed(cuts, At(static_cast<float>(i) * 8.0f), false, false) ? 1 : 0;
  CHECK(told == 0);
  CHECK(Placed(cuts, At(-300, 2, -40), true, false));
  for (int i = 0; i < 60; ++i) told += Placed(cuts, At(-300 + static_cast<float>(i) * 0.1f, 2, -40), false, false) ? 1 : 0;
  CHECK(told == 0);
  // A turn on the spot is one too. Less than the game counts is none.
  CHECK(Placed(cuts, At(-294.1f, 2, -40, 2.0f), true, false));
  CHECK(!Placed(cuts, At(-294.1f, 2.004f, -40, 2.004f), true, false));
}

// The views one picture is made of, by the points of its lens or as the parts of a large still, are one view.
void ThePartsOfOnePictureAreNoCuts() {
  for (const bool stands : {true, false}) {
    CutsTold cuts;
    CHECK(Placed(cuts, At(10), true, stands));
    for (int i = 0; i < 64; ++i) CHECK(!Placed(cuts, At(10 + (i % 2 ? 0.4f : -0.4f), 0, 0, i % 2 ? 0.5f : -0.5f), false, stands));
  }
  // Nor has a corner of a wide still a light of its own.
  CutsTold cuts;
  CHECK(Placed(cuts, At(10), true, true));
  for (int i = 0; i < 64; ++i) {
    const CutsTold::Told told = cuts.Step({At(10, 0, 0, i % 2 ? 0.9f : -0.9f), true, false, true, 0, false, true});
    CHECK(!told.cut && !told.anew);
  }
}

void TheFirstViewIsWhatItIsSaidToBe() {
  CutsTold put, flown;
  CHECK(Placed(put, At(3), true, true));
  CHECK(!Flown(flown, At(3), true));
}

// From a dark office into a bright lobby by hand, 6.7 m through a world that stands: lights on the way, and one for the place
// where it comes to rest, slowly or dead.
void AFlightThroughAWorldThatStandsIsLitEverySoOften() {
  for (const bool gently : {false, true}) {
    CutsTold cuts;
    CHECK(Rests(cuts, At(0), 30) == 0);
    float x = 0, step = 0.1f;
    int told = 0;
    while (x < (gently ? 6.2f : 6.7f)) told += Flown(cuts, At(x += step), true) ? 1 : 0;
    if (gently) {
      while (step > 2e-4f) told += Flown(cuts, At(x += step *= 0.8f), true) ? 1 : 0;
    }
    CHECK(told == 3);
    CHECK(Rests(cuts, At(x), 2) == 0);
    CHECK(Rests(cuts, At(x), 600) == 1);   // once, and not again and again
  }
}

// Shift held: 80 cm a picture. It is lit all along, and its pictures are not torn from those before.
void AFastFlightTellsNoCut() {
  CutsTold cuts;
  int told = 0;
  for (int i = 0; i <= 90; ++i) told += Flown(cuts, At(static_cast<float>(i) * 0.8f), true) ? 1 : 0;
  CHECK(told == 30);
}

// However it came there: slower than the game takes for a cut, dead 1.7 m after the last one, or out of a wall that one was in.
void WhereTheCameraRestsItsLightBeginsAnew() {
  CutsTold slow;
  float x = 0;
  for (int i = 0; i < 300; ++i) CHECK(!Flown(slow, At(x += 0.005f), true));   // 1.5 m
  CHECK(Rests(slow, At(x), 300) == 1);
  for (const float further : {1.7f, 1.0f, 0.05f, 0.004f}) {
    CutsTold cuts;
    CHECK(Placed(cuts, At(0), true, true));
    Rests(cuts, At(0), 10);
    const int steps = further > 0.1f ? 20 : 1;
    for (int i = 1; i <= steps; ++i) CHECK(!Flown(cuts, At(further * static_cast<float>(i) / static_cast<float>(steps)), true));
    CHECK(Rests(cuts, At(further), 300) == 1);
  }
  // A cut that was told is enough: one light, for a view the film puts and holds as for the person's own.
  for (const bool placed : {false, true}) {
    CutsTold cuts;
    Rests(cuts, At(0), 10);
    CHECK(Placed(cuts, At(40), true, true));
    CHECK(Rests(cuts, At(40), 300, 0, placed) == 0);
    // Frame by frame along a slow shot, each of them less than the game counts.
    for (int i = 1; i <= 50; ++i) CHECK(!Placed(cuts, At(40 + static_cast<float>(i) * 0.004f), true, true));
    CHECK(Rests(cuts, At(40.2f), 300, 0, placed) == 1);
  }
}

// The world runs a moment while it stands, for somebody who is posed in another place: what is seen is not what the light was
// begun for. In a longer run the light follows by itself.
void AfterAMomentsRunTheLightBeginsAnew() {
  constexpr float kTick = 1.0f / 30;
  CutsTold cuts;
  CHECK(Placed(cuts, At(5), true, true));
  CHECK(Rests(cuts, At(5), 5, kTick) == 0);     // 0.15 s, not while they last
  CHECK(Rests(cuts, At(5), 300) == 1);
  CHECK(Rests(cuts, At(5), 75, kTick) == 0);    // 2.5 s
  CHECK(Rests(cuts, At(5), 300) == 0);
  CHECK(Rests(cuts, At(5), 300, 1e-6f) == 0);   // it creeps as it stands: that is no run
  // Pieces of it in a dark view, and then 6.6 m by hand to a bright one.
  Rests(cuts, At(5), 5, kTick);
  int told = 0;
  for (int i = 1; i <= 66; ++i) told += Flown(cuts, At(5 + static_cast<float>(i) * 0.1f), true) ? 1 : 0;
  CHECK(told == 3);
  CHECK(Rests(cuts, At(11.6f), 300) == 1);
  // Its place has come in.
  CHECK(cuts.Step({At(11.6f), false, false, true, 0, true}).anew);
  CHECK(Rests(cuts, At(11.6f), 300) == 0);
}

// How often the light begins anew between the views of a picture, or of a video's: never. `changes`: the place comes in then.
int Taken(CutsTold& cuts, float x, bool stands, bool changes = false) {
  int begun = 0;
  for (int i = 0; i < 60; ++i) {
    const FlyPose view = At(x + (i / 10 % 2 ? 0.4f : -0.4f));
    const CutsTold::Told told = cuts.Step({view, true, false, stands, 0, changes && i == 30, true});
    CHECK(!told.cut);
    begun += told.anew ? 1 : 0;
  }
  return begun;
}

void NothingBeginsWhilePicturesAreTaken() {
  for (const bool stands : {true, false}) {
    CutsTold cuts;
    CHECK(Placed(cuts, At(10), true, true));
    CHECK(Rests(cuts, At(10), 30) == 0);
    CHECK(Taken(cuts, 10, stands) == 0);
    if (stands) CHECK(Rests(cuts, At(10), 300) == 0);   // back where it was, in the light it had
  }
  // A cut of the film is told all the same.
  CutsTold cuts;
  Placed(cuts, At(0), false, true);
  CHECK(cuts.Step({At(30), true, true, true, 0, false, true}).cut);
}

// A still asked for in the middle of a flight, a metre past the last cut: its view is held, and has its light before the
// first picture is read. So it has when the place comes in while it waits. What comes in later is made up for after it.
void AStillHasItsLightBeforeItIsTaken() {
  CutsTold cuts;
  CHECK(Placed(cuts, At(0), true, true));
  for (int i = 1; i <= 10; ++i) CHECK(!Flown(cuts, At(static_cast<float>(i) * 0.1f), true));
  CHECK(Rests(cuts, At(1), 60, 0, true) == 1);
  CHECK(cuts.Step({At(1), true, false, true, 0, true}).anew);
  CHECK(Rests(cuts, At(1), 60, 0, true) == 0);
  CHECK(Taken(cuts, 1, true, true) == 0);
  CHECK(Rests(cuts, At(1), 300) == 1);
}

// A pause, or a film that runs into a freeze or to its end. The tick that sees it has the last frame played still, and the
// camera goes on by it. The light has followed until then: none is begun, or a room looked at for long could flash.
void APauseBeginsNoLight() {
  constexpr float kTick = 1.0f / 30;
  for (const bool placed : {true, false}) {
    for (const float each : {0.0f, placed ? 0.05f : 0.0f}) {
      CutsTold cuts;
      float x = 0;
      for (int play = 0; play < 3; ++play) {
        for (int i = 0; i < 150; ++i) {
          const CutsTold::Told told = cuts.Step({At(x += each), placed, false, false, kTick});
          CHECK(!told.cut && !told.anew);
        }
        const CutsTold::Told told = cuts.Step({At(x += each), placed, false, true, kTick});
        CHECK(!told.cut && !told.anew);
        CHECK(Rests(cuts, At(x), 300, 1e-4f) == 0);
      }
    }
  }
}

// Behind a hand that flew it is late, where the world comes to stand before it is there.
void APauseInAFlightBeginsOne() {
  constexpr float kTick = 1.0f / 30;
  for (const float after : {0.0f, 0.5f, 2.0f}) {
    CutsTold cuts;
    float x = 0;
    for (int i = 0; i < 60; ++i) CHECK(!Flown(cuts, At(x += 0.1f), false, kTick));
    for (float ran = 0; ran < after; ran += kTick) CHECK(!Flown(cuts, At(x), false, kTick));
    CHECK(!Flown(cuts, At(x), true, kTick));
    CHECK(Rests(cuts, At(x), 300, 1e-4f) == (after < CutsTold::kFollows ? 1 : 0));
    // That was it: played on for a moment and paused, there is nothing left of it.
    for (int i = 0; i < 5; ++i) CHECK(!Flown(cuts, At(x), false, kTick));
    CHECK(!Flown(cuts, At(x), true, kTick));
    CHECK(Rests(cuts, At(x), 300, 1e-4f) == 0);
  }
}

// A camera on somebody who walks, runs or drives past goes along with them for the twentieth of a second the world still
// creeps after a pause (core/stand_step.h), some hundred ticks: not a light for every thousandth of it.
void AViewOnSomebodyWhoCreepsIsNotLitAgainAndAgain() {
  struct On { float speed, off; int lights; };   // metres a second, and from the camera
  for (const On on : {On{1.5f, 3, 0}, On{5, 2, 0}, On{30, 5, 1}}) {
    CutsTold cuts;
    float yaw = 0;
    for (int i = 0; i < 90; ++i) CHECK(!cuts.Step({At(0, 0, 0, yaw += on.speed / on.off / 30), true, false, false, 1.0f / 30}).anew);
    CHECK(!cuts.Step({At(0, 0, 0, yaw += on.speed / on.off / 30), true, false, true, 1.0f / 30}).anew);
    int begun = 0;
    for (int i = 0; i < 900; ++i) {
      const float ran = i < 500 ? 1e-4f : 1e-6f;
      const CutsTold::Told told = cuts.Step({At(0, 0, 0, yaw += on.speed / on.off * ran), true, false, true, ran});
      CHECK(!told.cut);
      begun += told.anew ? 1 : 0;
    }
    CHECK(begun == on.lights);
  }
}

// The shot stands still between two moments while its camera flies on, 12 m in three seconds from a dark room into the sun:
// its light follows in steps of a door's width, as that of a flight by hand. In a video it begins with a picture, never between
// the samples it is made of.
void AFlightThroughAFreezeIsLitEverySoOften() {
  constexpr float kEach = 12.0f / 90;
  for (const int samples : {1, 8}) {
    CutsTold cuts;
    float x = 0;
    for (int i = 0; i < 30; ++i) CHECK(!cuts.Step({At(x += kEach), true, false, false, 1.0f / 30, false, true, true}).anew);
    CHECK(!cuts.Step({At(x), true, false, true, 1.0f / 30, false, true, true}).anew);   // the picture it freezes with
    int begun = 0;
    for (int i = 1; i <= 90; ++i) {
      for (int j = 0; j < samples; ++j) {
        const float at = x + (static_cast<float>(i) + 0.5f * static_cast<float>(j) / static_cast<float>(samples)) * kEach;
        for (int tick = 0; tick < 5; ++tick) {   // the camera is held there until it is read
          const bool opens = j == 0 && tick == 0;
          const CutsTold::Told told = cuts.Step({At(at), true, false, true, 1e-6f, false, true, opens});
          CHECK(!told.cut && (opens || !told.anew));
          begun += told.anew ? 1 : 0;
        }
      }
    }
    CHECK(begun == 6 || begun == 7);
  }
  // Played in the editor, where each tick is a picture, and paused in it.
  CutsTold cuts;
  float x = 0;
  for (int i = 0; i < 30; ++i) CHECK(!cuts.Step({At(x += kEach), true, false, false, 1.0f / 30}).anew);
  CHECK(!cuts.Step({At(x), true, false, true, 1.0f / 30}).anew);
  int begun = 0;
  for (int i = 0; i < 90; ++i) {
    const CutsTold::Told told = cuts.Step({At(x += kEach), true, false, true, 1e-4f});
    CHECK(!told.cut);
    begun += told.anew ? 1 : 0;
  }
  CHECK(begun == 6 || begun == 7);
  CHECK(Rests(cuts, At(x), 300) == 1);
}

// As measured from a yard in the sun into a dark hall, the world standing: what a picture is taken of has come down by then.
void OutOfTheSunTheDarkIsWaitedFor() {
  struct Seen { double seconds, light; };
  const std::vector<Seen> told = {{0, 63}, {0.5, 52}, {1, 42}, {3, 24}, {60, 24}};
  const std::vector<Seen> begun = {{0, 54}, {0.5, 43}, {2, 26}, {5, 22.5}, {60, 22.5}};
  for (const std::vector<Seen>& seen : {told, begun}) {
    size_t i = 1;
    while (seen[i].seconds < kLightComes) ++i;
    const double share = (kLightComes - seen[i - 1].seconds) / (seen[i].seconds - seen[i - 1].seconds);
    const double light = seen[i - 1].light + share * (seen[i].light - seen[i - 1].light);
    CHECK(light < seen.back().light * 1.125);
  }
}

void ATurnOnTheSpotIsLitToo() {
  CutsTold cuts;
  int told = 0;
  for (int i = 0; i <= 180; ++i) told += Flown(cuts, At(0, 0, 0, static_cast<float>(i) * 0.0174533f), true) ? 1 : 0;
  CHECK(told >= 3 && told <= 4);
}

void AFlightThroughAWorldThatRunsIsNone() {
  CutsTold cuts;
  for (int i = 0; i < 300; ++i) CHECK(!Flown(cuts, At(static_cast<float>(i) * 0.5f), false));
  // Its light has followed up to here: it is from here that the next flight counts.
  int told = 0;
  for (int i = 1; i <= 15; ++i) told += Flown(cuts, At(149.5f + static_cast<float>(i) * 0.1f), true) ? 1 : 0;
  CHECK(told == 0);
  CHECK(Rests(cuts, At(151), 300) == 1);
}

}  // namespace

int main() {
  EachStepOfADragIsACut();
  ACutOfTheFilmIsToldOnce();
  ThePartsOfOnePictureAreNoCuts();
  TheFirstViewIsWhatItIsSaidToBe();
  AFlightThroughAWorldThatStandsIsLitEverySoOften();
  AFastFlightTellsNoCut();
  WhereTheCameraRestsItsLightBeginsAnew();
  AfterAMomentsRunTheLightBeginsAnew();
  NothingBeginsWhilePicturesAreTaken();
  AStillHasItsLightBeforeItIsTaken();
  APauseBeginsNoLight();
  APauseInAFlightBeginsOne();
  AViewOnSomebodyWhoCreepsIsNotLitAgainAndAgain();
  AFlightThroughAFreezeIsLitEverySoOften();
  OutOfTheSunTheDarkIsWaitedFor();
  ATurnOnTheSpotIsLitToo();
  AFlightThroughAWorldThatRunsIsNone();
  return test::Finish("cut_told_tests");
}
