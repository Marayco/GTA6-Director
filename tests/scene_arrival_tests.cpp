// What stands over the picture while an opened scene comes in (core/scene_arrival.h).

#include "core/scene_arrival.h"

#include "check.h"

using namespace gta6d;

namespace {

constexpr double kFrame = 1.0 / 60;

void Goes(SceneArrival* arrival, double seconds, const ArrivalNow& now) {
  for (double t = 0; t < seconds - 1e-9; t += kFrame) arrival->Step(kFrame, now);
}

ArrivalNow Whole() {
  ArrivalNow now;
  now.can = true;
  now.calm = 10;
  now.people = now.people_here = now.people_dressed = 7;
  now.vehicles = now.vehicles_here = 2;
  return now;
}

void ASceneNearbyIsShownAtOnce() {
  SceneArrival arrival;
  CHECK(!arrival.on() && arrival.shown() == 0.0f);
  arrival.Begin(40);
  CHECK(!arrival.on());
  arrival.Step(kFrame, Whole());
  CHECK(!arrival.on() && arrival.shown() == 0.0f);
}

void AFarOneIsCoveredFromItsFirstFrame() {
  SceneArrival arrival;
  arrival.Begin(8000);
  CHECK(arrival.on() && arrival.shown() == 1.0f && arrival.part() == 0.0f);
}

// The calm of the place the camera came from is no sign of this one.
void OldCalmDoesNotCount() {
  SceneArrival arrival;
  arrival.Begin(8000);
  ArrivalNow now = Whole();
  now.calm = 500;
  Goes(&arrival, 2.5, now);
  CHECK(arrival.on() && !arrival.place() && arrival.shown() == 1.0f);
  Goes(&arrival, 0.6, now);
  CHECK(arrival.place());
  Goes(&arrival, SceneArrival::kClears + 0.1, now);
  CHECK(!arrival.on());
}

void ItWaitsForAllOfIt() {
  SceneArrival arrival;
  arrival.Begin(8000);
  ArrivalNow now = Whole();
  now.calm = 0.2;
  now.people_here = 3;
  now.people_dressed = 0;
  now.vehicles_here = 0;
  Goes(&arrival, 20, now);
  CHECK(arrival.shown() == 1.0f && !arrival.place());
  CHECK(ArrivalText(arrival, now) == "Loading the map, 3 of 7 people here, 0 of 2 vehicles here");
  const float little = arrival.part();
  CHECK(little > 0.0f && little < 0.3f);
  now.calm = 4;
  now.people_here = 7;
  now.people_dressed = 5;
  now.vehicles_here = 1;
  Goes(&arrival, 1, now);
  CHECK(arrival.place() && arrival.shown() == 1.0f && arrival.part() > little && arrival.part() < 1.0f);
  CHECK(ArrivalText(arrival, now) == "5 of 7 people dressed, 1 of 2 vehicles here");
  // More is loaded after that: the place stays there, and the bar never goes back.
  const float more = arrival.part();
  now.calm = 0;
  now.people_dressed = 4;
  Goes(&arrival, 1, now);
  CHECK(arrival.place() && arrival.part() == more);
  now = Whole();
  now.more = true;
  Goes(&arrival, 1, now);
  CHECK(arrival.shown() == 1.0f && ArrivalText(arrival, now) == "Almost there");
  now.more = false;
  arrival.Step(kFrame, now);
  CHECK(arrival.part() == 1.0f && arrival.on());
  arrival.Step(SceneArrival::kClears * 0.5, now);
  CHECK(arrival.shown() > 0.3f && arrival.shown() < 0.7f);
  arrival.Step(SceneArrival::kClears, now);
  CHECK(!arrival.on() && arrival.shown() == 0.0f);
}

// A game that loads on and on does not keep the picture for ever, and neither does a person who wants to see it.
void ItEnds() {
  ArrivalNow never = Whole();
  never.calm = 0;
  SceneArrival arrival;
  arrival.Begin(8000);
  Goes(&arrival, SceneArrival::kMost - 1, never);
  CHECK(arrival.shown() == 1.0f);
  Goes(&arrival, 2, never);
  CHECK(!arrival.on());

  arrival.Begin(8000);
  Goes(&arrival, 1, never);
  arrival.Skip();
  Goes(&arrival, SceneArrival::kClears + 0.1, never);
  CHECK(!arrival.on());
  arrival.Skip();   // with nothing there it is nothing
  CHECK(!arrival.on());
}

void AnotherOneBeginsAnew() {
  SceneArrival arrival;
  arrival.Begin(8000);
  Goes(&arrival, 30, [] { ArrivalNow now = Whole(); now.vehicles_here = 0; return now; }());
  CHECK(arrival.place());
  arrival.Begin(900);
  CHECK(arrival.on() && !arrival.place() && arrival.since() == 0.0 && arrival.part() == 0.0f);
  // The same film once more, or one next to it: the camera is there already, but the place is not.
  Goes(&arrival, 5, [] { ArrivalNow now = Whole(); now.calm = 0; return now; }());
  CHECK(arrival.on() && !arrival.place());
  arrival.Begin(10);
  CHECK(arrival.on() && arrival.shown() == 1.0f && arrival.since() == 0.0);
  Goes(&arrival, 4, [] { ArrivalNow now = Whole(); now.vehicles_here = 0; return now; }());
  CHECK(arrival.on() && arrival.place());
  arrival.Begin(10);
  CHECK(!arrival.on());
  arrival.Begin(8000);
  arrival.Skip();   // the person wanted to see it
  arrival.Begin(10);
  CHECK(!arrival.on());
}

// All is there but something that is told again and again: that is not waited out.
void TheLastBitIsNotWaitedForLong() {
  SceneArrival arrival;
  arrival.Begin(8000);
  ArrivalNow now = Whole();
  now.more = true;
  Goes(&arrival, SceneArrival::kReadsBegin + SceneArrival::kMoreMost - 0.5, now);
  CHECK(arrival.shown() == 1.0f);
  Goes(&arrival, 1.5, now);
  CHECK(!arrival.on());
  arrival.Begin(8000);
  now.people_dressed = 2;   // people without their clothes are
  Goes(&arrival, 40, now);
  CHECK(arrival.shown() == 1.0f);
}

// The camera has come to the scene and is sent somewhere else.
void TheCameraGoesElsewhere() {
  CameraArrives camera;
  CHECK(!camera.Leaves(8000));   // it has not come yet
  CHECK(!camera.Leaves(7990));
  CHECK(!camera.Leaves(0.02f));
  CHECK(!camera.Leaves(0.4f));   // held in a hand
  CHECK(camera.Leaves(60));
  camera = CameraArrives();
  CHECK(!camera.Leaves(60));
}

void OneOfAKind() {
  SceneArrival arrival;
  arrival.Begin(8000);
  ArrivalNow now;
  now.people = now.vehicles = 1;
  CHECK(ArrivalText(arrival, now) == "Loading the map, 0 of 1 person here, 0 of 1 vehicle here");
}

void AnExportSaysWhatItWaitsFor() {
  ArrivalNow now;
  now.people = 7;
  now.vehicles = 13;
  CHECK(ExportWaitText(true, now) == "Loading the map, 0 of 7 people here, 0 of 13 vehicles here...");
  now.people_here = now.people_dressed = 7;
  now.vehicles_here = 6;
  CHECK(ExportWaitText(true, now) == "Loading the map, 6 of 13 vehicles here...");
  CHECK(ExportWaitText(false, now) == "6 of 13 vehicles here...");
  now.vehicles_here = 13;
  CHECK(StillToCome(true, now).empty() && ExportWaitText(false, now) == "Waiting for the view to settle...");
}

// Fails if a car that is refused while the video waits for it is missing from the video without a word, or is told twice.
void AVideoSaysWhatItIsMadeWithout() {
  CHECK(MadeWithoutText("").empty());
  CHECK(MadeWithoutText("1 vehicle") == "The game did not make 1 vehicle of this film: the video is made without them.");
  CHECK(MadeWithoutText("1 vehicle", "1 vehicle").empty() && MadeWithoutText("", "1 vehicle").empty());
  CHECK(MadeWithoutText("2 vehicles", "1 vehicle") == "The game did not make 2 vehicles of this film: the video is made without them.");
}

// The inside the camera is in comes long after the street around it, whose loading it does not say then.
void ARoomThatIsLateIsSaid() {
  ArrivalNow now = Whole();
  now.room = true;
  CHECK(ExportWaitText(false, now) == "The room is still loading..." && ExportWaitText(true, now) == "The room is still loading...");
  now.vehicles_here = 1;
  CHECK(ExportWaitText(true, now) == "The room is still loading, 1 of 2 vehicles here...");
}

void StatusSyncShowsLightingSeparatelyFromAssets() {
  ArrivalNow now = Whole();
  now.more = true;
  now.lighting_percent = 100;
  const StatusSync finishing = StatusSyncOf(now);
  CHECK(!finishing.ready && finishing.text.find("Shaders/lighting") == std::string::npos);
  CHECK(finishing.text.find("Finishing assets") != std::string::npos);
  CHECK(finishing.text.find("Overall ") == 0);
  now.lighting_percent = 65;
  const StatusSync lighting = StatusSyncOf(now);
  CHECK(!lighting.ready && lighting.text.find("Shaders/lighting 65%") != std::string::npos);
  // Large cast must not mask an unloaded map into 99%.
  ArrivalNow big = Whole();
  big.people = big.people_here = big.people_dressed = 103;
  big.vehicles = big.vehicles_here = 18;
  big.calm = 0.0;
  big.map_percent = 20;
  const StatusSync unloaded_map = StatusSyncOf(big);
  CHECK(!unloaded_map.ready && unloaded_map.percent < 85 && unloaded_map.text.find("Map 20%") != std::string::npos);
  now.more = false;
  now.lighting_percent = 100;
  const StatusSync done = StatusSyncOf(now);
  CHECK(done.ready && done.percent == 100 && done.text.find("Overall 100% (Ready)") != std::string::npos);
  now.workspace = true;
  const StatusSync ws_done = StatusSyncOf(now);
  CHECK(ws_done.ready && ws_done.percent == 100 && ws_done.text.find("Workspace 100% (Ready)") != std::string::npos);
  now.outside_workspace = true;
  const StatusSync ws_out = StatusSyncOf(now);
  CHECK(ws_out.ready && ws_out.text.find("Free play (outside workspace)") != std::string::npos);
  now.more = true;
  const StatusSync ws_out_loading = StatusSyncOf(now);
  CHECK(!ws_out_loading.ready && ws_out_loading.text.find("Free play (outside workspace)") != std::string::npos);
}

}  // namespace

int main() {
  ASceneNearbyIsShownAtOnce();
  AFarOneIsCoveredFromItsFirstFrame();
  OldCalmDoesNotCount();
  ItWaitsForAllOfIt();
  ItEnds();
  AnotherOneBeginsAnew();
  TheLastBitIsNotWaitedForLong();
  TheCameraGoesElsewhere();
  OneOfAKind();
  AnExportSaysWhatItWaitsFor();
  AVideoSaysWhatItIsMadeWithout();
  ARoomThatIsLateIsSaid();
  StatusSyncShowsLightingSeparatelyFromAssets();
  return test::Finish("scene_arrival_tests");
}
