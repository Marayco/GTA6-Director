// How a scene is started on an actor (core/scene_start.h): at a seat or in place first by its name,
// each way given its time, then the other way, then given up.

#include "core/scene_start.h"

#include "check.h"

using namespace gta6d;

namespace {

constexpr uint32_t kDance = 0x1111, kSofa = 0x2222, kLying = 0x3333;

// A dance: told in place, and the game takes it within the wait (it holds the task on its way in).
void ASceneStartsInPlace() {
  SceneStart start;
  CHECK(NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, 1000) == SceneStep::TellInPlace);
  CHECK(!start.straight);
  CHECK(NextSceneStep(&start, kDance, false, true, false, SceneWay::None, false, 1500) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kDance, true, true, false, SceneWay::None, false, 2600) == SceneStep::Nothing);
  CHECK(start.settled && !start.failed && start.way == SceneWay::InPlace);
  CHECK(NextSceneStep(&start, kDance, true, true, false, SceneWay::InPlace, false, 90000) == SceneStep::Nothing);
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
  CHECK(NextSceneStep(&start, kSofa, false, false, false, SceneWay::None, true, 0) == SceneStep::TellAtSeat);
  CHECK(NextSceneStep(&start, kSofa, true, true, false, SceneWay::None, true, 1400) == SceneStep::Nothing);
  CHECK(start.settled && start.way == SceneWay::AtSeat);
}

// 2026-12-15: "Lying Ground On Left" was called refused after 2.5 s in place; the game says the ped
// is in it only when it lies, 10.4 s after it was told. In place a scene it holds has that long.
void LyingDownTakesItsTime() {
  SceneStart start;
  CHECK(NextSceneStep(&start, kLying, false, false, false, SceneWay::None, false, 0) == SceneStep::TellInPlace);
  CHECK(NextSceneStep(&start, kLying, false, true, false, SceneWay::None, false, 2500) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kLying, false, true, false, SceneWay::None, false, 10000) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kLying, true, true, false, SceneWay::None, false, 10400) == SceneStep::Nothing);
  CHECK(start.settled && !start.failed && start.way == SceneWay::InPlace);
}

// A scene without a seat in its name that is one all the same: the ped holds it in place and never goes into it;
// after its time in place, at a seat.
void AnUnnamedSeatIsFoundTheSlowWay() {
  SceneStart start;
  CHECK(NextSceneStep(&start, kSofa, false, false, false, SceneWay::None, false, 0) == SceneStep::TellInPlace);
  CHECK(NextSceneStep(&start, kSofa, false, true, false, SceneWay::None, false, kPlaceTakesMs - 1) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kSofa, false, true, false, SceneWay::None, false, kPlaceTakesMs) == SceneStep::TellAtSeat);
  CHECK(NextSceneStep(&start, kSofa, true, true, false, SceneWay::None, false, kPlaceTakesMs + 200) == SceneStep::Nothing);
  CHECK(start.settled && start.way == SceneWay::AtSeat);
}

// The way that worked is the first one the next time, whatever the name says, and the other one is
// still tried after it.
void TheKnownWayComesFirst() {
  SceneStart start;
  CHECK(NextSceneStep(&start, kSofa, false, false, false, SceneWay::AtSeat, false, 0) == SceneStep::TellAtSeat);
  CHECK(NextSceneStep(&start, kSofa, false, false, false, SceneWay::AtSeat, false, kSeatTakesMs - 1) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kSofa, false, false, false, SceneWay::AtSeat, false, kSeatTakesMs) == SceneStep::TellInPlace);
  CHECK(NextSceneStep(&start, kSofa, true, true, false, SceneWay::AtSeat, false, kSeatTakesMs + 100) == SceneStep::Nothing);
  CHECK(start.way == SceneWay::InPlace);
  SceneStart other;
  CHECK(NextSceneStep(&other, kSofa, false, false, false, SceneWay::InPlace, true, 0) == SceneStep::TellInPlace);
}

// A woman's scene on a man: the game takes it neither way. Dropped each time, it is told again in place a few
// times, never at a seat (its name has none), and given up.
void ASceneTheGameDoesNotTakeIsGivenUp() {
  SceneStart start;
  uint64_t now = 0;
  CHECK(NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, now) == SceneStep::TellInPlace);
  for (int tell = 2; tell <= kMostTells; ++tell) {
    CHECK(NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, now + 1) == SceneStep::Nothing);
    CHECK(NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, now + kDroppedForMs) == SceneStep::Nothing);
    now += 1 + kDroppedForMs;
    CHECK(NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, now) == SceneStep::TellInPlace);
    CHECK(start.straight && start.tells == tell);
  }
  NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, now + 1);
  now += 1 + kDroppedForMs;
  CHECK(NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, now) == SceneStep::GiveUp);
  CHECK(start.settled && start.failed && start.way == SceneWay::None && !start.tried_seat);
  CHECK(NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, 600000) == SceneStep::Nothing);
}

// Their leans by a car, told while the
// film stood, were taken and then dropped when the world stood again before they leaned; after 13 s they were told at
// a seat, 0.45 m up, leaning on nothing. Now a tell dropped is sent again, straight in, until the game holds it.
void ADroppedTellIsSentAgain() {
  constexpr uint32_t kLean = 0x7AE9D82E;
  // The world stands: half a second of it was let run for the tell, and the task is gone.
  SceneStart start;
  CHECK(NextSceneStep(&start, kLean, false, false, true, SceneWay::None, false, 1000) == SceneStep::TellInPlace);
  CHECK(NextSceneStep(&start, kLean, false, true, true, SceneWay::None, false, 1033) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kLean, false, false, true, SceneWay::None, false, 1000 + kTaskShowsMs - 1) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kLean, false, false, true, SceneWay::None, false, 1000 + kTaskShowsMs) == SceneStep::TellInPlace);
  CHECK(start.straight && start.way == SceneWay::InPlace && start.tells == 2);
  // Taken this time.
  CHECK(NextSceneStep(&start, kLean, false, true, true, SceneWay::None, false, 1600) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kLean, true, true, true, SceneWay::None, false, 2100) == SceneStep::Nothing);
  CHECK(start.settled && !start.failed && !start.tried_seat);
  // The world runs: a moment without the task on the way in is no drop (0.2 to 0.7 s were seen); a while is.
  SceneStart running;
  CHECK(NextSceneStep(&running, kLean, false, false, false, SceneWay::None, false, 0) == SceneStep::TellInPlace);
  CHECK(NextSceneStep(&running, kLean, false, true, false, SceneWay::None, false, 33) == SceneStep::Nothing);
  CHECK(NextSceneStep(&running, kLean, false, false, false, SceneWay::None, false, 268) == SceneStep::Nothing);
  CHECK(NextSceneStep(&running, kLean, false, false, false, SceneWay::None, false, 968) == SceneStep::Nothing);
  CHECK(NextSceneStep(&running, kLean, false, true, false, SceneWay::None, false, 1000) == SceneStep::Nothing);
  CHECK(NextSceneStep(&running, kLean, false, false, false, SceneWay::None, false, 2000) == SceneStep::Nothing);
  CHECK(NextSceneStep(&running, kLean, false, false, false, SceneWay::None, false, 2000 + kDroppedForMs - 1) == SceneStep::Nothing);
  CHECK(NextSceneStep(&running, kLean, false, false, false, SceneWay::None, false, 2000 + kDroppedForMs) == SceneStep::TellInPlace);
  // A seat scene dropped every time goes to its seat after the tells.
  SceneStart sofa;
  uint64_t now = 0;
  CHECK(NextSceneStep(&sofa, kSofa, false, false, true, SceneWay::InPlace, true, now) == SceneStep::TellInPlace);
  SceneStep step = SceneStep::Nothing;
  for (int i = 0; i < kMostTells; ++i) {
    NextSceneStep(&sofa, kSofa, false, false, true, SceneWay::InPlace, true, now + 1);
    now += kTaskShowsMs;
    step = NextSceneStep(&sofa, kSofa, false, false, true, SceneWay::InPlace, true, now);
  }
  CHECK(step == SceneStep::TellAtSeat && !sofa.straight);
}

// A scene that played and that the game let go of (the person's Actor 4 stood with his phone, the scene over) is
// told again while its clip lasts, straight in: after a while with the world running, at once with it standing.
// One the game keeps letting go is given up in the end.
void ALostSceneIsToldAgain() {
  SceneStart start;
  CHECK(NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, 0) == SceneStep::TellInPlace);
  CHECK(NextSceneStep(&start, kDance, true, true, false, SceneWay::None, false, 2000) == SceneStep::Nothing);
  CHECK(start.settled);
  CHECK(NextSceneStep(&start, kDance, false, true, false, SceneWay::None, false, 30000) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, 40000) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kDance, true, true, false, SceneWay::None, false, 41000) == SceneStep::Nothing);
  // Let go for good.
  CHECK(NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, 50000) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, 50000 + kLostForMs - 1) == SceneStep::Nothing);
  CHECK(NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, 50000 + kLostForMs) == SceneStep::TellInPlace);
  CHECK(!start.settled && start.straight && start.lost_times == 1);
  CHECK(NextSceneStep(&start, kDance, true, true, false, SceneWay::None, false, 54000) == SceneStep::Nothing);
  CHECK(start.settled);
  // Let go while the world stands (a pause): told again at once.
  CHECK(NextSceneStep(&start, kDance, false, false, true, SceneWay::None, false, 60000) == SceneStep::TellInPlace);
  CHECK(start.lost_times == 2);
  CHECK(NextSceneStep(&start, kDance, true, true, true, SceneWay::None, false, 60600) == SceneStep::Nothing);
  // A seat scene is told again at its seat.
  SceneStart sofa;
  CHECK(NextSceneStep(&sofa, kSofa, false, false, false, SceneWay::None, true, 0) == SceneStep::TellAtSeat);
  CHECK(NextSceneStep(&sofa, kSofa, true, true, false, SceneWay::None, true, 1000) == SceneStep::Nothing);
  CHECK(NextSceneStep(&sofa, kSofa, false, false, false, SceneWay::None, true, 2000) == SceneStep::Nothing);
  CHECK(NextSceneStep(&sofa, kSofa, false, false, false, SceneWay::None, true, 2000 + kLostForMs) == SceneStep::TellAtSeat);
  // Let go time after time: given up.
  uint64_t now = 100000;
  SceneStep step = SceneStep::Nothing;
  for (int i = 0; i <= kMostLosses && step != SceneStep::GiveUp; ++i) {
    NextSceneStep(&start, kDance, true, true, false, SceneWay::None, false, now);
    NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, now + 100);
    step = NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, now + 100 + kLostForMs);
    now += 10000;
  }
  CHECK(step == SceneStep::GiveUp && start.failed);
}

// Another scene begins anew, and so does the same one asked for again (the caller clears the start).
void AnotherSceneBeginsAnew() {
  SceneStart start;
  NextSceneStep(&start, kDance, false, false, false, SceneWay::None, false, 0);
  NextSceneStep(&start, kDance, true, true, false, SceneWay::None, false, 1000);
  CHECK(NextSceneStep(&start, kSofa, false, false, false, SceneWay::None, true, 2000) == SceneStep::TellAtSeat);
  CHECK(!start.settled && start.scene == kSofa);
  start = SceneStart{};
  CHECK(NextSceneStep(&start, kSofa, false, false, false, SceneWay::None, true, 3000) == SceneStep::TellAtSeat);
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

// 2026-12-17: a game that took no scene at all had every actor's scene given up, and it stayed off. A given-up scene
// is asked for again when they do something.
void AGivenUpSceneIsAskedAgain() {
  // Not given up: nothing to ask again.
  CHECK(!SceneTriedAgain(false, true, true, false, 10, 200));
  // Given up and nothing done: left alone (thirty tells run the world for half a minute).
  CHECK(!SceneTriedAgain(true, false, false, false, 188, 188));
  CHECK(!SceneTriedAgain(true, false, true, true, 300, 188));   // the film plays on through it
  // The mark moved, the film started or stopped, or the playhead was moved: again.
  CHECK(SceneTriedAgain(true, true, false, false, 188, 188));
  CHECK(SceneTriedAgain(true, false, true, false, 188, 188));
  CHECK(SceneTriedAgain(true, false, false, true, 400, 188));
  CHECK(SceneTriedAgain(true, false, false, false, 189, 188));
  // The place it was told in has come since: once more, without a hand on anything.
  CHECK(SceneTriedAgain(true, false, false, false, 188, 188, true));
  CHECK(SceneTriedAgain(true, false, true, true, 300, 188, true));
  CHECK(!SceneTriedAgain(false, false, false, false, 188, 188, true));
  // From its first tell.
  SceneStart start;
  CHECK(NextSceneStep(&start, kDance, false, false, true, SceneWay::None, false, 0) == SceneStep::TellInPlace);
  start.failed = true;
  start.settled = true;
  CHECK(NextSceneStep(&start, kDance, false, false, true, SceneWay::None, false, 900) == SceneStep::Nothing);
  start = SceneStart{};
  CHECK(NextSceneStep(&start, kDance, false, false, true, SceneWay::None, false, 1000) == SceneStep::TellInPlace);
  CHECK(start.tells == 1 && !start.failed && !start.straight);
}

// A scene refused while its place was on its way is asked for once more when that has come, and only then.
void OnceMoreWhenThePlaceHasCome() {
  SceneAndPlace round;
  round.Tick(true, 3);
  CHECK(!round.Again(false, 3));   // still on its way
  CHECK(round.Again(false, 4));
  CHECK(!round.Again(true, 4));    // not in the middle of a film that plays or a video
  // It was begun when the place was there: another place the camera goes to is nothing to it.
  round = SceneAndPlace();
  round.Tick(false, 4);
  CHECK(!round.Again(false, 4) && !round.Again(false, 5) && !round.Again(false, 9));
  // The place came while it was being told: once more.
  round = SceneAndPlace();
  round.Tick(true, 5);
  round.Tick(false, 6);
  CHECK(round.Again(false, 6));
}

// Told before what they stand on had come, the game sets them down on the ground under it: told again.
void OutOfTheGroundWhenThePlaceHasCome() {
  SceneAndPlace round;
  round.Tick(true, 3);
  const float deck = 4.22f, ground = 2.52f;
  CHECK(!round.Sank(false, 3, ground, deck, false, 0));   // nothing to stand on there yet
  CHECK(round.Sank(false, 3, ground, deck, true, 0));     // the deck is there, though the place is not whole
  CHECK(round.Sank(false, 4, ground, deck, false, 0));    // the place has come, whatever a ray finds
  CHECK(round.Sank(false, 4, 2.93f, deck, false, 0));     // pushed up a little as the deck came
  CHECK(!round.Sank(false, 4, deck - 0.05f, deck, true, 0) && !round.Sank(false, 4, deck, deck, true, 0));   // it stands right
  CHECK(!round.Sank(false, 4, deck + 0.45f, deck, true, 0));   // on a seat
  CHECK(!round.Sank(true, 4, ground, deck, true, 0));     // not in the middle of a film that plays or a video
  CHECK(round.Sank(false, 4, ground, deck, true, 2) && !round.Sank(false, 4, ground, deck, true, SceneAndPlace::kMostLifts));   // not for ever
  // A place that was there from the first: a scene that goes down (off a ledge) is meant to.
  round = SceneAndPlace();
  round.Tick(false, 4);
  CHECK(!round.Sank(false, 5, ground, deck, true, 0) && !round.MaySink(false, ground, deck, 0));
}

}  // namespace

// Told as the film played, and the film stopped before the game played it: the world runs until it does, ten seconds of
// it at most (2026-12-18, three leans held their tasks and stood empty after a stop).
void AnUnfinishedTellGetsTheWorldsTime() {
  CHECK(WorldRunsForATell(true, true, false, false, 0));
  CHECK(WorldRunsForATell(true, true, false, false, kTellRunsMs - 1));
  CHECK(!WorldRunsForATell(true, true, false, false, kTellRunsMs));
  CHECK(!WorldRunsForATell(false, true, false, false, 100));   // the world runs anyway
  CHECK(!WorldRunsForATell(true, true, true, false, 100));     // in it
  CHECK(!WorldRunsForATell(true, true, false, true, 100));     // it played already
  CHECK(!WorldRunsForATell(true, false, false, false, 100));   // nothing held: told again by NextSceneStep
}

int main() {
  AnUnfinishedTellGetsTheWorldsTime();
  OutOfTheGroundWhenThePlaceHasCome();
  ASceneStartsInPlace();
  ASeatsSceneIsToldAtASeat();
  LyingDownTakesItsTime();
  AnUnnamedSeatIsFoundTheSlowWay();
  TheKnownWayComesFirst();
  ASceneTheGameDoesNotTakeIsGivenUp();
  ADroppedTellIsSentAgain();
  ALostSceneIsToldAgain();
  AnotherSceneBeginsAnew();
  ASceneWaitsForTheMark();
  ASeatHasAHeight();
  AGivenUpSceneIsAskedAgain();
  OnceMoreWhenThePlaceHasCome();
  return test::Finish("scene_start_tests");
}
