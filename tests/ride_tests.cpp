#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/actor_copy.h"
#include "core/car_perch.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recording.h"
#include "core/recorded_scene.h"
#include "core/ride.h"
#include "core/timecode.h"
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

// Has the actor ride so, whoever else is on those seats.
void Sit(Document* doc, int actor, const std::vector<Ride>& rides) {
  Item* edit = doc->EditItem(actor, "Rides");
  if (!edit) return;
  edit->rides = 0;
  edit->later_rides = rides;
  SettleRides(edit);
}
// Whether the film that is saved and opened again is the same.
bool SameOnceOpened(const Document& doc) {
  Film read;
  std::string error;
  const std::string text = FilmToText(doc.film());
  return FilmFromText(text, &read, &error) && FilmToText(read) == text;
}

void TestAnActorIsSeatedInAVehicleOfTheFilm() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  const Item* ann = Find(doc, stage.ann);
  CHECK(ann && !RidesAt(doc.shot(), *ann, 0));
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0));
  ann = Find(doc, stage.ann);
  Riding riding;
  CHECK(ann && RidesAt(doc.shot(), *ann, 0, &riding) && riding.vehicle == stage.car && riding.seat == 0);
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

// Two who had a seat one after the other: who takes it for the whole film puts both on foot, in the one step. Who takes it
// for the time between them leaves both on it.
void TestWhoTakesASeatTakesItFromAll() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  const int cem = doc.AddItem(ItemKind::Actor, "Cem");
  Sit(&doc, stage.ann, {Ride{stage.car, 0, 0, 100}});
  Sit(&doc, cem, {Ride{stage.car, 0, 300, -1}});
  CHECK(SeatActor(&doc, stage.bob, stage.car, 0));
  CHECK(Find(doc, stage.bob)->rides == stage.car && Find(doc, stage.ann)->rides == 0 && Find(doc, cem)->rides == 0);
  CHECK(SameOnceOpened(doc));
  doc.Undo();
  CHECK(Find(doc, stage.bob)->rides == 0 && Find(doc, stage.ann)->rides_until == 100 && Find(doc, cem)->rides_from == 300);
  // His own time, from another seat, is between the two.
  Sit(&doc, stage.bob, {Ride{stage.van, 1, 100, 300}});
  CHECK(SeatActor(&doc, stage.bob, stage.car, 0) && Find(doc, stage.bob)->rides == stage.car);
  CHECK(Find(doc, stage.ann)->rides_until == 100 && Find(doc, cem)->rides_from == 300);
  CHECK(SameOnceOpened(doc));
  // One more ride takes it the same way: only from who has it then.
  Sit(&doc, stage.bob, {Ride{stage.van, 1, 0, 200}});
  CHECK(RideAgain(&doc, stage.bob, stage.car, 0, 250, 400));
  CHECK(Find(doc, stage.ann)->rides_until == 100 && Find(doc, cem)->rides == 0 && RidesOf(*Find(doc, stage.bob)).size() == 2);
  CHECK(SameOnceOpened(doc));
}

// One after the other on a seat, and the time of one is changed: it is theirs, and what the other has left of it is before
// or after, in the same step.
void TestALongerRideTakesTheTimeOfTheOther() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  const auto as_before = [&] {
    return Find(doc, stage.ann)->rides == stage.car && Find(doc, stage.ann)->rides_until == 90 && Find(doc, stage.bob)->rides == stage.car &&
           Find(doc, stage.bob)->rides_from == 120 && Find(doc, stage.bob)->rides_until == -1;
  };
  Sit(&doc, stage.ann, {Ride{stage.car, 0, 0, 90}});
  Sit(&doc, stage.bob, {Ride{stage.car, 0, 120, -1}});
  CHECK(as_before());
  // In it earlier: she gets out then.
  CHECK(SetRideStart(&doc, stage.bob, 60));
  CHECK(Find(doc, stage.bob)->rides_from == 60 && Find(doc, stage.ann)->rides == stage.car && Find(doc, stage.ann)->rides_until == 60);
  CHECK(SameOnceOpened(doc) && doc.UndoLabel() == "In the vehicle from here");
  doc.Undo();
  CHECK(as_before());
  // Out of it later: he gets in then.
  CHECK(SetRideEnd(&doc, stage.ann, 150));
  CHECK(Find(doc, stage.ann)->rides_until == 150 && Find(doc, stage.bob)->rides == stage.car && Find(doc, stage.bob)->rides_from == 150);
  CHECK(SameOnceOpened(doc) && doc.UndoLabel() == "Out of the vehicle here");
  doc.Undo();
  CHECK(as_before());
  // Up to where the other begins, nobody gives way.
  CHECK(SetRideEnd(&doc, stage.ann, 120) && Find(doc, stage.bob)->rides_from == 120);
  doc.Undo();
  // In it from the film's start, or to its end: nothing of the other's is left.
  CHECK(SetRideStart(&doc, stage.bob, 0) && Find(doc, stage.ann)->rides == 0 && Find(doc, stage.bob)->rides_from == 0);
  CHECK(SameOnceOpened(doc));
  doc.Undo();
  CHECK(as_before());
  CHECK(SetRideEnd(&doc, stage.ann, -1) && Find(doc, stage.bob)->rides == 0 && Find(doc, stage.ann)->rides_until == -1);
  CHECK(SameOnceOpened(doc));
  doc.Undo();
  CHECK(as_before());
  // In from after she got out is in to the end: that takes his time too.
  CHECK(SetRideStart(&doc, stage.ann, 200) && Find(doc, stage.ann)->rides_until == -1);
  CHECK(Find(doc, stage.bob)->rides_from == 120 && Find(doc, stage.bob)->rides_until == 200);
  CHECK(SameOnceOpened(doc));
  doc.Undo();
  // The other's rides on other seats stay.
  Sit(&doc, stage.ann, {Ride{stage.car, 0, 0, 90}, Ride{stage.van, 0, 200, -1}});
  CHECK(SetRideStart(&doc, stage.bob, 0));
  const Item* ann = Find(doc, stage.ann);
  CHECK(ann && ann->rides == stage.van && ann->rides_from == 200 && ann->rides_until == -1 && ann->later_rides.empty());
}

// A seat for a time, as one step: the others keep it at every other time, and one already on it changes when he is.
void TestASeatIsTakenForATime() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  const int cem = doc.AddItem(ItemKind::Actor, "Cem");
  const int last = doc.shot().length - 1;
  Sit(&doc, stage.ann, {Ride{stage.car, 0, 0, 100}});
  Sit(&doc, cem, {Ride{stage.car, 0, 300, -1}});
  std::vector<MadeRoom> others;
  CHECK(SeatActorDuring(&doc, stage.bob, stage.car, 0, 100, 300, &others) && others.empty());
  const Item* bob = Find(doc, stage.bob);
  CHECK(bob->rides == stage.car && bob->seat == 0 && bob->rides_from == 100 && bob->rides_until == 300);
  CHECK(Find(doc, stage.ann)->rides_until == 100 && Find(doc, cem)->rides_from == 300);
  CHECK(!SeatActorDuring(&doc, stage.bob, stage.car, 0, 100, 300));
  // On the seat already: a later time that does not touch the others' leaves them theirs, one that does cuts it.
  Sit(&doc, cem, {Ride{stage.car, 0, 300, 400}});
  CHECK(SeatActorDuring(&doc, stage.bob, stage.car, 0, 400, 450, &others) && others.empty());
  CHECK(Find(doc, cem)->rides_from == 300 && Find(doc, cem)->rides_until == 400);
  CHECK(SeatActorDuring(&doc, stage.bob, stage.car, 0, 350, -1, &others) && others.size() == 1);
  CHECK(others.size() == 1 && others[0].actor == cem && others[0].out == 350 && others[0].in == -1 && Find(doc, cem)->rides_until == 350);
  doc.Undo();
  CHECK(Find(doc, cem)->rides_until == 400 && Find(doc, stage.bob)->rides_from == 400 && Find(doc, stage.bob)->rides_until == 450);
  // From another seat: who has it then is off it.
  others.clear();
  CHECK(SeatActorDuring(&doc, stage.bob, stage.van, 0, 0, -1) && SeatActorDuring(&doc, stage.bob, stage.car, 0, 50, 90, &others));
  CHECK(others.size() == 1 && others[0].actor == stage.ann && Find(doc, stage.ann)->rides == 0 && Find(doc, cem)->rides == stage.car);
  CHECK(SameOnceOpened(doc));
  // Inside the film, and an end after the start.
  CHECK(!SeatActorDuring(&doc, stage.bob, stage.car, 1, 50, 50) && !SeatActorDuring(&doc, stage.bob, stage.bob, 1, 0, -1));
  CHECK(!SeatActorDuring(&doc, stage.bob, stage.car, kMostSeats, 0, -1) && !SeatActorDuring(&doc, stage.car, stage.van, 0, 0, -1));
  CHECK(SeatActorDuring(&doc, stage.bob, stage.car, 1, -5, 1000000));
  bob = Find(doc, stage.bob);
  CHECK(bob->seat == 1 && bob->rides_from == 0 && bob->rides_until == last);
  CHECK(SeatActorDuring(&doc, stage.bob, stage.car, 1, 1000000, 2000000));
  bob = Find(doc, stage.bob);
  CHECK(bob->rides_from == last && bob->rides_until == -1);
}

// Who made room, for the editor to say.
void TestWhoMadeRoomIsSaid() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Stage stage = Set(&doc);
  const int cem = doc.AddItem(ItemKind::Actor, "Cem");
  const auto said = [&](const std::vector<MadeRoom>& others) { return MadeRoomText(doc.shot(), others, fps); };
  const auto ride = [&](int from, int until) { return std::vector<Ride>{Ride{stage.car, 0, from, until}}; };
  CHECK(said({}).empty());
  Sit(&doc, stage.ann, ride(0, 60));
  Sit(&doc, cem, ride(120, -1));
  std::vector<MadeRoom> others;
  CHECK(SeatActor(&doc, stage.bob, stage.car, 0, &others) && said(others) == "Ann and Cem are on foot again.");
  others.clear();
  CHECK(SeatActor(&doc, stage.bob, stage.car, 1, &others) && others.empty());
  CHECK(SeatActor(&doc, stage.ann, stage.car, 1, &others) && said(others) == "Bob is on foot again.");
  CHECK(said({{stage.ann}, {stage.bob}, {cem}}) == "Ann, Bob and Cem are on foot again.");
  // One goes, and another is out sooner; then she stays longer, and he is in later.
  Sit(&doc, stage.ann, ride(0, 60));
  Sit(&doc, stage.bob, ride(60, 120));
  Sit(&doc, cem, ride(120, -1));
  others.clear();
  CHECK(SetRideStart(&doc, cem, 30, &others) && said(others) == "Bob is on foot again. Ann gets out at " + FormatTimecode(30, fps) + ".");
  others.clear();
  CHECK(SetRideEnd(&doc, stage.ann, 200, &others) && said(others) == "Cem gets in at " + FormatTimecode(200, fps) + ".");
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

// Who sits in a vehicle now goes by the scene's time: a freeze of the shot, and a scene held while the playhead is
// elsewhere, keep him in his seat past the frame he gets out at.
void TestAFreezeKeepsHimInHisSeat() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0) && SetRideStart(&doc, stage.ann, 60) && SetRideEnd(&doc, stage.ann, 180));
  doc.EditShot("Freeze")->freezes[100] = 200;
  const auto sits = [&](int frame) { return RidesAt(doc.shot(), *Find(doc, stage.ann), frame); };
  for (const int playhead : {220, 250}) {
    doc.SetPlayhead(playhead);
    CHECK(doc.scene_frame() == playhead - 100 && sits(doc.scene_frame()) && !sits(playhead));
  }
  doc.SetPlayhead(290);
  CHECK(!sits(doc.scene_frame()));
  doc.SetPlayhead(220);
  doc.Freeze(true);
  doc.SetPlayhead(0);
  CHECK(doc.scene_frame() == 120 && sits(doc.scene_frame()) && !sits(0));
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

// Seen to get out he is only of a vehicle that is in the scene up to then, and where the film has him beside it next. One lost
// sight of in a car rides in it until he is seen again, wherever that is.
void TestHeIsSeenToGetOutBesideTheVehicleOnly() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Stage stage = Set(&doc);
  const auto there = [&](size_t n = 0) {
    const Item* ann = Find(doc, stage.ann);
    const std::vector<Ride> rides = RidesOf(*ann);
    return n < rides.size() && GetsOutThere(doc.shot(), *ann, rides[n], fps, MeasuredGaits(), RideRestart(doc.shot(), *ann, nullptr));
  };
  const auto then = [&](const std::vector<Walk>& walks) { doc.EditItem(stage.ann, "Walk")->walks = walks; };
  doc.EditItem(stage.car, "Place")->position[0] = 100;
  Item* placed = doc.EditItem(stage.ann, "Place");
  placed->marked = true;
  for (float& at : placed->position) at = 0;
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0) && SetRideEnd(&doc, stage.ann, 300));
  const WalkPoint door = RideRestart(doc.shot(), *Find(doc, stage.ann), nullptr).place;
  // Rides and walks drawn by hand: he stands at the door, and a walk sets off from there. His mark is 100 m off.
  CHECK(there());
  CHECK(SetRideEnd(&doc, stage.ann, -1) && !there());   // to the end of the film
  CHECK(SetRideEnd(&doc, stage.ann, 300) && there());
  Walk to, on;
  to.points = {{3, 0, 0}};
  on.start = 300;
  on.points = {{5, 0, 30}};
  then({on});
  CHECK(there());
  CHECK(SetRideStart(&doc, stage.ann, 200));
  then({to});
  CHECK(there());
  then({to, on});
  CHECK(there());
  // A take has him where it was recorded, from the end of the ride on.
  const auto recorded = [&](int start, float off) {
    Walk take;
    take.start = start;
    take.take.resize(2);
    take.take[0].place = {door[0] + off, door[1], door[2]};
    take.take[1] = take.take[0];
    take.take[1].place[2] += 3;
    take.take[1].seconds = 2;
    then({take});
    return there();
  };
  CHECK(recorded(300, 0) && recorded(300, 14.9f) && recorded(360, 1));
  CHECK(!recorded(300, 15.1f) && !recorded(300, 60) && !recorded(360, 60));
  // A car a recording saw is in the scene for as long as it was seen.
  const auto seen_for = [&](int frames) {
    Item* car = doc.EditItem(stage.car, "Drive");
    car->passing = true;
    Drive drive;
    drive.take.resize(2);
    drive.take[1].seconds = static_cast<float>((frames - 0.5) / fps);   // a take ends at the next whole frame
    car->drives = {drive};
    return there();
  };
  recorded(300, 1);
  CHECK(seen_for(600) && seen_for(300) && seen_for(299));
  CHECK(!seen_for(298) && !seen_for(120));
  // Of two rides each has its own door.
  seen_for(600);
  CHECK(RideAgain(&doc, stage.ann, stage.van, 0, 400, 500));
  Item* van = doc.EditItem(stage.van, "Place");
  van->position[0] = 500;
  Walk between, after;
  between.start = 300;
  between.take.resize(2);
  between.take[0].place = {door[0] + 2, door[1], door[2]};
  between.take[1] = between.take[0];
  between.take[1].seconds = 1;
  after = between;
  after.start = 500;
  after.take[0].place = after.take[1].place = {500, 0, 0};
  then({between, after});
  CHECK(there(0) && there(1));
  after.take[0].place = after.take[1].place = {560, 0, 0};
  then({between, after});
  CHECK(there(0) && !there(1));
  // To the end of the film he stays in it.
  CHECK(SetRideEnd(&doc, stage.ann, -1) && !there());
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
  // This one says no outfit and saw no clothes: the actor keeps what they wear.
  CHECK(you && you->walks.empty() && you->rides == made.item && you->rides_from == 0 && you->outfit == 7);
  CHECK(you && you->position[0] == 100 && you->position[2] == 200);
}

// Record a take on an actor, then drive: the take is the vehicle's drive with
// that actor at the wheel, its own model and look kept, though the person's character is of another model.
void TestAnActorsTakeDrivenIsTheDrive() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Stage stage = Set(&doc);
  {
    Item* ann = doc.EditItem(stage.ann, "Set", "set");
    ann->kit = "s_m_y_marine_01";
    ann->outfit = 3;
    doc.EndGesture();
  }
  RecordedDriver driver;
  driver.item = stage.ann;
  driver.kit = "player_story000_00";   // the person's character
  driver.picked = true;
  Recording recording = OnFootThenDriving();
  const Recorded made = AddRecordedDrive(&doc, stage.car, "", "", "", recording, MeasuredGaits(), &driver);
  const Item* ann = Find(doc, stage.ann);
  CHECK(made.item == stage.car && made.driver == stage.ann);
  CHECK(ann && ann->kit == "s_m_y_marine_01" && ann->outfit == 3 && ann->name == "Ann");
  CHECK(ann && ann->rides == stage.car && ann->seat == 0 && ann->rides_from == 4 * fps);
  CHECK(Find(doc, stage.car)->drives.size() == 1);
  int actors = 0;
  for (const Item& item : doc.shot().items) actors += item.kind == ItemKind::Actor ? 1 : 0;
  CHECK(actors == 2);   // Ann and Bob: no new actor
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

// He rides again after he got out (Item::later_rides): in another vehicle, or the same one. Each ride has its
// frames, a seat is one actor's at any time of the film, and his walks go on from each door he got out of.
void TestHeRidesAgain() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  if (Item* van = doc.EditItem(stage.van, "Place")) van->position[0] = 40;
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0) && SetRideStart(&doc, stage.ann, 30) && SetRideEnd(&doc, stage.ann, 90));
  CHECK(RideAgain(&doc, stage.ann, stage.van, 1, 120, 200));
  // Not while he is still in the last one, nor after one that goes to the end, nor an end before its start.
  CHECK(!RideAgain(&doc, stage.ann, stage.car, 0, 150, -1));
  CHECK(!RideAgain(&doc, stage.ann, stage.car, 0, 260, 250));
  CHECK(RideAgain(&doc, stage.ann, stage.car, 0, 210, -1));
  CHECK(!RideAgain(&doc, stage.ann, stage.car, 0, 400, -1));
  CHECK(!RideAgain(&doc, stage.bob, stage.car, 1, 10, -1));   // Bob rides in nothing yet
  const Item* ann = Find(doc, stage.ann);
  CHECK(ann && ann->later_rides.size() == 2 && RidesOf(*ann).size() == 3);
  Riding riding;
  CHECK(ann && RidesAt(doc.shot(), *ann, 60, &riding) && riding.vehicle == stage.car);
  CHECK(ann && !RidesAt(doc.shot(), *ann, 100) && !RidesAt(doc.shot(), *ann, 205));
  CHECK(ann && RidesAt(doc.shot(), *ann, 130, &riding) && riding.vehicle == stage.van && riding.seat == 1);
  CHECK(ann && RidesAt(doc.shot(), *ann, 500, &riding) && riding.vehicle == stage.car);
  // The ride that matters: the first before it, the one he is in, the last he got out of.
  Ride near_ride;
  CHECK(ann && RideNear(doc.shot(), *ann, 0, &near_ride) && near_ride.from == 30);
  CHECK(ann && RideNear(doc.shot(), *ann, 100, &near_ride) && near_ride.until == 90);
  CHECK(ann && RideNear(doc.shot(), *ann, 205, &near_ride) && near_ride.vehicle == stage.van && near_ride.until == 200);
  CHECK(ann && RidesIn(*ann, stage.van) && !RidesIn(*Find(doc, stage.bob), stage.van));
  CHECK(RiderOn(doc.shot(), stage.van, 1) == stage.ann);
  // Out of each again beside its door: his walks go on from there.
  const WalkRestart restart = RideRestart(doc.shot(), *ann, nullptr);
  const OnPath van_door = OutBeside(Find(doc, stage.van)->position, 0, VehicleSizeOf(Find(doc, stage.van)->kit), 1);
  CHECK(restart.frame == 90 && restart.later.size() == 1 && restart.later[0].frame == 200 &&
        Near(restart.later[0].place, van_door.position[0], van_door.position[1], van_door.position[2]));
  CHECK(Near(StandOf(*ann, 205, doc.film().fps, MeasuredGaits(), &restart).position, van_door.position[0], van_door.position[1],
             van_door.position[2]));
  // His first ride cannot end where the next begins.
  CHECK(!SetRideEnd(&doc, stage.ann, 120) && SetRideEnd(&doc, stage.ann, 100));
  // Saved and read again.
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &error));
  for (const Item& item : read.shots[0].items) {
    if (item.id != stage.ann) continue;
    CHECK(item.rides_until == 100 && item.later_rides.size() == 2);
    if (item.later_rides.size() == 2) {
      CHECK(item.later_rides[0].vehicle == stage.van && item.later_rides[0].seat == 1 && item.later_rides[0].from == 120 &&
            item.later_rides[0].until == 200);
      CHECK(item.later_rides[1].vehicle == stage.car && item.later_rides[1].from == 210 && item.later_rides[1].until == -1);
    }
  }
  // Bob takes the van's seat: Ann's ride there is over, the others stay.
  CHECK(SeatActor(&doc, stage.bob, stage.van, 1));
  ann = Find(doc, stage.ann);
  CHECK(ann && ann->rides == stage.car && ann->later_rides.size() == 1 && ann->later_rides[0].from == 210);
  // In to the end of the first: he rides no more after it.
  CHECK(SetRideEnd(&doc, stage.ann, -1) && Find(doc, stage.ann)->later_rides.empty());
}

// A saved film's later rides that are out of order, in no vehicle, or after one that goes to the end are left out.
void TestBadLaterRidesAreLeftOut() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0) && SetRideEnd(&doc, stage.ann, 90));
  Film film = doc.film();
  for (Item& item : film.shots[0].items) {
    if (item.id == stage.ann) item.later_rides = {Ride{stage.van, 0, 120, 200}, Ride{stage.car, 0, 150, -1}, Ride{stage.car, 0, 300, -1}};
  }
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &read, &error));
  for (const Item& item : read.shots[0].items) {
    if (item.id == stage.ann) CHECK(item.later_rides.size() == 1 && item.later_rides[0].vehicle == stage.van);
  }
  // No first ride: the first later one is his first.
  Item bob;
  bob.kind = ItemKind::Actor;
  bob.later_rides = {Ride{stage.van, 1, 10, 50}, Ride{stage.car, 0, 60, -1}};
  SettleRides(&bob);
  CHECK(bob.rides == stage.van && bob.seat == 1 && bob.rides_from == 10 && bob.rides_until == 50 && bob.later_rides.size() == 1);
  // A ride in a vehicle that is gone is left out alone: a film saved so before removing a vehicle took its people out.
  for (Item& item : film.shots[0].items) {
    if (item.id == stage.ann) item.later_rides = {Ride{999, 0, 120, 200}, Ride{stage.car, 0, 300, -1}};
  }
  CHECK(FilmFromText(FilmToText(film), &read, &error));
  for (const Item& item : read.shots[0].items) {
    if (item.id == stage.ann) CHECK(item.rides == stage.car && item.later_rides.size() == 1 && item.later_rides[0].from == 300);
  }
  for (Item& item : film.shots[0].items) {
    if (item.id == stage.ann) item.rides = 999;
  }
  CHECK(FilmFromText(FilmToText(film), &read, &error));
  for (const Item& item : read.shots[0].items) {
    if (item.id == stage.ann) CHECK(item.rides == stage.car && item.rides_from == 300 && item.later_rides.empty());
  }
}

// Removing a vehicle takes its people out of it, in the same step, and leaves them in the others: what is saved then and
// read again is what was seen. Fails if the ride in the removed one stays, which cost him all rides after it.
void TestRemovingAVehicleKeepsTheOtherRides() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  CHECK(SeatActor(&doc, stage.ann, stage.car, 0) && SetRideEnd(&doc, stage.ann, 90));
  CHECK(SeatActor(&doc, stage.bob, stage.car, 1));
  if (Item* ann = doc.EditItem(stage.ann, "rides")) ann->later_rides = {Ride{stage.van, 0, 150, 200}, Ride{stage.car, 0, 300, -1}};
  CHECK(doc.RemoveItem(stage.car, "Remove vehicle"));
  const Item* ann = Find(doc, stage.ann);
  CHECK(ann && ann->rides == stage.van && ann->rides_from == 150 && ann->rides_until == 200 && ann->later_rides.empty());
  CHECK(Find(doc, stage.bob) && Find(doc, stage.bob)->rides == 0);
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &error));
  for (const Item& item : read.shots[0].items) {
    if (item.id == stage.ann) CHECK(item.rides == stage.van && item.rides_from == 150 && item.rides_until == 200);
  }
  CHECK(doc.Undo());   // one step for all of it
  ann = Find(doc, stage.ann);
  CHECK(Find(doc, stage.car) && ann && ann->rides == stage.car && ann->later_rides.size() == 2 && Find(doc, stage.bob)->rides == stage.car);
}

// On foot, in the car, on foot, in the van, on foot, in the car again, on foot: whichever vehicle is taken out of the film, or
// left out as a film is opened, each recorded walk stays where it was recorded. Fails if the one after a ride that is gone goes
// on from the end of the walk before it, hundreds of metres off.
void TestAWalkAfterAVehicleThatIsGoneStaysInPlace() {
  const float begins[4][3] = {{0, 0, 0}, {100, 1, 0}, {500, 2, 40}, {-300, 3, 80}};
  const int starts[4] = {0, 200, 400, 600};
  const auto taken = [&](Document* doc, const Stage& stage) {
    Item* ann = doc->EditItem(stage.ann, "Take");
    ann->marked = true;
    ann->position[0] = ann->position[1] = ann->position[2] = 0;
    ann->heading = 30;
    ann->walks.clear();
    for (int part = 0; part < 4; ++part) {
      Walk take;
      take.start = starts[part];
      take.name = "Recording 1";
      for (int i = 0; i <= 10; ++i) {
        BodyKey key;
        key.seconds = i / 10.0f;
        key.place = {begins[part][0] + i * 0.1f, begins[part][1], begins[part][2]};
        key.heading = 0.5f * part;
        take.take.push_back(key);
      }
      ann->walks.push_back(take);
    }
    // The vehicles drove in the same recording.
    for (const int vehicle : {stage.car, stage.van}) {
      Drive drive;
      drive.name = "Recording 1";
      for (int i = 0; i <= 10; ++i) {
        BodyKey key;
        key.seconds = i / 10.0f;
        key.place = {0, 0, i * 0.5f};
        drive.take.push_back(key);
      }
      if (Item* edit = doc->EditItem(vehicle, "Take")) edit->drives = {drive};
    }
  };
  const auto stands = [&](const Shot& shot, const Item& ann, int fps, float beside) {
    const WalkRestart restart = RideRestart(shot, ann, nullptr);
    bool all = true;
    for (int part = 1; part < 4; ++part) {
      const Stand at = StandOf(ann, starts[part], fps, MeasuredGaits(), &restart), on = StandOf(ann, starts[part] + fps, fps, MeasuredGaits(), &restart);
      all = all && Near(at.position, begins[part][0] + beside, begins[part][1], begins[part][2]) &&
            Near(on.position, begins[part][0] + 1 + beside, begins[part][1], begins[part][2]) && std::fabs(at.heading - 0.5f * part) < 1e-3f;
    }
    return all;
  };
  const auto in_place = [&](const Shot& shot, int who, int fps) {
    const Item* ann = nullptr;
    for (const Item& item : shot.items) ann = item.id == who ? &item : ann;
    return ann && stands(shot, *ann, fps, 0);
  };
  const std::vector<Ride> rides = {{0, 0, 100, 200}, {0, 0, 300, 400}, {0, 0, 500, 600}};
  for (int gone = 0; gone < 4; ++gone) {   // the car, the van, both, or its seat is taken by another
    for (const bool opened : {false, true}) {
      Document doc(GameFilm());
      const int fps = doc.film().fps;
      const Stage stage = Set(&doc);
      std::vector<Ride> hers = rides;
      hers[0].vehicle = hers[2].vehicle = stage.car;
      hers[1].vehicle = stage.van;
      taken(&doc, stage);
      Sit(&doc, stage.ann, hers);
      CHECK(in_place(doc.shot(), stage.ann, fps));
      if (!opened) {
        if (gone == 0 || gone == 2) CHECK(doc.RemoveItem(stage.car, "Remove vehicle"));
        if (gone == 1 || gone == 2) CHECK(doc.RemoveItem(stage.van, "Remove vehicle"));
        if (gone == 3) CHECK(SeatActor(&doc, stage.bob, stage.van, 0));
        CHECK(in_place(doc.shot(), stage.ann, fps));
        CHECK(SameOnceOpened(doc));
        continue;
      }
      // A film from before that: the vehicle is gone, and the rides in it are still there; or two are on one seat.
      Film film = doc.film();
      std::vector<Item>& items = film.shots[0].items;
      if (gone == 3) {
        std::stable_partition(items.begin(), items.end(), [&](const Item& item) { return item.id != stage.ann; });
        for (Item& item : items) {
          if (item.id == stage.bob) item.rides = stage.van, item.seat = 0;
        }
      } else {
        items.erase(std::remove_if(items.begin(), items.end(), [&](const Item& item) { return (gone != 1 && item.id == stage.car) || (gone != 0 && item.id == stage.van); }),
                    items.end());
      }
      Film read;
      std::string error;
      CHECK(FilmFromText(FilmToText(film), &read, &error));
      CHECK(in_place(read.shots[0], stage.ann, fps));
    }
  }
  // Out of the car altogether, and into another.
  for (const bool out : {false, true}) {
    Document doc(GameFilm());
    const Stage stage = Set(&doc);
    taken(&doc, stage);
    Sit(&doc, stage.ann, {{stage.car, 0, 100, 200}, {stage.van, 0, 300, 400}, {stage.car, 0, 500, 600}});
    CHECK(out ? SeatActor(&doc, stage.ann, 0, 0) : SeatActor(&doc, stage.ann, stage.van, 1));
    CHECK(in_place(doc.shot(), stage.ann, doc.film().fps));
    CHECK(Find(doc, stage.ann)->walks[1].apart == out);   // out of the other at the same time: it follows that
    CHECK(doc.Undo() && !Find(doc, stage.ann)->walks[2].apart);
  }
  // Whatever else takes a ride away or changes its end.
  enum class Way { Recorded, Perched, OutLater, ToTheEnd, ToTheEndAndOut, InLater };
  for (const Way way : {Way::Recorded, Way::Perched, Way::OutLater, Way::ToTheEnd, Way::ToTheEndAndOut, Way::InLater}) {
    Document doc(GameFilm());
    const Stage stage = Set(&doc);
    taken(&doc, stage);
    Sit(&doc, stage.ann, {{stage.car, 0, 100, 200}, {stage.van, 0, 300, 400}, {stage.car, 0, 500, 600}});
    if (Shot* shot = doc.EditShot("Length")) shot->length = 900;
    const std::string before = FilmToText(doc.film());
    if (way == Way::Recorded) {
      RecordedDriver driver;
      driver.item = stage.bob;
      driver.picked = true;
      const Recorded drove = AddRecordedDrive(&doc, stage.car, "", "", "", OnFootThenDriving(), MeasuredGaits(), &driver);
      CHECK(drove.driver == stage.bob && Find(doc, stage.ann)->rides == stage.van && Find(doc, stage.ann)->later_rides.empty());
    } else if (way == Way::Perched) {
      CHECK(PerchActor(&doc, stage.ann, stage.van, "hood") && Find(doc, stage.ann)->rides == 0);
    } else if (way == Way::InLater) {
      CHECK(SetRideStart(&doc, stage.ann, 250) && Find(doc, stage.ann)->rides_until < 0);
    } else {
      CHECK(SetRideEnd(&doc, stage.ann, way == Way::OutLater ? 250 : -1));
      if (way == Way::ToTheEndAndOut) CHECK(SetRideEnd(&doc, stage.ann, 200) && Find(doc, stage.ann)->later_rides.empty());
    }
    CHECK(in_place(doc.shot(), stage.ann, doc.film().fps));
    CHECK(SameOnceOpened(doc));
    for (int step = way == Way::ToTheEndAndOut ? 2 : 1; step > 0; --step) doc.Undo();
    CHECK(FilmToText(doc.film()) == before);   // its walks in the same step
  }
  // A copy rides in nothing: its walks go along with it, beside its source's.
  {
    Document doc(GameFilm());
    const Stage stage = Set(&doc);
    taken(&doc, stage);
    Sit(&doc, stage.ann, {{stage.car, 0, 100, 200}, {stage.van, 0, 300, 400}, {stage.car, 0, 500, 600}});
    const Item copy = CopyOfActor(*Find(doc, stage.ann), {2.0f, 0, 0});
    CHECK(copy.rides == 0 && stands(doc.shot(), copy, doc.film().fps, 2.0f));
  }
  // Somebody who went along has their own places from the start (AddOthers). Moved and turned since, they are where they were
  // recorded for as long as a ride is before that, and also once the vehicles go.
  for (int gone = 0; gone < 3; ++gone) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    const Stage stage = Set(&doc);
    taken(&doc, stage);
    Sit(&doc, stage.ann, {{stage.car, 0, 100, 200}, {stage.van, 0, 300, 400}, {stage.car, 0, 500, 600}});
    if (Item* ann = doc.EditItem(stage.ann, "With them")) {
      for (size_t part = 1; part < ann->walks.size(); ++part) {
        SetApart(&ann->walks[part], MarkOf(*ann), MarkHeading(*ann), ann->walks[part].take.front().place, ann->walks[part].take.front().heading);
      }
      ann->heading += 90;
      ann->position[0] += 5;
    }
    CHECK(in_place(doc.shot(), stage.ann, fps));
    if (gone != 1) CHECK(doc.RemoveItem(stage.car, "Remove vehicle"));
    if (gone != 0) CHECK(doc.RemoveItem(stage.van, "Remove vehicle"));
    CHECK(in_place(doc.shot(), stage.ann, fps));
  }
  // Put for the time of the first ride into a car that did not drive, then moved and turned, and out of it again: every walk is where
  // it was recorded, those after the vehicles they do not ride in any more too, for a walk of the same recording begins as they get
  // out. The same for somebody who went along. Fails if only the walk that begins there is known by that ride.
  enum class Off { CarGone, SeatTaken, OnTheHood, OnFoot };
  for (const Off off : {Off::CarGone, Off::SeatTaken, Off::OnTheHood, Off::OnFoot}) {
    for (const bool along : {false, true}) {
      Document doc(GameFilm());
      const int fps = doc.film().fps;
      const Stage stage = Set(&doc);
      const int third = doc.AddItem(ItemKind::Vehicle, "Asea");
      taken(&doc, stage);
      Sit(&doc, stage.ann, {{stage.car, 0, 100, 200}, {stage.van, 0, 300, 400}, {stage.car, 0, 500, 600}});
      Item* ann = doc.EditItem(stage.ann, "With them");
      for (size_t part = 1; along && part < ann->walks.size(); ++part) {
        SetApart(&ann->walks[part], MarkOf(*ann), MarkHeading(*ann), ann->walks[part].take.front().place, ann->walks[part].take.front().heading);
      }
      ann->passing = along;
      CHECK(SeatActor(&doc, stage.ann, third, 0) && RidesOf(*Find(doc, stage.ann)).size() == 1 && Find(doc, stage.ann)->walks[2].apart);
      ann = doc.EditItem(stage.ann, "Move");
      ann->heading += 90;
      ann->position[0] += 5;
      CHECK(in_place(doc.shot(), stage.ann, fps));
      if (off == Off::CarGone) CHECK(doc.RemoveItem(third, "Remove vehicle"));
      if (off == Off::SeatTaken) CHECK(SeatActor(&doc, stage.bob, third, 0));
      if (off == Off::OnTheHood) CHECK(PerchActor(&doc, stage.ann, third, "hood"));
      if (off == Off::OnFoot) CHECK(SeatActor(&doc, stage.ann, 0, 0));
      CHECK(Find(doc, stage.ann)->rides == 0 && in_place(doc.shot(), stage.ann, fps));
    }
  }
  // Moved behind a performance that takes them on from the car, the walk goes on from where that left them, also once they sit
  // in another car for the same time.
  {
    Document doc(GameFilm());
    const Stage stage = Set(&doc);
    taken(&doc, stage);
    if (Item* ann = doc.EditItem(stage.ann, "Later")) {
      ann->walks.resize(2);
      ann->walks[1].start = 300;
    }
    Sit(&doc, stage.ann, {{stage.car, 0, 100, 200}});
    CHECK(SeatActor(&doc, stage.ann, stage.van, 0));
    WalkRestart restart = RideRestart(doc.shot(), *Find(doc, stage.ann), nullptr);
    WalkExit left;
    left.frame = 300;
    left.stays = left.placed = true;
    left.place = {7, 0, 7};
    restart.later.push_back(left);
    CHECK(Near(StandOf(*Find(doc, stage.ann), 300, doc.film().fps, MeasuredGaits(), &restart).position, 7, 0, 7));
    // Nor is it cut off by an end of the ride that is changed and changed back.
    for (const int end : {-1, 350}) {
      CHECK(SetRideEnd(&doc, stage.ann, end) && Find(doc, stage.ann)->walks[1].apart);
      CHECK(SetRideEnd(&doc, stage.ann, 200) && !Find(doc, stage.ann)->walks[1].apart);
      CHECK(Near(StandOf(*Find(doc, stage.ann), 300, doc.film().fps, MeasuredGaits(), &restart).position, 7, 0, 7));
    }
    // One the person has put elsewhere since keeps its place.
    CHECK(SetRideEnd(&doc, stage.ann, -1));
    if (Item* ann = doc.EditItem(stage.ann, "Move")) ann->position[0] += 5;
    CHECK(SetRideEnd(&doc, stage.ann, 200) && Find(doc, stage.ann)->walks[1].apart);
  }
  // Somebody who went along was seen again later on, and the recording gave that walk its place: it begins there and not where a
  // performance left them, whatever becomes of the ride meanwhile. Fails if the walk loses its place once it is the first after a
  // ride again.
  for (const bool by_hand : {false, true}) {
    Document doc(GameFilm());
    const Stage stage = Set(&doc);
    taken(&doc, stage);
    if (Item* ann = doc.EditItem(stage.ann, "Later")) {
      ann->passing = true;
      ann->walks.resize(2);
      ann->walks[1].start = 300;
      SetApart(&ann->walks[1], MarkOf(*ann), MarkHeading(*ann), ann->walks[1].take.front().place, ann->walks[1].take.front().heading);
    }
    Sit(&doc, stage.ann, {{stage.car, 0, 100, 200}});
    const auto later = [&] {
      WalkRestart restart = RideRestart(doc.shot(), *Find(doc, stage.ann), nullptr);
      WalkExit left;
      left.frame = 290;
      left.stays = left.placed = true;
      left.place = {7, 0, 7};
      restart.later.push_back(left);
      return StandOf(*Find(doc, stage.ann), 300, doc.film().fps, MeasuredGaits(), &restart).position;
    };
    CHECK(Near(later(), 100, 1, 0));
    if (by_hand) CHECK(doc.RemoveItem(stage.car, "Remove vehicle") && SeatActor(&doc, stage.ann, stage.van, 0));
    else CHECK(SetRideEnd(&doc, stage.ann, -1));
    CHECK(SetRideEnd(&doc, stage.ann, by_hand ? 150 : 200) && Find(doc, stage.ann)->walks[1].apart && Near(later(), 100, 1, 0));
  }
}

// Somebody who went along on foot in a recording, or the copy of an actor, has later walks with places of their own, and was moved
// since. Put into a car by hand, out of it before such a walk, and taken off it again, they are where they were before: the car has
// nothing to do with that walk, also when it `drove` in the same recording: they walked meanwhile. Fails if the walk is left where it
// was recorded, 5 m off, or on the copy's source.
void TestACarByHandLeavesTheOwnPlaces(const std::string& drove) {
  enum class Way { OnFoot, CarGone, SeatTaken, OnTheHood };
  for (const Way way : {Way::OnFoot, Way::CarGone, Way::SeatTaken, Way::OnTheHood}) {
    Document doc(GameFilm());
    const Stage stage = Set(&doc);
    const int fps = doc.film().fps;
    if (Item* ann = doc.EditItem(stage.ann, "Take")) {
      ann->marked = true;
      ann->position[0] = ann->position[1] = ann->position[2] = 0;
      ann->heading = 30;
      ann->walks.clear();
      for (const int start : {0, 300}) {
        Walk take;
        take.start = start;
        take.name = "Recording 1";
        for (int i = 0; i <= 10; ++i) {
          BodyKey key;
          key.seconds = i / 10.0f;
          key.place = {start / 10.0f + i * 0.1f, 0, 0};
          take.take.push_back(key);
        }
        ann->walks.push_back(take);
      }
      SetApart(&ann->walks[1], MarkOf(*ann), MarkHeading(*ann), {30, 0, 0}, 0);
      ann->position[2] += 5;
    }
    Drive other;
    other.name = drove;
    if (Item* car = doc.EditItem(stage.car, "Drive")) car->drives = {other};
    const auto later = [&] {
      const WalkRestart restart = RideRestart(doc.shot(), *Find(doc, stage.ann), nullptr);
      return StandOf(*Find(doc, stage.ann), 300, fps, MeasuredGaits(), &restart).position;
    };
    CHECK(Near(later(), 30, 0, 5));
    CHECK(SeatActor(&doc, stage.ann, stage.car, 0) && SetRideEnd(&doc, stage.ann, 200));
    if (way == Way::OnFoot) CHECK(SeatActor(&doc, stage.ann, 0, 0));
    if (way == Way::CarGone) CHECK(doc.RemoveItem(stage.car, "Remove vehicle"));
    if (way == Way::SeatTaken) CHECK(SeatActor(&doc, stage.bob, stage.car, 0));
    if (way == Way::OnTheHood) CHECK(PerchActor(&doc, stage.ann, stage.car, "hood"));
    CHECK(Find(doc, stage.ann)->rides == 0 && Near(later(), 30, 0, 5));
  }
}

// A film saved with the vehicle of the first ride gone and its number still in the actor, who was moved after that: a later walk
// with a place of its own went along with the mark there, and it is there once the film is opened. Fails if it is put back where it
// was recorded.
void TestAnOldFilmsOwnPlacesStay() {
  enum class Gone { FirstVehicle, SecondVehicle, Seat };
  for (const Gone gone : {Gone::FirstVehicle, Gone::SecondVehicle, Gone::Seat}) {
    Document doc(GameFilm());
    const Stage stage = Set(&doc);
    if (Item* ann = doc.EditItem(stage.ann, "Take")) {
      ann->marked = true;
      ann->position[0] = ann->position[1] = ann->position[2] = 0;
      ann->heading = 0;
      ann->walks.clear();
      for (const int start : {0, 200, 400}) {
        Walk take;
        take.start = start;
        take.name = "Recording 1";
        for (int i = 0; i <= 10; ++i) {
          BodyKey key;
          key.seconds = i / 10.0f;
          key.place = {static_cast<float>(start) + i * 0.1f, 0, 0};
          take.take.push_back(key);
        }
        if (start > 0) SetApart(&take, MarkOf(*ann), MarkHeading(*ann), take.take.front().place, 0);
        ann->walks.push_back(take);
      }
    }
    Sit(&doc, stage.ann, {{stage.car, 0, 100, 200}, {stage.van, 0, 300, 400}});
    if (Item* ann = doc.EditItem(stage.ann, "Move")) ann->position[2] += 5;
    Film film = doc.film();
    std::vector<Item>& items = film.shots[0].items;
    int who = stage.ann;
    if (gone == Gone::Seat) {
      // Somebody before them in the list has the same seats at the same time.
      const auto ann = std::find_if(items.begin(), items.end(), [&](const Item& item) { return item.id == stage.ann; });
      Item twin = *ann;
      twin.id = who = 4000;
      items.push_back(std::move(twin));
    } else {
      const int vehicle = gone == Gone::FirstVehicle ? stage.car : stage.van;
      items.erase(std::remove_if(items.begin(), items.end(), [&](const Item& item) { return item.id == vehicle; }), items.end());
    }
    const auto at = [&](const Shot& shot, int start) {
      const Item* ann = nullptr;
      for (const Item& item : shot.items) ann = item.id == who ? &item : ann;
      if (!ann) return WalkPoint{};
      const WalkRestart restart = RideRestart(shot, *ann, nullptr);
      return StandOf(*ann, start, film.fps, MeasuredGaits(), &restart).position;
    };
    Film read;
    std::string error;
    const std::string text = FilmToText(film);
    CHECK(text.find("rides") != std::string::npos);
    CHECK(FilmFromText(text, &read, &error));
    // Without the first vehicle no ride counted; without the second the end of the first one did, for both walks; and both rides did
    // for one whose seat is somebody else's.
    const float beside = gone == Gone::FirstVehicle ? 5.0f : 0.0f;
    CHECK(Near(at(film.shots[0], 200), 200, 0, beside) && Near(at(film.shots[0], 400), 400, 0, beside));
    CHECK(Near(at(read.shots[0], 200), 200, 0, beside));
    CHECK(Near(at(read.shots[0], 400), 400, 0, 0));   // without the first vehicle: out of the van before it, which is still there
  }
}

// Out of the car and in again is two rides, and what they did on foot between
// is a walk from the door.
Recording OutAndBackIn() {
  Recording recording = OnFootThenDriving();   // on foot 50..54 s, in the car 54..62 s, ending at (100, 5, 130)
  recording.seconds = 22.0;
  for (int i = 1; i <= 90; ++i) {   // out on its left, three metres along -x
    const double t = i / 30.0;
    recording.body.push_back(At(62.0 + t, 98 - static_cast<float>(t), 5, 130, 1.57f));
  }
  for (int i = 1; i <= 30; ++i) {   // and back to the door in a second
    const double t = i / 30.0;
    recording.body.push_back(At(65.0 + t, 95 + static_cast<float>(t) * 3, 5, 130, -1.57f));
  }
  for (int i = 0; i <= 6 * 30; ++i) {   // in again from 66 s, on along -z
    const double t = i / 30.0;
    recording.car.push_back(At(66.0 + t, 100, 5, 130 - static_cast<float>(t) * 5, 0));
  }
  return recording;
}

void TestARecordingGetsBackIn() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  RecordedDriver driver;
  driver.kit = "player_story000_00";
  const Recording recording = OutAndBackIn();
  const std::vector<RecordedRide> spans = RecordedRides(recording);
  CHECK(spans.size() == 2 && spans[0].car == -1 && spans[1].car == -1 && spans[0].last < 62.1 && spans[1].first > 65.9);
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits(), &driver);
  const Item* you = Find(doc, made.driver);
  CHECK(you && you->rides == made.item && you->rides_from == 4 * fps && you->rides_until >= 12 * fps && you->rides_until <= 12 * fps + 3);
  CHECK(you && you->later_rides.size() == 1);
  if (you && you->later_rides.size() == 1) {
    const Ride& again = you->later_rides[0];
    CHECK(again.vehicle == made.item && again.seat == 0 && again.from == 16 * fps && again.until == -1);
  }
  // Two walks: to the car, and out of it and back.
  CHECK(you && you->walks.size() == 2 && you->walks[1].start == you->rides_until);
  CHECK(you && !RidesAt(doc.shot(), *you, 14 * fps) && RidesAt(doc.shot(), *you, 16 * fps + 1) && RidesAt(doc.shot(), *you, 21 * fps));
  CHECK(you && Near(StandOf(*you, 16 * fps - 1, fps, MeasuredGaits()).position, 98, 5, 130, 0.15f));
  // One drive for the car, parked while they were out of it, and the film as long as the recording.
  const Item* car = Find(doc, made.item);
  CHECK(car && car->drives.size() == 1 && made.cars.empty() && doc.shot().length >= 22 * fps);
  // A tick the game did not say which vehicle it was is no getting out.
  Recording blip = OnFootThenDriving();
  blip.car.erase(blip.car.begin() + 100, blip.car.begin() + 103);
  blip.body.push_back(At(54.0 + 101 / 30.0, 100, 5, 190));
  CHECK(RecordedRides(blip).size() == 1);
}

// Out of one vehicle and into another: the other is a vehicle of the film too, with its own drive, and the actor's
// second ride is in it.
void TestARecordingTakesAnotherVehicle() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = OnFootThenDriving();
  recording.seconds = 20.0;
  for (int i = 1; i <= 75; ++i) recording.body.push_back(At(62.0 + i / 30.0, 98 - static_cast<float>(i) * 0.08f, 5, 130, 1.57f));
  RecordedCar other;
  other.kit = "Vehicles/Muscle/dominator/Dominator";
  other.title = "Dominator";
  for (int i = 0; i <= 165; ++i) other.samples.push_back(At(64.5 + i / 30.0, 90, 5, 130 - static_cast<float>(i) * 0.15f, 0));
  recording.other_cars.push_back(other);
  RecordedDriver driver;
  driver.kit = "player_story000_00";
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits(), &driver);
  CHECK(made.cars.size() == 1 && made.cars[0] != 0 && made.cars[0] != made.item);
  const Item* second = made.cars.empty() ? nullptr : Find(doc, made.cars[0]);
  CHECK(second && second->kind == ItemKind::Vehicle && second->kit == other.kit && second->name == "Dominator");
  CHECK(second && second->drives.size() == 1 && second->drives[0].start == static_cast<int>(14.5 * fps) && second->drives[0].name == made.name);
  CHECK(second && second->position[0] == 90 && second->position[2] == 130);
  const Item* you = Find(doc, made.driver);
  CHECK(you && you->rides == made.item && you->later_rides.size() == 1);
  if (you && you->later_rides.size() == 1 && second) {
    CHECK(you->later_rides[0].vehicle == second->id && you->later_rides[0].from == static_cast<int>(14.5 * fps) && you->later_rides[0].until == -1);
  }
  CHECK(RiderOn(doc.shot(), made.cars.empty() ? 0 : made.cars[0], 0) == made.driver);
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

// An actor on a vehicle's hood that a recording is made for plays the recording: it is off the hood (core/car_perch.h).
// Left on it, it stayed fastened there and its take never played; a drive left it both riding and on the hood.
void TestARecordingTakesAnActorOffAVehicle() {
  Document doc(GameFilm());
  const int car = doc.AddItem(ItemKind::Vehicle, "Banshee");
  const int you = doc.AddItem(ItemKind::Actor, "You");
  if (Item* made = doc.EditItem(you, "Kit")) made->kit = "player_story000_00";
  CHECK(PerchActor(&doc, you, car, "hood"));
  Recording walked;
  walked.seconds = 3.0;
  for (int i = 0; i <= 90; ++i) walked.body.push_back(At(20.0 + i / 30.0, 10 + static_cast<float>(i) * 0.05f, 2, 20, 1.0f));
  const Recorded take = AddRecordedWalk(&doc, you, "", "", "", walked, MeasuredGaits());
  const Item* actor = Find(doc, take.item);
  CHECK(take.item == you && actor && actor->walks.size() == 1);
  CHECK(actor && actor->perch == 0 && actor->perch_spot.empty());
  // Driven: in its seat, off the hood.
  CHECK(PerchActor(&doc, you, car, "roof"));
  RecordedDriver driver;
  driver.kit = "player_story000_00";
  driver.item = you;
  const Recorded drove = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", OnFootThenDriving(), MeasuredGaits(), &driver);
  actor = Find(doc, drove.driver);
  CHECK(drove.driver == you && actor && actor->rides == drove.item);
  CHECK(actor && actor->perch == 0 && actor->perch_spot.empty());
}

// Somebody a recording had on a seat may have it, whatever was counted in the cabin; by hand only those counted are given.
void TestARecordedSeatIsNeverRefused() {
  CHECK(MaySit(6, 6, true));    // the bed of a pickup
  CHECK(MaySit(2, 4, true));    // a car whose seats were counted on a slope
  CHECK(!MaySit(2, 4, false));
  CHECK(!MaySit(6, 6, false));
  CHECK(MaySit(0, 4, false));   // not counted yet
  CHECK(MaySit(4, 3, false));
}

void TestWhichRidesAreRecorded() {
  Document doc(GameFilm());
  const Stage stage = Set(&doc);
  CHECK(SeatActor(&doc, stage.bob, stage.car, 1));
  const auto is = [&](int actor) {
    const Item* who = Find(doc, actor);
    return who && RideIsRecorded(doc.shot(), *who, RidesOf(*who).front());
  };
  CHECK(!is(stage.bob));   // by hand
  // Beside somebody who drives it in a recording he is still there by hand.
  Recording recording;
  recording.seconds = 6;
  for (int i = 0; i <= 60; ++i) recording.car.push_back(At(2 + i * 0.05, 10, 0, -0.5f * static_cast<float>(i)));
  recording.car_from = 2;
  for (int i = 0; i <= 38; ++i) recording.body.push_back(At(i * 0.05, 14 - 0.1f * static_cast<float>(i), 0, 0));
  RecordedDriver you;
  you.kit = "player_story000_00";
  const Recorded drove = AddRecordedDrive(&doc, stage.car, "", "", "", recording, MeasuredGaits(), &you);
  CHECK(drove.item == stage.car && is(drove.driver) && !is(stage.bob));
  // The actor a take was recorded for is no stand-in: the walk to the car and the drive have one name.
  RecordedDriver ann;
  ann.item = stage.ann;
  ann.picked = true;
  const Recorded take = AddRecordedDrive(&doc, stage.van, "", "", "", recording, MeasuredGaits(), &ann);
  const Item* picked = Find(doc, take.driver);
  CHECK(take.driver == stage.ann && picked && !picked->stands_in && !picked->passing && is(stage.ann));
}

// The game is told, looked at, told again, and when it does not take them they are fastened where they sat.
void TestTheGameIsLookedAtUntilItHasThem() {
  using Do = SeatLook::Do;
  CHECK(SeatLook::MayBeRefused(6, 6) && SeatLook::MayBeRefused(1, 1) && SeatLook::MayBeRefused(0, 4) && SeatLook::MayBeRefused(8, 4));
  CHECK(!SeatLook::MayBeRefused(4, 3) && !SeatLook::MayBeRefused(0, 1) && !SeatLook::MayBeRefused(2, 0));
  SeatLook look;
  int told = 0, tick = 0;
  Do next = Do::Nothing;
  for (; tick < 100 && next != Do::Fasten; ++tick) {
    next = look.Tick(70, 6, false, false, false);
    told += next == Do::Tell ? 1 : 0;
  }
  CHECK(next == Do::Fasten && told == 1 && tick == SeatLook::kGiveUp);
  // The next time on that seat of such a vehicle at once.
  SeatLook later;
  CHECK(later.Tick(71, 6, false, false, true) == Do::Fasten);
  // One it took is left alone, and one it put out again is told onto it now and then, and fastened when that does not help.
  SeatLook sits;
  CHECK(sits.Tick(70, 6, false, false, false) == Do::Nothing);
  for (int i = 0; i < 200; ++i) CHECK(sits.Tick(70, 6, true, false, false) == Do::Nothing);
  told = 0;
  for (tick = 0, next = Do::Nothing; tick < 200 && next != Do::Fasten; ++tick) {
    next = sits.Tick(70, 6, false, false, false);
    told += next == Do::Tell ? 1 : 0;
  }
  CHECK(next == Do::Fasten && told == 2 && tick == 2 * SeatLook::kLooksEvery + 1);
  // Another vehicle begins anew.
  CHECK(sits.Tick(72, 6, false, false, false) == Do::Nothing);
  // While somebody else has the seat nobody is fastened onto their knees.
  SeatLook taken;
  for (int i = 0; i < 200; ++i) CHECK(taken.Tick(70, 6, false, true, false) != Do::Fasten);
}

int main() {
  TestTheCabinsSeatsAreThoseAsHighAsTheDrivers();
  TestARecordedSeatIsNeverRefused();
  TestWhichRidesAreRecorded();
  TestTheGameIsLookedAtUntilItHasThem();
  TestAnActorIsSeatedInAVehicleOfTheFilm();
  TestASeatHasOneActor();
  TestWhoTakesASeatTakesItFromAll();
  TestALongerRideTakesTheTimeOfTheOther();
  TestASeatIsTakenForATime();
  TestWhoMadeRoomIsSaid();
  TestHeRidesFromAFrame();
  TestHeGetsOutAtAFrame();
  TestAFreezeKeepsHimInHisSeat();
  TestASavedFilmKeepsWhenHeGetsOut();
  TestHeGetsOutBesideHisDoor();
  TestHisWalksGoOnFromTheDoor();
  TestHeIsSeenToGetOutBesideTheVehicleOnly();
  TestARemovedVehicleLeavesItsRidersOnFoot();
  TestSeatsHaveNames();
  TestASavedFilmKeepsTheSeats();
  TestARecordedDriveHasItsDriver();
  TestAnActorsTakeDrivenIsTheDrive();
  TestARecordedDriverGetsOut();
  TestStandingBeforeGettingInIsNoWalk();
  TestTheRecordingTakesTheWheel();
  TestADriveWithoutADriver();
  TestHeRidesAgain();
  TestBadLaterRidesAreLeftOut();
  TestRemovingAVehicleKeepsTheOtherRides();
  TestAWalkAfterAVehicleThatIsGoneStaysInPlace();
  TestACarByHandLeavesTheOwnPlaces("Recording 2");
  TestACarByHandLeavesTheOwnPlaces("Recording 1");
  TestAnOldFilmsOwnPlacesStay();
  TestARecordingGetsBackIn();
  TestARecordingTakesAnotherVehicle();
  TestARecordingTakesAnActorOffAVehicle();
  return test::Finish("ride_tests");
}
