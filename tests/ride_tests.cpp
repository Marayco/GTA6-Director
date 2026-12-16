#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recording.h"
#include "core/ride.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

const Item* Find(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

struct Stage {
  int car = 0;
  int van = 0;
  int ann = 0;
  int bob = 0;
};

Stage Set(Document* doc) {
  Stage stage;
  stage.car = doc->AddItem(ItemKind::Vehicle, "Banshee");
  stage.van = doc->AddItem(ItemKind::Vehicle, "Speedo");
  stage.ann = doc->AddItem(ItemKind::Actor, "Ann");
  stage.bob = doc->AddItem(ItemKind::Actor, "Bob");
  return stage;
}

BodySample At(double seconds, float x, float y, float z, float heading = 0) {
  BodySample sample;
  sample.seconds = seconds;
  sample.place = {x, y, z};
  sample.heading = heading;
  return sample;
}

void TestAnActorIsSeatedInAVehicleOfTheFilm() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  const Item* ann = Find(doc, stage.ann);
  CHECK(ann && !RidesAt(doc.shot(), *ann, 0));
  CHECK(RideLabel(doc.shot(), *ann) == "On foot");
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0));
  ann = Find(doc, stage.ann);
  Riding riding;
  CHECK(ann && RidesAt(doc.shot(), *ann, 0, &riding) && riding.vehicle == stage.car && riding.seat == 0);
  CHECK(RideLabel(doc.shot(), *ann) == "Banshee, driver's seat");
  CHECK(RiderOn(doc.shot(), stage.car, 0) == stage.ann && RiderOn(doc.shot(), stage.car, 0, stage.ann) == 0);
  CHECK(RiderOn(doc.shot(), stage.car, 1) == 0);
  // The same seat again is no step; no seat of what is no vehicle, and none past the last.
  CHECK(!SeatActor(&doc, stage.ann, stage.car, 0));
  CHECK(!SeatActor(&doc, stage.ann, stage.bob, 0));
  CHECK(!SeatActor(&doc, stage.ann, stage.car, kMostSeats));
  CHECK(!SeatActor(&doc, stage.car, stage.van, 0));
  // One undo takes him out, and on foot is a step of its own.
  doc.Undo();
  CHECK(!RidesAt(doc.shot(), *Find(doc, stage.ann), 0));
  doc.Redo();
  CHECK(RidesAt(doc.shot(), *Find(doc, stage.ann), 0));
  CHECK(SeatActor(&doc, stage.ann, 0, 0));
  CHECK(!RidesAt(doc.shot(), *Find(doc, stage.ann), 0) && !SeatActor(&doc, stage.ann, 0, 0));
}

// A seat has one actor: who takes it puts the other on foot, in the same step.
void TestASeatHasOneActor() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0));
  CHECK(SeatActor(&doc, stage.bob, stage.car, 1));
  CHECK(RiderOn(doc.shot(), stage.car, 0) == stage.ann && RiderOn(doc.shot(), stage.car, 1) == stage.bob);
  CHECK(SeatActor(&doc, stage.bob, stage.car, 0));
  CHECK(RiderOn(doc.shot(), stage.car, 0) == stage.bob && Find(doc, stage.ann)->rides == 0);
  doc.Undo();
  CHECK(RiderOn(doc.shot(), stage.car, 0) == stage.ann && RiderOn(doc.shot(), stage.car, 1) == stage.bob);
}

// From a frame on: before it he is where his mark has him. The frame stays when he changes seats.
void TestHeRidesFromAFrame() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  CHECK(!SetRideStart(&doc, stage.ann, 90));
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0));
  CHECK(SetRideStart(&doc, stage.ann, 90) && !SetRideStart(&doc, stage.ann, 90));
  const Item* ann = Find(doc, stage.ann);
  CHECK(!RidesAt(doc.shot(), *ann, 89) && RidesAt(doc.shot(), *ann, 90) && RidesAt(doc.shot(), *ann, 500));
  CHECK(SeatActor(&doc, stage.ann, stage.van, 2));
  ann = Find(doc, stage.ann);
  CHECK(ann->rides == stage.van && ann->seat == 2 && ann->rides_from == 90);
  CHECK(RideLabel(doc.shot(), *ann) == "Speedo, back seat, left");
  // Past the film's end it is the last frame; out and in again he rides from the start.
  CHECK(SetRideStart(&doc, stage.ann, 1000000) && Find(doc, stage.ann)->rides_from == doc.shot().length - 1);
  CHECK(SeatActor(&doc, stage.ann, 0, 0) && SeatActor(&doc, stage.ann, stage.car, 1));
  CHECK(Find(doc, stage.ann)->rides_from == 0);
}

// A vehicle taken out of the film: its riders are on foot, and ride again when it comes back.
void TestARemovedVehicleLeavesItsRidersOnFoot() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0));
  doc.Select(stage.car);
  CHECK(doc.RemoveSelected());
  const Item* ann = Find(doc, stage.ann);
  CHECK(ann && !RidesAt(doc.shot(), *ann, 0) && VehicleRidden(doc.shot(), *ann) == nullptr);
  CHECK(RideLabel(doc.shot(), *ann) == "On foot");
  doc.Undo();
  CHECK(RidesAt(doc.shot(), *Find(doc, stage.ann), 0));
}

void TestSeatsHaveNames() {
  CHECK(SeatName(0) == "Driver's seat" && SeatName(1) == "Passenger seat");
  CHECK(SeatName(2) == "Back seat, left" && SeatName(3) == "Back seat, right");
  CHECK(SeatName(4) == "Seat 5" && SeatName(7) == "Seat 8");
}

void TestASavedFilmKeepsTheSeats() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  CHECK(SeatActor(&doc, stage.ann, stage.car, 1) && SetRideStart(&doc, stage.ann, 120));
  CHECK(SeatActor(&doc, stage.bob, stage.car, 0));
  const std::string text = FilmToText(doc.film());
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error));
  int seen = 0;
  for (const Item& item : read.shots[0].items) {
    if (item.id == stage.ann) {
      ++seen;
      CHECK(item.rides == stage.car && item.seat == 1 && item.rides_from == 120);
    }
    if (item.id == stage.bob) {
      ++seen;
      CHECK(item.rides == stage.car && item.seat == 0 && item.rides_from == 0);
    }
    if (item.kind == ItemKind::Vehicle) CHECK(item.rides == 0);
  }
  CHECK(seen == 2);
  // A film with a ride in what is no vehicle of the shot, or two actors on one seat, is read with those on foot.
  Film bad = doc.film();
  for (Item& item : bad.shots[0].items) {
    if (item.id == stage.ann) item.rides = stage.bob;
  }
  Film mended;
  CHECK(FilmFromText(FilmToText(bad), &mended, &error));
  for (const Item& item : mended.shots[0].items) {
    if (item.id == stage.ann) CHECK(item.rides == 0 && item.rides_from == 0);
  }
  bad = doc.film();
  for (Item& item : bad.shots[0].items) {
    if (item.id == stage.ann) item.seat = 0;
  }
  CHECK(FilmFromText(FilmToText(bad), &mended, &error));
  int riders = 0;
  for (const Item& item : mended.shots[0].items) riders += item.kind == ItemKind::Actor && item.rides == stage.car ? 1 : 0;
  CHECK(riders == 1);
}

// Out of the vehicle at a frame: from it on he is on foot. Never out before he is in; a later start, or
// on foot and in again, has him ride to the end.
void TestHeGetsOutAtAFrame() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  CHECK(!SetRideEnd(&doc, stage.ann, 150));
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0) && SetRideStart(&doc, stage.ann, 30));
  CHECK(!SetRideEnd(&doc, stage.ann, 30) && !SetRideEnd(&doc, stage.ann, 10));
  CHECK(SetRideEnd(&doc, stage.ann, 150) && !SetRideEnd(&doc, stage.ann, 150));
  const Item* ann = Find(doc, stage.ann);
  CHECK(ann->rides_until == 150 && doc.UndoLabel() == "Out of the vehicle here");
  CHECK(!RidesAt(doc.shot(), *ann, 29) && RidesAt(doc.shot(), *ann, 30) && RidesAt(doc.shot(), *ann, 149));
  CHECK(!RidesAt(doc.shot(), *ann, 150) && !RidesAt(doc.shot(), *ann, 599));
  // Changing seats keeps it; past the film's end it is the last frame; below 0 he rides to the end.
  CHECK(SeatActor(&doc, stage.ann, stage.van, 1) && Find(doc, stage.ann)->rides_until == 150);
  CHECK(SetRideEnd(&doc, stage.ann, 100000) && Find(doc, stage.ann)->rides_until == doc.shot().length - 1);
  CHECK(SetRideEnd(&doc, stage.ann, -5) && Find(doc, stage.ann)->rides_until == -1 && !SetRideEnd(&doc, stage.ann, -1));
  CHECK(RidesAt(doc.shot(), *Find(doc, stage.ann), 599));
  doc.Undo();
  CHECK(Find(doc, stage.ann)->rides_until == doc.shot().length - 1);
  // In from after he got out: he rides to the end.
  CHECK(SetRideEnd(&doc, stage.ann, 200) && SetRideStart(&doc, stage.ann, 250) && Find(doc, stage.ann)->rides_until == -1);
  CHECK(SetRideEnd(&doc, stage.ann, 300) && SetRideStart(&doc, stage.ann, 100) && Find(doc, stage.ann)->rides_until == 300);
  // On foot and in again: no end. Who takes his seat leaves it with none either.
  CHECK(SeatActor(&doc, stage.ann, 0, 0) && Find(doc, stage.ann)->rides_until == -1);
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0) && SetRideEnd(&doc, stage.ann, 300));
  CHECK(SeatActor(&doc, stage.bob, stage.car, 0) && Find(doc, stage.ann)->rides == 0 && Find(doc, stage.ann)->rides_until == -1);
}

void TestASavedFilmKeepsWhenHeGetsOut() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  CHECK(SeatActor(&doc, stage.ann, stage.car, 1) && SetRideStart(&doc, stage.ann, 60) && SetRideEnd(&doc, stage.ann, 240));
  CHECK(SeatActor(&doc, stage.bob, stage.car, 0));
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &error));
  for (const Item& item : read.shots[0].items) {
    if (item.id == stage.ann) CHECK(item.rides_from == 60 && item.rides_until == 240);
    if (item.id == stage.bob) CHECK(item.rides_until == -1);
  }
  // An end at or before the start is read as none.
  Film bad = doc.film();
  for (Item& item : bad.shots[0].items) {
    if (item.id == stage.ann) item.rides_until = 60;
  }
  CHECK(FilmFromText(FilmToText(bad), &read, &error));
  for (const Item& item : read.shots[0].items) {
    if (item.id == stage.ann) CHECK(item.rides_until == -1);
  }
}

bool Near(const WalkPoint& a, float x, float y, float z, float within = 0.01f) {
  return std::fabs(a[0] - x) < within && std::fabs(a[1] - y) < within && std::fabs(a[2] - z) < within;
}

// Beside the door of his seat: the driver's on the left, the passenger's on the right, the back seats
// behind them; facing out of the door.
void TestHeGetsOutBesideHisDoor() {
  const float floor[3] = {10, 2, 20};
  VehicleSize size;
  size.length = 4.0f;
  size.width = 2.0f;
  // Heading 0: the vehicle looks along -z, its right is +x; the front doors 0.8 m behind its middle.
  const float side = 1.0f + kOutBeside;
  const float front = 20 + kFrontDoorBack * 4.0f;
  const float back = front + kRowBack * 4.0f;
  CHECK(Near(OutBeside(floor, 0, size, 0).position, 10 - side, 2, front));
  CHECK(Near(OutBeside(floor, 0, size, 1).position, 10 + side, 2, front));
  CHECK(Near(OutBeside(floor, 0, size, 2).position, 10 - side, 2, back));
  CHECK(Near(OutBeside(floor, 0, size, 3).position, 10 + side, 2, back));
  // Out of the left door he faces left (a quarter turn up from the vehicle's heading), out of the right, right.
  CHECK(std::fabs(OutBeside(floor, 0, size, 0).heading - 1.5707963f) < 1e-6f);
  CHECK(std::fabs(OutBeside(floor, 0, size, 3).heading + 1.5707963f) < 1e-6f);
  // Turned a quarter (looking along -x): the driver's door is toward +z, behind the middle toward +x.
  const OnPath turned = OutBeside(floor, 1.5707963f, size, 0);
  CHECK(Near(turned.position, 10 + kFrontDoorBack * 4.0f, 2, 20 + side) && std::fabs(turned.heading - 3.1415927f) < 1e-5f);
  // The Banshee measured in the game, 2026-12-16: its middle at (-1694.17, 2205.78) facing 57.25 degrees,
  // the driver out at (-1694.24, 2207.49). Its size as data/vehicles.txt has it.
  const float banshee[3] = {-1694.17f, 3.9f, 2205.78f};
  VehicleSize sports;
  sports.length = 4.91f;
  sports.width = 2.19f;
  CHECK(Near(OutBeside(banshee, 57.25f * 3.1415927f / 180.0f, sports, 0).position, -1694.24f, 3.9f, 2207.49f, 0.1f));
}

// After the ride his walks go on from the door; before it, and while he rides, he is where the walk to
// the vehicle left him; a take after it plays where it was recorded.
void TestHisWalksGoOnFromTheDoor() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Stage stage = Set(&doc);
  if (Item* car = doc.EditItem(stage.car, "Place")) {
    car->position[0] = 6;
    car->position[1] = 0;
    car->position[2] = 0;
    car->heading = 0;
  }
  if (Item* ann = doc.EditItem(stage.ann, "Place")) {
    ann->marked = true;
    ann->position[0] = ann->position[1] = ann->position[2] = 0;
    ann->heading = 0;
    Walk to;
    to.start = 0;
    to.points = {{3, 0, 0}};
    Walk on;
    on.start = 400;
    on.points = {{5, 0, 30}};
    ann->walks = {to, on};
  }
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0) && SetRideStart(&doc, stage.ann, 200) && SetRideEnd(&doc, stage.ann, 300));
  const Item* ann = Find(doc, stage.ann);
  const WalkRestart restart = RideRestart(doc.shot(), *ann, nullptr);
  const OnPath door = OutBeside(Find(doc, stage.car)->position, 0, VehicleSizeOf(Find(doc, stage.car)->kit), 0);
  CHECK(restart.frame == 300 && restart.placed && Near(restart.place, door.position[0], door.position[1], door.position[2]));
  const std::vector<WalkBlock> blocks = WalkBlocksOf(*ann, fps, MeasuredGaits(), &restart);
  CHECK(blocks.size() == 2 && Near(blocks[1].from, door.position[0], 0, door.position[2]));
  // Before he got out he is where the first walk left him, not at the door.
  CHECK(WalksEnd({blocks[0]}) < 250);
  CHECK(Near(StandOf(*ann, 250, fps, MeasuredGaits(), &restart).position, 3, 0, 0));
  CHECK(Near(StandOf(*ann, 350, fps, MeasuredGaits(), &restart).position, door.position[0], 0, door.position[2]));
  // Without the place (the item alone), a drawn walk sets off from its own first point.
  CHECK(Near(WalkBlocksOf(*ann, fps, MeasuredGaits())[1].from, 5, 0, 30));
  // He rides to the end: no restart.
  CHECK(SetRideEnd(&doc, stage.ann, -1) && RideRestart(doc.shot(), *Find(doc, stage.ann), nullptr).frame == -1);
  CHECK(Near(WalkBlocksOf(*Find(doc, stage.ann), fps, MeasuredGaits())[1].from, 3, 0, 0));

  // A take after the ride sets off where it was recorded, also without the place, and he stands there till it.
  CHECK(SetRideEnd(&doc, stage.ann, 300));
  if (Item* edit = doc.EditItem(stage.ann, "Take")) {
    Walk take;
    take.start = 400;
    for (int i = 0; i <= 30; ++i) {
      BodyKey key;
      key.seconds = i / 10.0f;
      key.place = {40 + i * 0.1f, 0, 40};
      key.heading = -1.5707963f;
      take.take.push_back(key);
    }
    edit->walks[1] = take;
  }
  ann = Find(doc, stage.ann);
  CHECK(Near(WalkBlocksOf(*ann, fps, MeasuredGaits())[1].from, 40, 0, 40));
  const WalkRestart again = RideRestart(doc.shot(), *ann, nullptr);
  CHECK(Near(StandOf(*ann, 350, fps, MeasuredGaits(), &again).position, 40, 0, 40));
  CHECK(Near(StandOf(*ann, 350, fps, MeasuredGaits()).position, 40, 0, 40));
  CHECK(Near(StandOf(*ann, 400 + 3 * fps + 5, fps, MeasuredGaits(), &again).position, 43, 0, 40));
  CHECK(Near(StandOf(*ann, 250, fps, MeasuredGaits(), &again).position, 3, 0, 0));
}

// A recorded drive has an actor at its wheel,
// and what the person walked before they got in is that actor's walk.
Recording OnFootThenDriving() {
  Recording recording;
  recording.seconds = 12.0;
  recording.outfit = 7;
  // Four seconds on foot along +x at 1.5 m/s, then eight in the car: a second standing, then along -z.
  for (int i = 0; i < 4 * 30; ++i) {
    const double t = i / 30.0;
    recording.body.push_back(At(50.0 + t, 90 + static_cast<float>(t) * 1.5f, 5, 201, 1.0f));
  }
  recording.car_from = 4.0;
  for (int i = 0; i <= 8 * 30; ++i) {
    const double t = i / 30.0;
    const float gone = t < 1 ? 0.0f : static_cast<float>((t - 1) * 10);
    recording.car.push_back(At(54.0 + t, 100, 5, 200 - gone, 0));
  }
  return recording;
}

void TestARecordedDriveHasItsDriver() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  RecordedDriver driver;
  driver.kit = "player_story000_00";
  driver.name = "You";
  driver.detail = "Lucia";
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", OnFootThenDriving(), MeasuredGaits(), &driver);
  CHECK(made.item > 0 && made.driver > 0 && made.driver != made.item);
  CHECK(made.start == 4 * fps && doc.shot().length == 12 * fps);
  const Item* you = Find(doc, made.driver);
  const Item* car = Find(doc, made.item);
  CHECK(you && you->kind == ItemKind::Actor && you->kit == "player_story000_00" && you->name == "You" && you->outfit == 7);
  CHECK(you && you->rides == made.item && you->seat == 0 && you->rides_from == 4 * fps);
  // He stands where the person began, and walks what they walked: one take, with the recording's name.
  CHECK(you && you->marked && you->position[0] == 90 && you->position[2] == 201);
  CHECK(you && you->walks.size() == 1 && IsTake(you->walks[0]) && you->walks[0].start == 0 && you->walks[0].name == made.name);
  CHECK(you && !you->walks.empty() && TakeSeconds(you->walks[0].take) > 3.8 && TakeSeconds(you->walks[0].take) < 4.0);
  CHECK(car && car->drives.size() == 1 && car->drives[0].name == made.name);
  CHECK(you && !RidesAt(doc.shot(), *you, 4 * fps - 1) && RidesAt(doc.shot(), *you, 4 * fps));
  // No keys and no camera of it, and all of it is one step.
  CHECK(you && you->keys.empty() && you->clips.empty());
  CHECK(doc.UndoLabel() == "Record");
  doc.Undo();
  CHECK(Find(doc, made.item) == nullptr && Find(doc, made.driver) == nullptr);
  doc.Redo();

  // Recorded again in the same car from its seat: the same actor, at the wheel from the start, no walk.
  Recording seated;
  seated.seconds = 6.0;
  for (int i = 0; i <= 6 * 30; ++i) seated.car.push_back(At(80.0 + i / 30.0, 100, 5, 200 - static_cast<float>(i) * 0.2f, 0));
  driver.item = made.driver;
  const Recorded again = AddRecordedDrive(&doc, made.item, "", "", "", seated, MeasuredGaits(), &driver);
  you = Find(doc, again.driver);
  CHECK(again.item == made.item && again.driver == made.driver);
  CHECK(you && you->walks.empty() && you->rides == made.item && you->rides_from == 0 && you->outfit == 0);
  CHECK(you && you->position[0] == 100 && you->position[2] == 200);
}

// They got out before the recording ended: the actor gets out at that frame, and walks on as they did.
void TestARecordedDriverGetsOut() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = OnFootThenDriving();
  recording.seconds = 15.0;
  // Out at the car's last place (100, 5, 192) on its left, then three seconds along -x.
  for (int i = 1; i <= 90; ++i) {
    const double t = i / 30.0;
    recording.body.push_back(At(62.0 + t, 98 - static_cast<float>(t) * 1.5f, 5, 192, 1.57f));
  }
  RecordedDriver driver;
  driver.kit = "player_story000_00";
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits(), &driver);
  const Item* you = Find(doc, made.driver);
  CHECK(you && you->rides_from == 4 * fps && you->rides_until >= 12 * fps && you->rides_until <= 12 * fps + 3);
  CHECK(you && you->walks.size() == 2 && IsTake(you->walks[1]) && you->walks[1].start == you->rides_until && you->walks[1].name == made.name);
  CHECK(you && RidesAt(doc.shot(), *you, you->rides_until - 1) && !RidesAt(doc.shot(), *you, you->rides_until));
  CHECK(you && Near(StandOf(*you, you->rides_until, fps, MeasuredGaits()).position, 98, 5, 192, 0.1f));
  CHECK(you && Near(StandOf(*you, 15 * fps - 1, fps, MeasuredGaits()).position, 93.5f, 5, 192, 0.2f));
  CHECK(doc.shot().length >= 15 * fps);

  // Out and only standing there: out at that frame, no walk after.
  Document still(GameFilm());
  Recording stood = OnFootThenDriving();
  stood.seconds = 14.0;
  for (int i = 1; i <= 60; ++i) stood.body.push_back(At(62.0 + i / 30.0, 98, 5, 192, 1.57f));
  const Recorded out = AddRecordedDrive(&still, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", stood, MeasuredGaits(), &driver);
  you = Find(still, out.driver);
  CHECK(you && you->rides_until >= 12 * fps && you->walks.size() == 1);
  // In to the end: none.
  Document in(GameFilm());
  const Recorded kept = AddRecordedDrive(&in, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", OnFootThenDriving(), MeasuredGaits(), &driver);
  CHECK(Find(in, kept.driver) && Find(in, kept.driver)->rides_until == -1);
}

// Standing beside the car and getting in is no walk: he stands there and gets in when the drive begins.
void TestStandingBeforeGettingInIsNoWalk() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = OnFootThenDriving();
  for (BodySample& sample : recording.body) sample.place = {98.5f, 5, 201};
  RecordedDriver driver;
  driver.kit = "player_story000_00";
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits(), &driver);
  const Item* you = Find(doc, made.driver);
  CHECK(you && you->walks.empty() && you->position[0] == 98.5f && you->rides_from == 4 * fps && you->name == "You");
}

// Who sat at the wheel of the film's vehicle before the recording is on foot: the seat is the recording's.
void TestTheRecordingTakesTheWheel() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0) && SeatActor(&doc, stage.bob, stage.car, 1));
  RecordedDriver driver;
  driver.kit = "player_story000_00";
  const Recorded made = AddRecordedDrive(&doc, stage.car, "", "", "", OnFootThenDriving(), MeasuredGaits(), &driver);
  CHECK(made.item == stage.car && made.driver > 0);
  CHECK(Find(doc, stage.ann)->rides == 0 && Find(doc, stage.bob)->rides == stage.car);
  CHECK(RiderOn(doc.shot(), stage.car, 0) == made.driver);
  // A recording on foot afterwards: the same actor walks, and sits in nothing.
  Recording walk;
  walk.seconds = 5.0;
  for (int i = 0; i <= 150; ++i) walk.body.push_back(At(9.0 + i / 30.0, 10 + static_cast<float>(i) * 0.05f, 2, 20, 1.0f));
  const Recorded walked = AddRecordedWalk(&doc, made.driver, "player_story000_00", "", "", walk, MeasuredGaits());
  CHECK(walked.item == made.driver && Find(doc, made.driver)->rides == 0 && Find(doc, made.driver)->walks.size() == 1);
}

// Without a driver asked for, a recorded drive is the vehicle alone, as before.
void TestADriveWithoutADriver() {
  Document doc(GameFilm());
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", OnFootThenDriving(), MeasuredGaits());
  CHECK(made.item > 0 && made.driver == 0);
  int actors = 0;
  for (const Item& item : doc.shot().items) actors += item.kind == ItemKind::Actor ? 1 : 0;
  CHECK(actors == 0);
}

// Measured in the game, 2026-12-16: how high a ped sat on each of the places the game counts on a Banshee
// (6) and on an Asterope (7). The cabin's seats are those as high as the driver's.
void TestTheCabinsSeatsAreThoseAsHighAsTheDrivers() {
  CHECK(CabinSeats({4.4190f, 4.4770f, 5.1405f, 4.8291f, 5.3232f, 5.3311f}) == 2);
  CHECK(CabinSeats({4.4976f, 4.4946f, 4.5323f, 4.4963f, 5.3397f, 5.3097f, 4.8476f}) == 4);
  CHECK(CabinSeats({}) == 0 && CabinSeats({1.0f}) == 1);
  // A place whose height could not be read ends the cabin, and no vehicle has more seats than the most.
  CHECK(CabinSeats({1.0f, std::nanf(""), 1.0f}) == 1);
  CHECK(CabinSeats(std::vector<float>(20, 2.0f)) == kMostSeats);
}

}  // namespace

int main() {
  TestTheCabinsSeatsAreThoseAsHighAsTheDrivers();
  TestAnActorIsSeatedInAVehicleOfTheFilm();
  TestASeatHasOneActor();
  TestHeRidesFromAFrame();
  TestHeGetsOutAtAFrame();
  TestASavedFilmKeepsWhenHeGetsOut();
  TestHeGetsOutBesideHisDoor();
  TestHisWalksGoOnFromTheDoor();
  TestARemovedVehicleLeavesItsRidersOnFoot();
  TestSeatsHaveNames();
  TestASavedFilmKeepsTheSeats();
  TestARecordedDriveHasItsDriver();
  TestARecordedDriverGetsOut();
  TestStandingBeforeGettingInIsNoWalk();
  TestTheRecordingTakesTheWheel();
  TestADriveWithoutADriver();
  return test::Finish("ride_tests");
}
