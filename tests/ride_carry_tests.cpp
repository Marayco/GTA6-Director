// A recorded drive's bar is moved on the timeline or taken out (core/ride_carry.h): its explosions go along, as they were when the
// bar was taken hold of.

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/drive_plan.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/ride_carry.h"
#include "core/vehicle_cue.h"
#include "core/world_doors.h"
#include "core/world_things.h"

using namespace gta6d;

namespace {

constexpr int kFps = 60;
constexpr char kStep[] = "drag-drive";

std::vector<BodyKey> TakeOfSeconds(double seconds, float x = 0) {
  std::vector<BodyKey> take;
  for (int i = 0; i <= 10; ++i) {
    BodyKey key;
    key.seconds = static_cast<float>(seconds * i / 10);
    key.place = {x + static_cast<float>(i), 0, 0};
    take.push_back(key);
  }
  return take;
}
std::vector<int> Frames(const std::vector<VehicleCue>& cues) {
  std::vector<int> frames;
  for (const VehicleCue& cue : cues) frames.push_back(cue.frame);
  return frames;
}

// A film of 1200 frames in which a car drives from 300 to 600 and blows up at 590 as it did in the recording, and at 900 by hand.
struct Stage {
  Document doc{GameFilm()};
  int car = 0;
  Stage() {
    doc.EditShot("Length")->length = 1200;
    car = doc.AddItem(ItemKind::Vehicle, "Banshee");
    Item* vehicle = doc.EditItem(car, "Car");
    vehicle->marked = true;
    vehicle->drives.resize(1);
    vehicle->drives[0].start = 300;
    vehicle->drives[0].name = "Recording 1";
    vehicle->drives[0].take = TakeOfSeconds(5);
    vehicle->drives[0].blown = 290.0f / kFps;
    vehicle->cues = {VehicleCue{590}, VehicleCue{900}};
    doc.EndGesture();
  }
  const Item& Now(int id) const {
    return *std::find_if(doc.shot().items.begin(), doc.shot().items.end(), [&](const Item& item) { return item.id == id; });
  }
  Item* Edit(int id) { return doc.EditItem(id, "Set"); }
  std::string Text() const { return FilmToText(doc.film()); }
  // As the editor stores a vehicle's drives (DirectorUi::StoreDrives).
  void Store(std::vector<Drive> drives) {
    CarryRideCues(&doc, car, drives, "Move drive", kStep);
    CarryRideDoors(&doc, car, Now(car).drives, drives, "Move drive", kStep);
    CarryRideThings(&doc, car, Now(car).drives, drives, "Move drive", kStep);
    doc.EditItem(car, "Move drive", kStep)->drives = std::move(drives);
  }
  void DragTo(int start) {
    std::vector<Drive> drives = Now(car).drives;
    drives[0].start = start;
    Store(std::move(drives));
  }
  // There and back in single frames, by way of the film's start.
  void DragAboutTo(int start) {
    int at = Now(car).drives[0].start;
    while (at > 0) DragTo(--at);
    while (at < start) DragTo(++at);
  }
};

// The explosion of the recording goes with the drive's bar and one set outside it stays, wherever the bar was in the meantime, and
// one undo brings it all back. Fails if it stays where it was, or is worked out from one step of the drag to the next.
void TheExplosionGoesWithItsDrive() {
  Stage stage;
  const std::string before = stage.Text();
  for (const int start : {301, 360, 480}) stage.DragTo(start);
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{770, 900}));
  stage.DragTo(609);   // onto the other's frame: one of them is there
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{899, 900}));
  stage.DragTo(610);
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{900}));
  stage.DragTo(480);
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{770, 900}));
  stage.DragAboutTo(300);
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{590, 900}) && stage.Text() == before);
  stage.DragTo(480);
  stage.doc.EndGesture();
  CHECK(FirstExplodeFrame(stage.Now(stage.car).cues) == 770 && stage.doc.Undo() && stage.Text() == before);
  // One of the person's own in the drive goes along too: it is at that place of its way.
  stage.Edit(stage.car)->cues = {VehicleCue{450}, VehicleCue{590}, VehicleCue{900}};
  stage.DragTo(320);
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{470, 610, 900}));
}

// With the drive its own explosion is gone, and not one of the person's. Fails if the car, which stands there now, still blows up.
void ADriveTakenOutTakesItsExplosion() {
  Stage stage;
  stage.Store({});
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{900}));
  stage.doc.EndGesture();
  CHECK(stage.doc.Undo());
  stage.Edit(stage.car)->cues = {VehicleCue{450}, VehicleCue{590}};
  stage.Store({});
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{450}));
  // Of a drive that did not blow up in the recording they are all the person's.
  Stage own;
  own.Edit(own.car)->drives[0].blown = -1;
  own.Store({});
  CHECK((Frames(own.Now(own.car).cues) == std::vector<int>{590, 900}));
}

// Drives drawn beside it are pushed along or moved: nothing of the recorded one's goes. One without a recording has nothing to carry.
void ADrawnDriveMovesNothing() {
  Stage stage;
  Drive drawn;
  drawn.start = 700;
  drawn.points = {{20, 0, 0}, {30, 0, 0}};
  std::vector<Drive> drives = stage.Now(stage.car).drives;
  drives.push_back(drawn);
  const std::vector<VehicleCue> cues = stage.Now(stage.car).cues;
  stage.Store(drives);
  CHECK(stage.Now(stage.car).cues == cues);
  drives[1].start = 880;
  stage.Store(drives);
  CHECK(stage.Now(stage.car).cues == cues);
  stage.Edit(stage.car)->drives = {drawn};
  drawn.start = 100;
  stage.Store({drawn});
  CHECK(stage.Now(stage.car).cues == cues);
}

}  // namespace

int main() {
  TheExplosionGoesWithItsDrive();
  ADriveTakenOutTakesItsExplosion();
  ADrawnDriveMovesNothing();
  return test::Finish("ride_carry_tests");
}
