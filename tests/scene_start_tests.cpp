// How a scene is started on an actor (core/scene_start.h): at a seat or in place first by its name,
// each way given its time, then the other way, then given up.

#include "core/scene_start.h"

#include "check.h"

using namespace gta6d;

namespace {

constexpr uint32_t kDance = 0x1111, kSofa = 0x2222, kLying = 0x3333;

// A dance: told in place, and the game takes it within the wait.
void ASceneStartsInPlace() {
  SceneStart start;
  CHECK(NextSceneStep(&start, kDance, false, SceneWay::None, false, 1000) == SceneStep::TellInPlace);
  CHECK(NextSceneStep(&start, kDance, false, SceneWay::None, false, 1500) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kDance, true, SceneWay::None, false, 2600) == SceneStep::Nothing);
  CHECK(start.settled && !start.failed && start.way == SceneWay::InPlace);
  // Once it plays nothing more is told, whatever the game says later (a scene ends its loop).
  CHECK(NextSceneStep(&start, kDance, false, SceneWay::InPlace, false, 90000) == SceneStep::Nothing);
}

// 2026-12-15: "Sit Sofa Interested Left" told in place was never played; told at a position it was.
// A scene with a seat in its name is told at a seat at once.
void ASeatsSceneIsToldAtASeat() {
  CHECK(SceneIsForASeat("Sofa Interested Left (Female, Male)"));
  CHECK(SceneIsForASeat("Bar Stool At Bar Interested Right (Female, Male)"));
  CHECK(SceneIsForASeat("Sit Curb (Female, Male)"));
  CHECK(SceneIsForASeat("Sit Armchair (Male)"));
  CHECK(SceneIsForASeat("Cabana Bed Left On Left (Female, Male)"));
  CHECK(!SceneIsForASeat("Lying Ground On Left (Female, Male)"));
  CHECK(!SceneIsForASeat("Lean Wall On Left (Female, Male)"));
  CHECK(!SceneIsForASeat("Dance Techno (Female)"));
  SceneStart start;
  CHECK(NextSceneStep(&start, kSofa, false, SceneWay::None, true, 0) == SceneStep::TellAtSeat);
  CHECK(NextSceneStep(&start, kSofa, true, SceneWay::None, true, 1400) == SceneStep::Nothing);
  CHECK(start.settled && start.way == SceneWay::AtSeat);
}

// 2026-12-15: "Lying Ground On Left" was called refused after 2.5 s in place; the game says the ped
// is in it only when it lies, 10.4 s after it was told. In place a scene has that long.
void LyingDownTakesItsTime() {
  SceneStart start;
  CHECK(NextSceneStep(&start, kLying, false, SceneWay::None, false, 0) == SceneStep::TellInPlace);
  CHECK(NextSceneStep(&start, kLying, false, SceneWay::None, false, 2500) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kLying, false, SceneWay::None, false, 10000) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kLying, true, SceneWay::None, false, 10400) == SceneStep::Nothing);
  CHECK(start.settled && !start.failed && start.way == SceneWay::InPlace);
}

// A scene without a seat in its name that is one all the same: after its time in place, at a seat.
void AnUnnamedSeatIsFoundTheSlowWay() {
  SceneStart start;
  CHECK(NextSceneStep(&start, kSofa, false, SceneWay::None, false, 0) == SceneStep::TellInPlace);
  CHECK(NextSceneStep(&start, kSofa, false, SceneWay::None, false, kPlaceTakesMs - 1) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kSofa, false, SceneWay::None, false, kPlaceTakesMs) == SceneStep::TellAtSeat);
  CHECK(NextSceneStep(&start, kSofa, true, SceneWay::None, false, kPlaceTakesMs + 200) == SceneStep::Nothing);
  CHECK(start.settled && start.way == SceneWay::AtSeat);
}

// The way that worked is the first one the next time, whatever the name says, and the other one is
// still tried after it.
void TheKnownWayComesFirst() {
  SceneStart start;
  CHECK(NextSceneStep(&start, kSofa, false, SceneWay::AtSeat, false, 0) == SceneStep::TellAtSeat);
  CHECK(NextSceneStep(&start, kSofa, false, SceneWay::AtSeat, false, kSeatTakesMs - 1) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kSofa, false, SceneWay::AtSeat, false, kSeatTakesMs) == SceneStep::TellInPlace);
  CHECK(NextSceneStep(&start, kSofa, true, SceneWay::AtSeat, false, kSeatTakesMs + 100) == SceneStep::Nothing);
  CHECK(start.way == SceneWay::InPlace);
  SceneStart other;
  CHECK(NextSceneStep(&other, kSofa, false, SceneWay::InPlace, true, 0) == SceneStep::TellInPlace);
}

// A woman's scene on a man: the game takes it neither way.
void ASceneTheGameDoesNotTakeIsGivenUp() {
  SceneStart start;
  CHECK(NextSceneStep(&start, kDance, false, SceneWay::None, false, 0) == SceneStep::TellInPlace);
  CHECK(NextSceneStep(&start, kDance, false, SceneWay::None, false, kPlaceTakesMs) == SceneStep::TellAtSeat);
  CHECK(NextSceneStep(&start, kDance, false, SceneWay::None, false, kPlaceTakesMs + 1000) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kDance, false, SceneWay::None, false, kPlaceTakesMs + kSeatTakesMs) == SceneStep::GiveUp);
  CHECK(start.settled && start.failed && start.way == SceneWay::None);
  CHECK(NextSceneStep(&start, kDance, false, SceneWay::None, false, 600000) == SceneStep::Nothing);
}

// Another scene begins anew, and so does the same one asked for again (the caller clears the start).
void AnotherSceneBeginsAnew() {
  SceneStart start;
  NextSceneStep(&start, kDance, false, SceneWay::None, false, 0);
  NextSceneStep(&start, kDance, true, SceneWay::None, false, 1000);
  CHECK(NextSceneStep(&start, kSofa, false, SceneWay::None, true, 2000) == SceneStep::TellAtSeat);
  CHECK(!start.settled && start.scene == kSofa);
  start = SceneStart{};
  CHECK(NextSceneStep(&start, kSofa, false, SceneWay::None, true, 3000) == SceneStep::TellAtSeat);
}

// 2026-12-15: two moved together and told their scenes in one step never sat down: the ped was put
// on its new mark a frame after the scene was told. A scene waits for the mark to stand.
void ASceneWaitsForTheMark() {
  CHECK(!SceneMayBegin(0));
  CHECK(!SceneMayBegin(kMarkStandsFrames - 1));
  CHECK(SceneMayBegin(kMarkStandsFrames));
  CHECK(SceneMayBegin(500));
}

void ASeatHasAHeight() {
  CHECK(SceneSeatHeight("Sofa Interested Left (Female, Male)") == 0.45f);
  CHECK(SceneSeatHeight("Bar Stool At Bar Interested Left (Female, Male)") == 0.75f);
  CHECK(SceneSeatHeight("Sit Curb (Female, Male)") == 0.15f);
  // A mark on the floor: the floor in front is level with it. On a bench: lower by the seat.
  CHECK(!MarkIsOnASeat(4.0f, true, 4.0f));
  CHECK(!MarkIsOnASeat(4.0f, true, 3.9f));
  CHECK(MarkIsOnASeat(4.45f, true, 4.0f));
  CHECK(MarkIsOnASeat(4.75f, true, 4.0f));
  CHECK(!MarkIsOnASeat(4.0f, true, 1.0f));     // the edge of a roof is no seat
  CHECK(!MarkIsOnASeat(4.0f, true, 4.5f));     // a step up in front
  CHECK(!MarkIsOnASeat(4.45f, false, 0.0f));   // nothing found
}

}  // namespace

int main() {
  ASceneStartsInPlace();
  ASeatsSceneIsToldAtASeat();
  LyingDownTakesItsTime();
  AnUnnamedSeatIsFoundTheSlowWay();
  TheKnownWayComesFirst();
  ASceneTheGameDoesNotTakeIsGivenUp();
  AnotherSceneBeginsAnew();
  ASceneWaitsForTheMark();
  ASeatHasAHeight();
  return test::Finish("scene_start_tests");
}
