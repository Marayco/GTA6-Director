#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/camera_track.h"
#include "core/drive_plan.h"
#include "core/far_steps.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/gunplay.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/trim.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

BodySample At(double seconds, float x, float y, float z, float heading = 0, float pitch = 0, float roll = 0) {
  BodySample sample;
  sample.seconds = seconds;
  sample.place = {x, y, z};
  sample.heading = heading;
  sample.pitch = pitch;
  sample.roll = roll;
  return sample;
}

// A drive of `seconds`: it stands a second, then goes along -z at 10 m/s, sampled 30 times a second, the
// clock beginning at any number.
Recording ADrive(double seconds, double clock = 500.0) {
  Recording recording;
  recording.seconds = seconds;
  for (int i = 0; i <= static_cast<int>(seconds * 30); ++i) {
    const double t = i / 30.0;
    const float gone = t < 1 ? 0.0f : static_cast<float>((t - 1) * 10);
    recording.car.push_back(At(clock + t, 100, 5, 200 - gone, 0, t < 1 ? 0.0f : 0.02f, 0));
  }
  return recording;
}

Recording AWalk(double seconds) {
  Recording recording;
  recording.seconds = seconds;
  for (int i = 0; i <= static_cast<int>(seconds * 30); ++i) {
    const double t = i / 30.0;
    recording.body.push_back(At(9.0 + t, 10 + static_cast<float>(t) * 1.5f, 2, 20, 1.0f));
  }
  return recording;
}

const Item* Find(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

int Cameras(const Document& doc) {
  int count = 0;
  for (const Item& item : doc.shot().items) count += item.kind == ItemKind::Camera ? 1 : 0;
  return count;
}

void TestTheFilmIsAsLongAsTheRecording() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  CHECK(doc.shot().length != 20 * fps);
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(20.0), MeasuredGaits());
  CHECK(made.item > 0 && made.frames == 20 * fps);
  CHECK(doc.shot().length == 20 * fps);
  CHECK(doc.playhead() == 0 && !doc.playing());
  // A shorter one after it on the same vehicle: the film is that long then.
  const Recorded again = AddRecordedDrive(&doc, made.item, "", "", "", ADrive(8.0), MeasuredGaits());
  CHECK(again.item == made.item && doc.shot().length == 8 * fps);
}

// A recording is not a row of keys: no camera is made, no item gets a key, and the
// recording is one drive on the vehicle's row.
void TestARecordingIsOneBarAndNoKeys() {
  Document doc(GameFilm());
  const int cameras = Cameras(doc);
  const size_t items = doc.shot().items.size();
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(12.0), MeasuredGaits());
  CHECK(doc.shot().items.size() == items + 1 && Cameras(doc) == cameras);
  const Item* car = Find(doc, made.item);
  CHECK(car && car->kind == ItemKind::Vehicle && car->kit == "Vehicles/Sports/banshee/Banshee" && car->name == "Banshee");
  CHECK(car && car->keys.empty() && car->views.empty());
  CHECK(car && car->drives.size() == 1 && car->drives[0].start == 0 && car->drives[0].name == "Recording 1");
  CHECK(made.name == "Recording 1" && made.start == 0);
  const std::vector<DriveBlock> blocks = car ? DriveBlocks(*car, doc.film().fps) : std::vector<DriveBlock>();
  CHECK(blocks.size() == 1 && blocks[0].start == 0 && blocks[0].frames == 12 * doc.film().fps);
  // One undo step takes all of it back, and it is named for the recording (the lab said "Add vehicle").
  const int length = GameFilm().shots[0].length;
  CHECK(doc.UndoLabel() == "Record");
  CHECK(doc.Undo());
  CHECK(doc.shot().items.size() == items && doc.shot().length == length && !doc.CanUndo());
}

// The vehicle stands where the drive began, and the film has it where the person drove it at each moment,
// rising and leaning as it did.
void TestTheVehicleGoesWhereThePersonDroveIt() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(6.0), MeasuredGaits());
  const Item* car = Find(doc, made.item);
  CHECK(car && car->position[0] == 100 && car->position[1] == 5 && car->position[2] == 200 && car->heading == 0);
  DriveBakery bakery;
  const std::shared_ptr<const DriveTracks> tracks = bakery.Get(doc, DriveWorld());
  const std::shared_ptr<const DriveTrack> track = TrackOf(*tracks, made.item);
  CHECK(track != nullptr);
  if (!track) return;
  const VehiclePose standing = TrackAt(*track, 0.5 * fps);
  CHECK(std::fabs(standing.position[2] - 200) < 0.01f && standing.pitch == 0);
  const VehiclePose going = TrackAt(*track, 3.0 * fps);
  CHECK(std::fabs(going.position[0] - 100) < 0.01f && std::fabs(going.position[2] - 180) < 0.05f);
  CHECK(std::fabs(going.position[1] - (5 + kVehicleRest)) < 0.01f);
  CHECK(std::fabs(going.pitch - 0.02f) < 1e-4f && going.bank == 0);
  float velocity[3] = {}, spin[3] = {};
  TrackMotion(*track, 3.0 * fps, fps, velocity, spin);
  CHECK(std::fabs(velocity[2] + 10) < 0.2f && std::fabs(velocity[0]) < 0.05f);
  const VehiclePose ended = TrackAt(*track, 6.0 * fps);
  CHECK(std::fabs(ended.position[2] - 150) < 0.05f);
}

// A drive that began some way into the recording (the person got in then) begins there on the timeline;
// the film is still as long as the whole recording.
void TestADriveBegunLaterStartsLater() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(5.0);
  recording.seconds = 9.0;
  recording.car_from = 4.0;
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
  const Item* car = Find(doc, made.item);
  CHECK(made.start == 4 * fps && car && car->drives.size() == 1 && car->drives[0].start == 4 * fps);
  CHECK(doc.shot().length == 9 * fps);
}

// The first sample comes a tick or two after the recording's clock began (in the game: 0.03 s, and the bar
// began at frame 2 with a gap before it, 2026-12-16). Such a drive begins the film.
void TestADriveBegunWithTheRecordingStartsTheFilm() {
  Document doc(GameFilm());
  Recording recording = ADrive(5.0);
  recording.car_from = 0.04;
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
  const Item* car = Find(doc, made.item);
  CHECK(made.start == 0 && car && car->drives.size() == 1 && car->drives[0].start == 0);
}

// Fails if such a drive is ahead of the recording all through the film by as much as it was seen late: the person's own vehicle, the
// next one they were in, whoever is in it, and their walk before it.
void TestWhatWasSeenALittleLateIsInTime() {
  for (const double from : {0.0, 0.1, 0.2, 0.3}) {
    Recording recording;
    recording.seconds = 6;
    recording.car_from = from;
    recording.other_cars.resize(1);
    recording.other_cars[0].kit = "Vehicles/Sedans/allander/Allander";
    recording.other_cars[0].title = "Allander";
    for (int i = 0; from + i / 30.0 <= 6; ++i) {
      const double t = from + i / 30.0;
      recording.car.push_back(At(50 + t, 100, 5, 200 - static_cast<float>(t) * 20));
      recording.other_cars[0].samples.push_back(At(50 + t, 300, 5, 200 - static_cast<float>(t) * 20));
      recording.seats.push_back({50 + t, -1, 0});
    }
    recording.car_doors = {{50 + from, {}}, {52, {}}, {52.1, {}}};
    recording.car_doors.back().doors.open[1] = 100;
    recording.car_blown = 54.5;
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    RecordedDriver driver;
    driver.kit = "player_story000_00";
    const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits(), &driver);
    CHECK(made.cars.size() == 1 && doc.shot().length == 6 * fps);
    const DriveTracks tracks = BakeDrives(doc.shot().items, fps, DriveWorld{});
    for (const int id : {made.item, made.cars.empty() ? 0 : made.cars[0]}) {
      const Item* car = Find(doc, id);
      const std::shared_ptr<const DriveTrack> track = TrackOf(tracks, id);
      CHECK(car && car->drives.size() == 1 && car->drives[0].start == (from < 0.25 ? 0 : static_cast<int>(std::lround(from * fps))) && track);
      if (!car || car->drives.empty() || !track) continue;
      for (const double second : {0.0, 0.1, 0.35, 1.0, 3.35, 5.9}) {
        if (from > 0.25 && second < from) continue;
        CHECK(std::fabs(TrackAt(*track, second * fps).position[2] - (200 - 20 * second)) < 0.03);
      }
      if (id != made.item) continue;
      CHECK(car->cues.size() == 1 && car->cues[0].frame == static_cast<int>(std::lround(4.5 * fps)));
      CHECK(DoorsAt(track->doors, 1.99f).AllShut() && DoorsAt(track->doors, 2.11f).open[1] == 100);
    }
    const Item* you = Find(doc, made.driver);
    CHECK(you && you->rides == made.item && you->rides_from == (from < 0.25 ? 0 : static_cast<int>(std::lround(from * fps))));
  }
  // One the game put elsewhere right after the first look at it has no speed to go back by: it was there before that too.
  Recording put;
  put.seconds = 6;
  put.car_from = 0.2;
  for (int i = 0; i <= 170; ++i) put.car.push_back(At(50.2 + i / 30.0, 100, 5, i == 0 ? 900.0f : 200 - static_cast<float>(i)));
  Document put_there(GameFilm());
  const Recorded its = AddRecordedDrive(&put_there, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", put, MeasuredGaits());
  const std::shared_ptr<const DriveTrack> leaps = TrackOf(BakeDrives(put_there.shot().items, 60, DriveWorld{}), its.item);
  CHECK(leaps && std::fabs(TrackAt(*leaps, 0).position[2] - 900) < 0.01 && std::fabs(TrackAt(*leaps, 72).position[2] - 170) < 0.03);
  // At the wheel for two ticks they are on foot, first seen so a tenth of a second in: their walk is in time too.
  Recording recording;
  recording.seconds = 6;
  for (int i = 0; i <= 180; ++i) {
    const double t = i / 30.0;
    if (i < 3) recording.seats.push_back({50 + t, -1, 0});
    else recording.body.push_back(At(50 + t, 100 + static_cast<float>(t) * 3, 5, 210));
    recording.car.push_back(At(50 + t, 100, 5, 200));
  }
  recording.movement = "0123456789abcdef";
  recording.movement_track = 0;
  recording.movement_from = 49;
  Document doc(GameFilm());
  RecordedDriver driver;
  driver.kit = "player_story000_00";
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits(), &driver);
  const Item* you = Find(doc, made.driver);
  CHECK(you && you->walks.size() == 1 && you->walks[0].start == 0);
  if (!you || you->walks.empty()) return;
  for (const double second : {0.0, 0.1, 1.0, 5.5}) CHECK(std::fabs(StandOf(*you, second * 60, 60, MeasuredGaits()).position[0] - (100 + 3 * second)) < 0.03);
  CHECK(std::fabs(you->walks[0].body.from - 1) < 1e-4f);
}

// A vehicle recorded from a slope stands on it nose up before its drive sets off, as it stood when the
// recording began: level at the mark it would tip over at the drive's first frame.
void TestAVehicleStandsAsItStoodBeforeItsDrive() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording;
  recording.seconds = 8.0;
  recording.car_from = 3.0;
  for (int i = 0; i <= 150; ++i) {
    const double t = i / 30.0;
    recording.car.push_back(At(70 + t, 100, 5, 200 - static_cast<float>(t) * 8, 0, 0.2f, -0.05f));
  }
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
  CHECK(made.start == 3 * fps);
  DriveBakery bakery;
  const std::shared_ptr<const DriveTracks> tracks = bakery.Get(doc, DriveWorld());
  const std::shared_ptr<const DriveTrack> track = TrackOf(*tracks, made.item);
  CHECK(track != nullptr);
  if (!track) return;
  const VehiclePose before = TrackAt(*track, fps);
  const VehiclePose first = TrackAt(*track, made.start);
  CHECK(std::fabs(before.pitch - 0.2f) < 1e-3f && std::fabs(before.bank + 0.05f) < 1e-3f);
  CHECK(std::fabs(first.pitch - before.pitch) < 1e-3f && std::fabs(first.bank - before.bank) < 1e-3f);
  for (int i = 0; i < 4; ++i) CHECK(std::fabs(before.rotation[i] - first.rotation[i]) < 1e-3f);
}

// On foot all along: an actor in the person's place walks the recording, one bar, and the film is as long.
void TestARecordingOnFootIsAnActorsWalk() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const int cameras = Cameras(doc);
  CHECK(!IsRecordedDrive(AWalk(7.0)) && IsRecordedDrive(ADrive(7.0)));
  Recording walked = AWalk(7.0);
  walked.outfit = 12;
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", walked, MeasuredGaits());
  const Item* you = Find(doc, made.item);
  // It wears what the person's character wore.
  CHECK(you && you->outfit == 12);
  CHECK(you && you->kind == ItemKind::Actor && you->name == "You" && you->kit == "player_story000_00" && you->detail == "Lucia");
  CHECK(you && you->marked && you->faced && you->position[0] == 10 && std::fabs(you->heading - 57.29578f) < 1e-3f);
  CHECK(you && you->walks.size() == 1 && you->walks[0].start == 0 && you->walks[0].name == "Recording 1" && IsTake(you->walks[0]));
  CHECK(you && you->keys.empty() && Cameras(doc) == cameras);
  CHECK(doc.shot().length == 7 * fps);
  // Recorded again, the same actor has the new one and only that.
  const Recorded again = AddRecordedWalk(&doc, made.item, "", "", "", AWalk(3.0), MeasuredGaits());
  const Item* same = Find(doc, again.item);
  CHECK(again.item == made.item && same && same->walks.size() == 1 && same->walks[0].name == "Recording 2");
  CHECK(doc.shot().length == 3 * fps);
}

// They come into the film in the clothes, and the vehicles in the paint, the recording saw. What the film knows already of a
// vehicle of its own stays: the game does not say all of it.
void TestARecordingBringsClothesAndPaint() {
  Document doc(GameFilm());
  const std::vector<DressPiece> shirt = {DressPiece{0x11u, kDefaultPack}, DressPiece{0x12u, kDefaultPack}};
  const std::vector<DressPiece> suit = {DressPiece{0x21u, kDefaultPack}};
  const std::vector<VehiclePart> red = {{1, 2}, {3, 4}}, blue = {{1, 5}};
  Recording walked = AWalk(7.0);
  walked.outfit = 12;
  walked.dress = shirt;
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", walked, MeasuredGaits());
  CHECK(Find(doc, made.item) && Find(doc, made.item)->dress == shirt && Find(doc, made.item)->undress.empty());
  if (Item* edit = doc.EditItem(made.item, "x")) edit->undress = {0x99u};   // learnt of the look under them
  // Recorded again in other clothes; and with nothing read, they and the outfit stay.
  walked.dress = suit;
  AddRecordedWalk(&doc, made.item, "", "", "", walked, MeasuredGaits());
  CHECK(Find(doc, made.item)->dress == suit && Find(doc, made.item)->undress.empty());
  AddRecordedWalk(&doc, made.item, "", "", "", AWalk(3.0), MeasuredGaits());
  CHECK(Find(doc, made.item)->dress == suit && Find(doc, made.item)->outfit == 12);
  // The vehicle and who drives it.
  Recording drive = ADrive(9.0);
  drive.car_parts = red;
  drive.dress = suit;
  RecordedDriver driver;
  driver.kit = "player_story000_01";
  driver.name = "Jason";
  const Recorded drove = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", drive, MeasuredGaits(), &driver);
  CHECK(Find(doc, drove.item) && Find(doc, drove.item)->parts == red);
  CHECK(Find(doc, drove.driver) && Find(doc, drove.driver)->dress == suit);
  drive.car_parts = blue;
  AddRecordedDrive(&doc, drove.item, "", "", "", drive, MeasuredGaits(), &driver);
  CHECK(Find(doc, drove.item)->parts == red);
}

// What they changed into comes into the film with them, whichever way they came in: the one the recording is of on foot and at the
// wheel, and those around them. Recorded again it is that recording's; and a C Actor, and one picked for a take, have their own.
void TestARecordingBringsWhatTheyChangedInto() {
  Document doc(GameFilm());
  const double fps = doc.film().fps;
  const std::vector<DressPiece> shirt = {DressPiece{0x11u}}, suit = {DressPiece{0x21u}};
  std::vector<DressSet> sets(1);
  sets[0].dress = suit;
  sets[0].outfit = 6;
  const std::vector<DressTime> times = {{0, 1}, {4.25, 0}};
  const auto changes = [&](int id) {
    const Item* item = Find(doc, id);
    return item && item->dress == shirt && item->dress_sets.size() == 1 && item->dress_sets[0].dress == suit && item->dress_sets[0].outfit == 6 &&
           item->dress_at.size() == 2 && item->dress_at[0].frame == 0 && item->dress_at[0].set == 1 && item->dress_at[1].frame == 4.25 * fps &&
           item->dress_at[1].set == 0;
  };
  const auto none = [&](int id) {
    const Item* item = Find(doc, id);
    return item && item->dress_sets.empty() && item->dress_at.empty();
  };
  Recording walked = AWalk(7.0);
  walked.dress = shirt;
  walked.dress_sets = sets;
  walked.dress_at = times;
  OtherTrack friend_of;
  friend_of.key = 1;
  friend_of.kit = "player_story000_01";
  friend_of.name = "Jason";
  friend_of.with = true;
  friend_of.dress = shirt;
  friend_of.dress_sets = sets;
  friend_of.dress_at = times;
  for (int i = 0; i <= 6 * 30; ++i) friend_of.samples.push_back({At(i / 30.0, 12, 2, 20)});
  walked.others = {friend_of};
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", walked, MeasuredGaits());
  CHECK(changes(made.item) && changes(made.Of(1)));
  // The film as it is saved has it too, and one recorded over it without a change has none.
  Film saved;
  std::string why;
  CHECK(FilmFromText(FilmToText(doc.film()), &saved, &why) && FilmToText(saved) == FilmToText(doc.film()));
  AddRecordedWalk(&doc, made.item, "", "", "", AWalk(3.0), MeasuredGaits());
  CHECK(none(made.item) && Find(doc, made.item)->dress == shirt);

  Recording drive = ADrive(9.0);
  drive.dress = shirt;
  drive.dress_sets = sets;
  drive.dress_at = times;
  RecordedDriver driver;
  driver.kit = "player_story000_01";
  driver.name = "Jason";
  const Recorded drove = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", drive, MeasuredGaits(), &driver);
  CHECK(changes(drove.driver));
  // One who changed in an earlier recording is picked for this drive: they are in their own clothes, all along.
  RecordedDriver picked;
  picked.item = drove.driver;
  picked.picked = true;
  AddRecordedDrive(&doc, drove.item, "", "", "", drive, MeasuredGaits(), &picked);
  CHECK(none(picked.item) && Find(doc, picked.item)->dress == shirt);

  const int store = doc.AddItem(ItemKind::Actor, "C Actor 1");
  if (Item* edit = doc.EditItem(store, "Add C Actor")) edit->custom = true;
  AddRecordedWalk(&doc, store, "", "", "", walked, MeasuredGaits());
  CHECK(none(store));
}

// Everybody comes in the look of their model they were seen in, under their clothes; who was not read has none, for the film to
// choose. One that was chosen stays: by the World page, or for the actor already in the film.
void TestARecordingBringsTheLooksTheyWereIn() {
  Document doc(GameFilm());
  Recording walked = AWalk(7.0);
  walked.seen_outfit = 4;
  const auto someone = [&](int key, int outfit) {
    OtherTrack track;
    track.key = key;
    track.kit = "s_m_y_cop_01";
    track.name = "Officer " + std::to_string(key);
    track.outfit = outfit;
    for (int i = 0; i <= 6 * 30; ++i) track.samples.push_back({At(i / 30.0, static_cast<float>(key), 2, 20)});
    walked.others.push_back(track);
  };
  someone(1, 8);
  someone(2, 8);
  someone(3, 0);
  OtherTrack car;
  car.vehicle = true;
  car.key = 4;
  car.kit = car.name = "Car";
  car.driver_kit = "driver";
  car.driver_outfit = 5;
  for (int i = 0; i <= 6 * 30; ++i) car.samples.push_back({At(i / 30.0, 30, 2, 20 + static_cast<float>(i) * 0.3f)});
  walked.others.push_back(car);
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", walked, MeasuredGaits());
  const auto look = [](const Document& film, int id) {
    const Item* item = Find(film, id);
    return item ? item->outfit : -1;
  };
  CHECK(look(doc, made.item) == 4);
  CHECK(look(doc, made.Of(1)) == 8 && look(doc, made.Of(2)) == 8 && look(doc, made.Of(3)) == 0);
  int driver = 0;
  for (const Item& item : doc.shot().items) {
    if (item.kind == ItemKind::Actor && item.rides != 0 && item.rides == made.Of(4)) driver = item.id;
  }
  CHECK(driver != 0 && look(doc, driver) == 5);
  // In the film as it is saved, where an actor's outfit was all along.
  Film saved;
  std::string why;
  CHECK(FilmFromText(FilmToText(doc.film()), &saved, &why));
  const Document opened(saved);
  CHECK(look(opened, made.item) == 4 && look(opened, made.Of(1)) == 8 && look(opened, driver) == 5);

  // Recorded again in another look: the actor has that; and the World page's wish goes before both, for that recording. One
  // chosen for the actor by hand stays.
  Recording again = AWalk(3.0);
  again.seen_outfit = 7;
  AddRecordedWalk(&doc, made.item, "", "", "", again, MeasuredGaits());
  CHECK(look(doc, made.item) == 7);
  again.outfit = 12;
  AddRecordedWalk(&doc, made.item, "", "", "", again, MeasuredGaits());
  CHECK(look(doc, made.item) == 12);
  again.outfit = 0;
  AddRecordedWalk(&doc, made.item, "", "", "", again, MeasuredGaits());
  CHECK(look(doc, made.item) == 7);
  if (Item* edit = doc.EditItem(made.item, "test")) edit->outfit = 3;
  again.seen_outfit = 9;
  AddRecordedWalk(&doc, made.item, "", "", "", again, MeasuredGaits());
  CHECK(look(doc, made.item) == 3);
  // At the wheel the same; and a take recorded for an actor is that actor's, whatever the character was in.
  Document drives(GameFilm());
  Recording drive = ADrive(9.0);
  drive.seen_outfit = 4;
  RecordedDriver jason;
  jason.kit = "player_story000_01";
  jason.name = "Jason";
  const Recorded drove = AddRecordedDrive(&drives, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", drive, MeasuredGaits(), &jason);
  CHECK(look(drives, drove.driver) == 4);
  RecordedDriver picked;
  picked.item = drives.AddItem(ItemKind::Actor, "Officer");
  picked.picked = true;
  if (Item* edit = drives.EditItem(picked.item, "x")) edit->kit = "s_m_y_cop_01";
  AddRecordedDrive(&drives, drove.item, "", "", "", drive, MeasuredGaits(), &picked);
  CHECK(look(drives, picked.item) == 0);
}

// A C Actor's look is its person, chosen in the store (core/dress.h): an actor's take recorded as it keeps that look
// and its clothes, whatever the person's character wore.
void TestARecordingKeepsACActorsPerson() {
  Document doc(GameFilm());
  const int item = doc.AddItem(ItemKind::Actor, "C Actor 1");
  if (Item* made = doc.EditItem(item, "Add C Actor")) {
    made->kit = "a_m_y_aa_hiphop_casual_mixed_mid_00";
    made->custom = true;
    made->outfit = 3;
    made->dress = {DressPiece{0x1A2B3C4Du, kDefaultPack}};
    made->undress = {0x0BADF00Du};
  }
  Recording walked = AWalk(4.0);
  walked.outfit = 12;
  walked.seen_outfit = 4;
  const Recorded take = AddRecordedWalk(&doc, item, "", "", "", walked, MeasuredGaits());
  const Item* actor = Find(doc, take.item);
  CHECK(take.item == item && actor && actor->walks.size() == 1);
  CHECK(actor && actor->custom && actor->outfit == 3);
  CHECK(actor && actor->dress.size() == 1 && actor->dress[0].item == 0x1A2B3C4Du && actor->undress.size() == 1);
  // Nor is one without an outfit put in the look the character was seen in.
  if (Item* edit = doc.EditItem(item, "test")) edit->outfit = 0;
  AddRecordedWalk(&doc, item, "", "", "", walked, MeasuredGaits());
  CHECK(Find(doc, item) && Find(doc, item)->outfit == 0);
}

// Another item's recording that runs longer keeps the film that long: recording a second car does not cut
// the first one's drive short.
void TestAnEarlierRecordingIsNotCutShort() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Recorded first = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(15.0), MeasuredGaits());
  const Recorded second = AddRecordedDrive(&doc, 0, "Vehicles/Sports/growler/Growler", "Growler", "", ADrive(6.0), MeasuredGaits());
  CHECK(first.item != second.item && second.name == "Recording 2");
  CHECK(doc.shot().length == 15 * fps);
  CHECK(LengthAfterRecording(doc.shot(), second.item, 6 * fps, fps, MeasuredGaits()) == 15 * fps);
  CHECK(LengthAfterRecording(doc.shot(), first.item, 4 * fps, fps, MeasuredGaits()) == 6 * fps);
}

// A take of five seconds in which an actor of the film drives, in a film of 1200 frames whose camera has keys up to 1100: the film
// stays as long as it is, and the take and what it replaces are one step. Fails if the film is as long as the take, as with a
// recording of the person's own, which still makes it so.
void TestADrivenTakeLeavesTheFilmItsLength() {
  for (const bool picked : {true, false}) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    doc.EditShot("Length")->length = 1200;
    int camera = 0;
    for (const Item& item : doc.shot().items) camera = item.kind == ItemKind::Camera ? item.id : camera;
    CHECK(doc.KeyCamera(camera, CameraView{}));
    doc.SetPlayhead(1100);
    CHECK(doc.KeyCamera(camera, CameraView{}));
    const int actor = doc.AddItem(ItemKind::Actor, "Ann");
    doc.EditItem(actor, "Kit")->kit = "s_m_y_cop_01";
    CHECK(DrivenTakeText(*Find(doc, actor), 0).empty());
    const std::string said = "The drive begins with the film: what Ann did before is replaced. Ctrl+Z brings it back.";
    CHECK(DrivenTakeText(*Find(doc, actor), 600) == said);
    AddRecordedWalk(&doc, actor, "s_m_y_cop_01", "Ann", "", AWalk(2.0), MeasuredGaits());
    CHECK(DrivenTakeText(*Find(doc, actor), 0) == said);
    doc.EditShot("Length")->length = 1200;
    const std::string before = FilmToText(doc.film());
    doc.EndGesture();
    RecordedDriver driver;
    driver.item = actor;
    driver.kit = "s_m_y_cop_01";
    driver.picked = picked;
    const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(5.0), MeasuredGaits(), &driver);
    CHECK(made.driver == actor && Find(doc, actor)->walks.empty() && Find(doc, actor)->rides == made.item);
    CHECK(DrivenTakeText(*Find(doc, actor), 0) == said);
    CHECK(doc.shot().length == (picked ? 1200 : 5 * fps) && Find(doc, camera)->keys == std::vector<int>({0, 1100}));
    CHECK(doc.Undo() && FilmToText(doc.film()) == before);
    // A take longer than the film makes it longer.
    AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(25.0), MeasuredGaits(), &driver);
    CHECK(doc.shot().length == 25 * fps);
  }
}

// A film that freezes the scene for three seconds is so much longer than the takes in it, and the view of a recording made into it
// shows each moment when the film does. Fails if the takes' end is taken for the film's: their last three seconds fell off it.
void TestTheFilmIsLongerWhereItFreezes() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Recorded first = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(15.0), MeasuredGaits());
  doc.EditShot("Freeze scene")->FreezeSpan(5 * fps, 8 * fps);
  CHECK(doc.shot().length == 18 * fps);
  Recording walked = AWalk(9.0);
  for (int i = 0; i <= 270; ++i) {
    PlayedView seen;
    seen.frame = i / 30.0;
    seen.position[0] = static_cast<float>(i) / 30.0f;
    walked.views.push_back(seen);
  }
  const Recorded second = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", walked, MeasuredGaits());
  CHECK(doc.shot().length == 18 * fps);
  CHECK(LengthAfterRecording(doc.shot(), first.item, 4 * fps, fps, MeasuredGaits()) == 12 * fps);
  CHECK(LengthAfterRecording(doc.shot(), first.item, 15 * fps, fps, MeasuredGaits()) == 18 * fps);
  const Item* view = Find(doc, second.player_view);
  CHECK(view && view->played.size() == 271);
  for (const PlayedView& seen : view->played) CHECK(std::fabs(doc.shot().SceneAt(seen.frame) - seen.position[0] * fps) < 0.01);
  // One that ends before the freeze has nothing of it.
  Document other(GameFilm());
  other.EditShot("Freeze scene")->FreezeSpan(5 * fps, 8 * fps);
  AddRecordedWalk(&other, 0, "player_story000_00", "You", "Lucia", AWalk(4.0), MeasuredGaits());
  CHECK(other.shot().length == 4 * fps);
}

void TestARecordingWithNothingInItChangesNothing() {
  Document doc(GameFilm());
  const size_t items = doc.shot().items.size();
  Recording empty;
  empty.seconds = 5;
  CHECK(AddRecordedDrive(&doc, 0, "k", "t", "", empty, MeasuredGaits()).item == 0);
  CHECK(AddRecordedWalk(&doc, 0, "k", "n", "", empty, MeasuredGaits()).item == 0);
  CHECK(doc.shot().items.size() == items && !doc.CanUndo());
  CHECK(RecordingFrames(0, 60) == 2 && RecordingFrames(1.0, 60) == 60 && RecordingFrames(1.004, 60) == 61);
}

// The tilt of a recorded drive is kept by a saved film; a walk's take stays five numbers a key.
void TestASavedFilmKeepsTheDrive() {
  Document doc(GameFilm());
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(4.0), MeasuredGaits());
  const Recorded walk = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", AWalk(4.0), MeasuredGaits());
  const std::string text = FilmToText(doc.film());
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error));
  const Item* car = nullptr;
  const Item* you = nullptr;
  for (const Item& item : read.shots[0].items) {
    if (item.id == made.item) car = &item;
    if (item.id == walk.item) you = &item;
  }
  const Item* was = Find(doc, made.item);
  CHECK(car && was && car->drives.size() == 1 && car->drives[0].take.size() == was->drives[0].take.size());
  CHECK(car && car->drives[0].name == "Recording 1" && std::fabs(car->drives[0].take.back().pitch - 0.02f) < 1e-5f);
  CHECK(you && you->walks.size() == 1 && you->walks[0].take.back().pitch == 0);
}

// A flight of the police's helicopter comes out of the film as the Maverick's of the same samples does: it flies, its rotors turn as
// they turned, it leans and pitches as it did, and the ground under it is nobody's business. A way of the coast guard's boat as the
// Dinghy's. The list has both among the police's cars: fails when they go as cars.
void TestThePolicesHelicopterFliesAsAnyOther() {
  constexpr float kLean = 0.5235988f;   // 30 degrees
  Recording flight;
  flight.seconds = 6;
  for (int i = 0; i <= 180; ++i) {
    const double t = i / 30.0;
    const float gone = t < 2 ? 0.0f : static_cast<float>((t - 2) * 20);
    flight.car.push_back(At(70 + t, 100, t < 1 ? 5.0f : 5 + static_cast<float>(t - 1) * 8, 200 - gone, 0, t < 2 ? 0.0f : -kLean, t < 3 ? 0.0f : kLean));
    flight.car.back().rotor = t < 1 ? 0.4f : 1.0f;
  }
  const auto played = [](const std::string& kit, const Recording& recording, Item* read) {
    Document doc(GameFilm());
    const Recorded made = AddRecordedDrive(&doc, 0, kit, "It", "", recording, MeasuredGaits());
    Film saved;
    std::string why;
    CHECK(FilmFromText(FilmToText(doc.film()), &saved, &why));
    for (const Item& item : saved.shots.front().items) {
      if (item.id == made.item) *read = item;
    }
    CHECK(read->kit == kit && read->drives.size() == 1 && !read->drives[0].as_a_car);
    CHECK(ProfilesWanted(saved.shots.front().items, saved.fps, DriveWorld()).empty());
    return TrackOf(BakeDrives(saved.shots.front().items, saved.fps, DriveWorld()), made.item);
  };
  const auto same = [](const DriveTrack& a, const DriveTrack& b) {
    if (a.poses.size() != b.poses.size() || a.flies != b.flies) return false;
    for (size_t i = 0; i < a.poses.size(); ++i) {
      const double frame = static_cast<double>(i);
      if (a.poses[i].heading != b.poses[i].heading || a.poses[i].pitch != b.poses[i].pitch || a.poses[i].bank != b.poses[i].bank) return false;
      for (int k = 0; k < 3; ++k) {
        if (a.poses[i].position[k] != b.poses[i].position[k]) return false;
      }
      if (a.RotorSpeed(frame) != b.RotorSpeed(frame)) return false;
    }
    return true;
  };
  Item maverick, police;
  const auto any = played("Vehicles/Helicopters/maverick/Maverick", flight, &maverick);
  const auto track = played("Vehicles/Emergency & Military/polmav/Police Maverick", flight, &police);
  CHECK(any && track && same(*any, *track) && track->flies);
  if (track) {
    const double fps = track->fps;
    CHECK(std::fabs(track->RotorSpeed(0.5 * fps) - 0.4f) < 1e-3f && track->RotorSpeed(3 * fps) == 1.0f);
    const VehiclePose pose = TrackAt(*track, 4.5 * fps);
    CHECK(std::fabs(pose.pitch + kLean) < 1e-3f && std::fabs(pose.bank - kLean) < 1e-3f);
    CHECK(std::fabs(pose.position[1] - (5 + 3.5f * 8 + kVehicleRest)) < 0.02f);
    CHECK(MoverOf(police.kit) == MoverOf(maverick.kit));
  }
  Item dinghy, garda;
  const auto swims = played("Vehicles/Boats/dinghy/Como", ADrive(4.0), &dinghy);
  const auto guards = played("Vehicles/Emergency & Military/coastguard/Garda", ADrive(4.0), &garda);
  CHECK(swims && guards && same(*swims, *guards) && !guards->flies);
  CHECK(MoverOf(garda.kit) == VehicleMover::Water && MoverOf(dinghy.kit) == VehicleMover::Water);
  // The police's car drives.
  Item car;
  const auto drives = played("Vehicles/Coupes & Sedans/lowline/Lowline/Police/0x25A217E7", ADrive(4.0), &car);
  CHECK(drives && !drives->flies && drives->RotorSpeed(60) == -1 && MoverOf(car.kit) == VehicleMover::Ground);
}

// The person's jumps (IS_PED_JUMPING each tick): each jump the moment it began, on the take's clock. Fails if a
// jump is counted for every tick in it, one under way when the recording began counts, or a sample out of
// order makes one.
void TestJumpsAreWhereTheyBegan() {
  Recording walked = AWalk(7.0);
  for (BodySample& sample : walked.body) {
    const double t = sample.seconds - 9.0;
    sample.jumping = (t >= 2.0 - 1e-9 && t < 2.6) || (t >= 4.5 - 1e-9 && t < 5.1);
  }
  const std::vector<float> jumps = JumpsOfBody(walked.body);
  CHECK(jumps.size() == 2);
  if (jumps.size() == 2) CHECK(std::fabs(jumps[0] - 2.0f) < 1e-3f && std::fabs(jumps[1] - 4.5f) < 1e-3f);
  // A jump under way at the start is none; nor is a sample that goes back in time.
  std::vector<BodySample> begun = walked.body;
  for (size_t i = 0; i < 6; ++i) begun[i].jumping = true;
  CHECK(JumpsOfBody(begun).size() == 2);
  std::vector<BodySample> back = {At(1.0, 0, 0, 0), At(2.0, 1, 0, 0), At(1.5, 1, 0, 0), At(3.0, 2, 0, 0)};
  back[2].jumping = true;
  CHECK(JumpsOfBody(back).empty());
  CHECK(JumpsOfBody({}).empty());
}

// The film plays a jump when the playhead goes over its moment while playing; put there, or gone back, it
// plays none. Fails if a jump is played twice, or for a playhead moved by hand.
void TestAJumpIsPlayedWhenTheFilmGoesOverIt() {
  const std::vector<float> jumps = {1.0f, 2.0f};
  CHECK(JumpsPlayed(jumps, 0.95, 1.0) == 1);
  CHECK(JumpsPlayed(jumps, 1.0, 1.05) == 0);
  CHECK(JumpsPlayed(jumps, 0.6, 1.0) == 1);
  CHECK(JumpsPlayed(jumps, 1.5, 2.0) == 1);
  CHECK(JumpsPlayed(jumps, -1.0, 1.0) == 0);    // nothing played before
  CHECK(JumpsPlayed(jumps, 0.4, 1.1) == 0);     // leapt there
  CHECK(JumpsPlayed(jumps, 2.1, 1.9) == 0);     // went back
  CHECK(JumpsPlayed({}, 0.9, 1.1) == 0);
}

// A recording on foot keeps its jumps with its walk, and so does a saved film; a file's jumps out of the take
// or out of order are left out. Fails if the actor's walk loses the jumps, or a bad one is read.
void TestARecordedWalkKeepsItsJumps() {
  Document doc(GameFilm());
  Recording walked = AWalk(4.0);
  for (BodySample& sample : walked.body) {
    const double t = sample.seconds - 9.0;
    sample.jumping = t >= 1.5 - 1e-9 && t < 2.0;
  }
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", walked, MeasuredGaits());
  const Item* you = Find(doc, made.item);
  CHECK(you && you->walks.size() == 1 && you->walks[0].jumps.size() == 1);
  if (you && !you->walks.empty() && !you->walks[0].jumps.empty()) CHECK(std::fabs(you->walks[0].jumps[0] - 1.5f) < 1e-3f);
  Film film = doc.film();
  for (Item& item : film.shots[0].items) {
    if (item.id == made.item && !item.walks.empty()) item.walks[0].jumps = {-1.0f, 0.5f, 0.4f, 1.5f, 99.0f};
  }
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &read, &error));
  const Item* again = nullptr;
  for (const Item& item : read.shots[0].items) {
    if (item.id == made.item) again = &item;
  }
  CHECK(again && again->walks.size() == 1 && again->walks[0].jumps == std::vector<float>({0.5f, 1.5f}));
  // A take with no jumps writes none.
  CHECK(FilmToText(GameFilm()).find("jumps") == std::string::npos);
}

// A recorded drive's walks, before the person got in and after they got out, keep their jumps, each on its
// own walk's clock. Fails if a jump lands on the wrong walk or at the recording's time.
void TestADrivesWalksKeepTheirJumps() {
  Document doc(GameFilm());
  Recording recording = ADrive(6.0, 500.0);
  for (int k = 0; k < 90; ++k) {   // on foot for three seconds before the vehicle, a jump a second in
    BodySample sample = At(497.0 + k / 30.0, 90 + k * 0.05f, 5, 200);
    sample.jumping = k >= 30 && k < 45;
    recording.body.push_back(sample);
  }
  for (int k = 1; k <= 90; ++k) {   // and three after it, a jump at 507 s
    BodySample sample = At(506.0 + k / 30.0, 100 + k * 0.05f, 5, 140);
    sample.jumping = k >= 30 && k < 45;
    recording.body.push_back(sample);
  }
  recording.seconds = 12;
  RecordedDriver driver;
  driver.kit = "player_story000_00";
  driver.name = "You";
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits(), &driver);
  const Item* you = Find(doc, made.driver);
  CHECK(you && you->walks.size() == 2);
  if (you && you->walks.size() == 2) {
    CHECK(you->walks[0].jumps.size() == 1 && you->walks[1].jumps.size() == 1);
    if (!you->walks[0].jumps.empty()) CHECK(std::fabs(you->walks[0].jumps[0] - 1.0f) < 1e-3f);
    if (!you->walks[1].jumps.empty()) CHECK(std::fabs(you->walks[1].jumps[0] - (1.0f - 1.0f / 30.0f)) < 1e-3f);
  }
}

// The person jumps out at 10 m/s, and the vehicle's samples go on: it rolls out in the film, without them and with no
// wheels of its own any more. Fails when it stands from where they left it, or keeps them on their seat.
void TestAVehicleRollsOnWithoutItsDriver() {
  Document doc(GameFilm());
  Recording recording = ADrive(8.0);
  recording.seconds = 8;
  for (BodySample& sample : recording.car) {
    const double t = sample.seconds - 500;
    if (t <= 4) {
      recording.seats.push_back({sample.seconds, -1, 0});
      sample.wheels.valid = true;
      continue;
    }
    const double rolled = std::min(t - 4, 2.0);   // to a stand within two seconds
    sample.place[2] = 170 - static_cast<float>(10 * rolled - 2.5 * rolled * rolled);
    recording.body.push_back(At(sample.seconds, 100, 5, 170));
  }
  RecordedDriver driver;
  driver.kit = "player_story000_00";
  driver.name = "You";
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits(), &driver);
  const int fps = doc.film().fps;
  const auto track = TrackOf(BakeDrives(doc.shot().items, fps, DriveWorld()), made.item);
  CHECK(track != nullptr);
  if (!track) return;
  const auto at = [&](double seconds) { return TrackAt(*track, seconds * fps).position[2]; };
  CHECK(std::fabs(at(4) - 170) < 0.2f && std::fabs(at(5) - 162.5f) < 0.2f && std::fabs(at(6) - 160) < 0.2f && std::fabs(at(7.5) - 160) < 0.1f);
  CHECK(WheelAt(track->wheels, 3.5f).valid && !WheelAt(track->wheels, 5.0f).valid);
  const Item* you = Find(doc, made.driver);
  CHECK(you && std::abs(you->rides_until - 4 * fps) <= 2);
}

// Regression: minutes of recording were thrown away whole, because the vehicle the person sat in longest was one
// the director has no entry for. It is left out, and the others stay.
void TestAVehicleTheDirectorHasNotIsLeftOut() {
  struct Sample {
    int car = 0;
    uint64_t model = 0;
    double seconds = 0;
  };
  std::vector<Sample> samples;
  for (int i = 0; i < 100; ++i) samples.push_back({1, 0xBAD, i * 0.1});
  for (int i = 0; i < 20; ++i) samples.push_back({2, 0xCA5, 20 + i * 0.1});
  samples.push_back({3, 0xCA5, 30});   // a single tick of a third
  for (int i = 0; i < 5; ++i) samples.push_back({1, 0xBAD, 40 + i * 0.1});
  int asked = 0;
  const auto known = [&asked](uint64_t model) {
    ++asked;
    return model == 0xCA5;
  };
  std::vector<uint64_t> left_out;
  const std::vector<Sample> kept = CarsForTheFilm(samples, known, &left_out);
  CHECK(kept.size() == 20 && kept.front().car == 2 && kept.back().car == 2);
  CHECK(left_out == std::vector<uint64_t>({0xBAD}));
  CHECK(asked == 3);   // once a vehicle, not once a tick
  left_out.clear();
  CHECK(CarsForTheFilm(std::vector<Sample>{{1, 0xBAD, 0}, {1, 0xBAD, 1}}, known, &left_out).empty() && left_out.size() == 1);
  // The recorder follows the body in the vehicle too: it waits where it got in, and goes on where it got out.
  std::vector<Sample> rides;
  std::vector<BodySample> body;
  for (int i = 0; i < 100; ++i) {
    const double at = i * 0.1;
    const bool lost = i >= 10 && i < 50, ours = i >= 60 && i < 80;
    if (lost) rides.push_back({1, 0xBAD, at});
    if (ours) rides.push_back({2, 0xCA5, at});
    body.push_back(At(at, i < 10 ? 0.1f * i : 3.0f * i, 0, 0));
    body.back().jumping = i == 20 || i == 90;
  }
  const std::vector<BodySample> went = body;
  StandWhileLeftOut(rides, CarsForTheFilm(rides, known, &left_out), &body);
  CHECK(body.size() == went.size());
  for (size_t i = 0; i < body.size(); ++i) {
    const bool lost = i >= 10 && i < 50;
    CHECK(body[i].seconds == went[i].seconds);
    CHECK(body[i].place[0] == went[lost ? 9 : i].place[0]);
    CHECK(body[i].jumping == (i == 90));
  }
  body = went;
  StandWhileLeftOut(rides, rides, &body);
  CHECK(body[30].place[0] == went[30].place[0]);
  // With no vehicle left and nobody seen on foot the character stands: that is a recording, with its player view.
  Document doc(GameFilm());
  Recording stood;
  stood.seconds = 5;
  stood.body = {At(100, 1, 2, 3), At(105, 1, 2, 3)};
  stood.views = {PlayedView{}, PlayedView{}};
  stood.views[1].frame = 5;
  const Recorded made = AddRecordedWalk(&doc, 0, "PLAYER", "You", "", stood, MeasuredGaits());
  CHECK(made.item != 0 && made.player_view != 0 && doc.shot().length >= 300);
}

}  // namespace

// What the game showed while the person played is a camera of the film, the player view.
void TestARecordingHasItsPlayerView() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording walked = AWalk(4.0);
  for (int i = 0; i <= 120; ++i) {
    PlayedView seen;
    const double t = i / 30.0;
    seen.frame = t;   // seconds into the recording
    seen.position[0] = 10 + static_cast<float>(t);
    seen.position[1] = 3.6f;
    seen.position[2] = 15;
    seen.yaw = 0.5f * static_cast<float>(t);
    seen.pitch = -0.1f;
    seen.fov = 45;
    walked.views.push_back(seen);
  }
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", walked, MeasuredGaits());
  const Item* view = Find(doc, made.player_view);
  CHECK(view && view->kind == ItemKind::Camera && IsPlayerView(*view));
  CHECK(view && view->name == "Player view" && view->detail == "Recording 1" && view->keys.empty());
  CHECK(view && view->played.size() == 121 && std::fabs(view->played.back().frame - 4.0 * fps) < 1e-6);
  int first = -1, last = -1;
  CHECK(view && CameraSpan(*view, &first, &last) && first == 0 && last == 4 * fps);
  // It plays its moments as its path: halfway through, where the game's camera was then.
  FlyPose pose;
  float fov = 0;
  CHECK(view && PathOf(*view, fps).Sample(2.0f, &pose, &fov));
  CHECK(std::fabs(pose.position[0] - 12.0f) < 0.01f && std::fabs(pose.yaw - 1.0f) < 0.01f && std::fabs(fov - 45) < 0.01f);
  // A cinematic plays it from its first moment to its last.
  CHECK(view && CinematicCamera(doc.shot(), view->id) == view);
  doc.Select(made.player_view);
  CHECK(doc.PlayCinematic() && doc.playing() && doc.cinematic());
  doc.Stop();
  // It takes no keys: no camera path is put on it.
  CHECK(!doc.KeyCamera(made.player_view, CameraView{}));
  CHECK(Find(doc, made.player_view)->keys.empty());
  // Saved and opened again, it is the same.
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &error));
  const Item* back = nullptr;
  for (const Item& item : read.shots[0].items) {
    if (item.id == made.player_view) back = &item;
  }
  CHECK(back && back->played.size() == 121 && std::fabs(back->played[60].position[0] - 12.0f) < 1e-4f &&
        std::fabs(back->played[60].frame - 2.0 * fps) < 1e-6);
  // A second recording has a second player view.
  Recording again = AWalk(2.0);
  again.views = std::vector<PlayedView>(walked.views.begin(), walked.views.begin() + 61);
  const Recorded second = AddRecordedWalk(&doc, made.item, "", "", "", again, MeasuredGaits());
  const Item* other = Find(doc, second.player_view);
  CHECK(other && other->name == "Player view 2" && other->detail == "Recording 2");
  // Undone, the recording and its player view go together.
  CHECK(doc.Undo() && !Find(doc, second.player_view) && Find(doc, made.player_view));
  // A recording the game showed nothing of has none.
  const Recorded none = AddRecordedWalk(&doc, 0, "k", "n", "", AWalk(2.0), MeasuredGaits());
  CHECK(none.item != 0 && none.player_view == 0);
}

// A person of the street standing at (x, 2, z) from the recording's start for `seconds`, 30 samples a second.
OtherTrack APerson(int key, float x, float z, double seconds) {
  OtherTrack track;
  track.kit = "a_m_x_aa_townersstreet_casual_mixed_low_00";
  track.name = "Passer-by " + std::to_string(key + 1);
  track.key = key;
  for (int i = 0; i <= static_cast<int>(seconds * 30); ++i) {
    OtherSample sample;
    sample.body = At(i / 30.0, x, 2, z);
    track.samples.push_back(sample);
  }
  return track;
}

// A weapon of 1 s in the hand from the start, let go at 2 s, the game counting the throw `late` ticks after, over `ticks`.
std::vector<GunSample> AThrow(uint32_t weapon, int late, int ticks) {
  std::vector<GunSample> gun;
  for (int i = 0; i <= 150; ++i) {
    GunSample sample;
    sample.seconds = i / 30.0;
    sample.weapon = i < 60 || i >= 120 ? weapon : kUnarmedWeapon;   // the next one is in the hand 2 s later
    sample.shooting = i >= 60 + late && i < 60 + late + ticks;
    sample.has_at = sample.shooting;
    if (sample.shooting) sample.at[0] = 12;
    gun.push_back(sample);
  }
  return gun;
}

// A throw is counted with the hand empty: it is kept with what the hand let go of. Fails if it is of nothing, is counted more
// than once, or a hand long empty throws.
void TestAThrowIsOfWhatTheHandLetGoOf() {
  constexpr uint32_t kMolotov = 0x517AB3F0u;
  for (const int late : {0, 5, 15}) {
    const Gunplay play = GunplayOf(AThrow(kMolotov, late, 1), 60, {});
    CHECK(play.shots.size() == 1);
    if (play.shots.size() != 1) continue;
    CHECK(play.shots[0].frame == 120 + 2 * late && play.shots[0].weapon == kMolotov && play.shots[0].at[0] == 12);
    CHECK(HeldAt(play, play.shots[0].frame, nullptr) == 0);
    // Played once as the film goes through it, and again in the next pass.
    const double at = play.shots[0].frame;
    CHECK(ShotsPlayed(play, at - 1, at, 30).size() == 1 && ShotsPlayed(play, at, at + 1, 30).empty());
    CHECK(ShotsPlayed(play, at + 1, at - 1, 30).empty() && ShotsPlayed(play, at - 1.5, at + 0.5, 30).size() == 1);
  }
  const Gunplay late = GunplayOf(AThrow(kMolotov, 20, 1), 60, {});
  CHECK(late.shots.size() == 1 && late.shots[0].weapon == 0);
  const Gunplay slow = GunplayOf(AThrow(kMolotov, 0, 20), 60, {});
  CHECK(slow.shots.size() == 1 && slow.shots[0].weapon == kMolotov);
  // Counted with it in the hand still, the hand says it.
  const Gunplay held = GunplayOf(AThrow(kMolotov, -1, 1), 60, {});
  CHECK(held.shots.size() == 1 && held.shots[0].weapon == 0 && HeldAt(held, held.shots[0].frame, nullptr) == kMolotov);
  // A film from before the weapon was kept with the shot.
  Gunplay old = GunplayOf(AThrow(kMolotov, 0, 1), 60, {});
  old.shots[0].weapon = 0;
  CHECK(LeftTheHand(old, old.shots[0], 60) == kMolotov);
  // Its fire is the film's, though nobody knows where it landed: the hand is empty by then, and does not say so.
  CHECK(HeldAt(old, old.shots[0].frame, nullptr) == 0 && ShotWith(old, old.shots[0], 60) == kMolotov);
  CHECK(!old.shots[0].landed.known() && ShotBurns(old.shots[0], false, true));
  CHECK(!ShotBurns(old.shots[0], false, false) && ShotBurns(old.shots[0], true, false));   // a bullet, a rocket
  old.shots[0].landed.after = 1.5f;   // it landed, and nobody saw it go off
  CHECK(old.shots[0].landed.known() && ShotBurns(old.shots[0], false, true) && !ShotBurns(old.shots[0], true, false));
  old.held.clear();
  CHECK(LeftTheHand(old, old.shots[0], 60) == 0);
}

// With an empty hand they have on them what they draw next, not what they took out of a boot before they did. Fails when it is
// the film's first weapon all along, or a gun is on them before it was picked up.
void TestWhatIsCarriedWithAnEmptyHand() {
  constexpr uint32_t kPistol = 0x7F0243FEu, kRifle = 0x77080F3Eu, kKnife = 0x12345678u;
  Gunplay gun;
  gun.held = {{0, 0}, {60, kPistol}, {120, 0}, {180, kRifle}, {240, 0}, {300, kPistol}, {360, 0}};
  CHECK(CarriedGunAt(gun, 0) == kPistol && CarriedGunAt(gun, 59.9) == kPistol);
  CHECK(CarriedGunAt(gun, 120) == kRifle && CarriedGunAt(gun, 179) == kRifle && CarriedGunAt(gun, 240) == kPistol);
  CHECK(CarriedGunAt(gun, 360) == kPistol && CarriedGunAt(gun, 9000) == kPistol);   // put away for good
  gun.picked_up = {kRifle};
  CHECK(CarriedGunAt(gun, 0) == kPistol && CarriedGunAt(gun, 120) == kPistol && CarriedGunAt(gun, 240) == kPistol);
  gun.held = {{0, 0}, {180, kRifle}, {240, 0}, {300, kRifle}, {360, 0}, {400, kKnife}};
  CHECK(CarriedGunAt(gun, 0) == kKnife && CarriedGunAt(gun, 240) == kRifle && CarriedGunAt(gun, 360) == kKnife);
  gun.held.pop_back();
  CHECK(CarriedGunAt(gun, 0) == 0 && CarriedGunAt(gun, 179) == 0 && CarriedGunAt(gun, 360) == kRifle);
  CHECK(CarriedGunAt({}, 5) == 0);
  // Drawn a little ahead, out of an empty hand alone.
  gun.held = {{0, 0}, {60, kPistol}, {120, kRifle}, {180, 0}};
  CHECK(DrawnWithin(gun, 53, 6) == 0 && DrawnWithin(gun, 54, 6) == kPistol && DrawnWithin(gun, 59.5, 6) == kPistol);
  CHECK(DrawnWithin(gun, 60, 6) == 0 && DrawnWithin(gun, 118, 6) == 0 && DrawnWithin(gun, 178, 6) == 0 && DrawnWithin(gun, 200, 600) == 0);
  CHECK(DrawnWithin({}, 5, 6) == 0);
  // As it is recorded: a weapon in the hand before it was picked up was on them.
  std::vector<GunSample> samples;
  for (int i = 0; i < 300; ++i) {
    GunSample sample;
    sample.seconds = i / 30.0;
    sample.weapon = i < 30 ? kUnarmedWeapon : i < 60 ? kRifle : i < 90 ? kUnarmedWeapon : i < 120 ? kPistol : i < 150 ? kKnife : kPistol;
    sample.picked_up = i == 30 || i == 60 || i == 150;
    samples.push_back(sample);
  }
  const Gunplay play = GunplayOf(samples, 60, {});
  CHECK(play.picked_up == std::vector<uint32_t>{kRifle});
  CHECK(CarriedGunAt(play, 0) == kPistol && CarriedGunAt(play, 130) == kPistol);
  for (GunSample& sample : samples) sample.picked_up = false;
  CHECK(GunplayOf(samples, 60, {}).picked_up.empty());
}

// A shot at the film's first frame is fired once in each pass that begins there. Fails if it is never fired, is fired while
// the film stands there or is put there, or again in the frames after.
void TestAShotAtTheFirstFrameIsFiredOnce() {
  Gunplay play;
  play.shots = {{0, 0, {1, 2, 3}}, {40, 0, {1, 2, 3}}};
  for (const double step : {0.4, 1.0, 2.5}) {
    for (int pass = 0; pass < 2; ++pass) {
      int first = 0, other = 0;
      double before = -1;   // it stood until now
      for (const double now : {0.0, 0.0, step, step, 2 * step, 3 * step}) {
        for (const int index : ShotsPlayed(play, before, now, 30)) ++(index == 0 ? first : other);
        before = now;
      }
      CHECK(first == 1 && other == 0);
    }
  }
  CHECK(ShotsPlayed(play, -1, 0, 30).empty() && ShotsPlayed(play, -1, 5, 30).empty());   // put there, or past it
  CHECK(ShotsPlayed(play, 0, 0, 30).empty() && ShotsPlayed(play, 10, 0, 30).empty() && ShotsPlayed(play, 0, 31, 30).empty());
  CHECK(ShotsPlayed(play, 39, 40, 30) == std::vector<int>{1} && ShotsPlayed(play, 40, 41, 30).empty());
}

// The shots of a film's last moment are fired in the tick before it ends: at the end its world stands, and the game holds their
// sound back. Fails if one there is not fired, is fired twice, or the film is said to end where it goes on.
void TestTheLastShotsAreFiredBeforeTheEnd() {
  Gunplay gun;
  for (const int frame : {95, 97, 98, 99}) gun.shots.push_back({frame, 0, {1, 2, 3}});
  Document doc(GameFilm());
  doc.EditShot("Film")->length = 100;
  CHECK(doc.EndsWithin(1000) == -1);   // it stands
  for (const double step : {0.4, 1.0, 1.3, 2.0}) {
    doc.SetTime(90);
    doc.Play();
    std::vector<int> times(4);
    double before = 90;
    bool told = false;
    while (doc.playing()) {
      const double now = doc.time();
      for (const int shot : ShotsPlayed(gun, before, now, 30)) ++times[static_cast<size_t>(shot)];
      before = std::max(before, now);
      const int end = doc.EndsWithin(1.5 * step);
      if (end >= 0) {
        CHECK(end == 99);
        for (const int shot : ShotsPlayed(gun, before, end, 30)) ++times[static_cast<size_t>(shot)];
        before = end;
        told = true;
      }
      doc.AdvanceFilm(step / doc.film().fps);
    }
    CHECK(told && times == std::vector<int>(4, 1));
  }
  // A stretch ends on its own last frame; a loop does not end.
  doc.PlayRange(10, 40);
  CHECK(doc.EndsWithin(29) == -1 && doc.EndsWithin(30) == 40);
  doc.Stop();
  doc.SetLoopRange(10, 40);
  doc.SetTime(39);
  doc.Play();
  CHECK(doc.EndsWithin(5) == -1);
}

// In a loop each shot in it is fired once a round, the first and the last frame's too, wherever the loop begins and however
// far a tick goes; what is out of it never. Fails if the ticks that go round lose any. The same of the reloads, which were lost at
// a loop's end, and at its beginning where that is the film's.
void TestEveryShotOfALoopIsFiredEachRound() {
  for (const int first : {0, 100}) {
    for (const double step : {0.4, 1.0, 4.0, 7.3, 26.0}) {
      Document doc(GameFilm());
      doc.EditShot("test")->length = 400;
      Gunplay play;
      const std::vector<int> frames = {first, first + 1, first + 50, first + 97, first + 99, first + 100, first + 130};
      for (const int frame : frames) play.shots.push_back({frame, 0, {1, 2, 3}});
      play.reloads = frames;
      doc.SetLoopRange(first, first + 100);
      doc.SetTime(first + 10);
      doc.Play();
      std::vector<int> fired(frames.size(), 0), reloaded(frames.size(), 0);
      int rounds = 0;
      double before = doc.time();
      while (rounds < 5) {
        doc.AdvanceFilm(step / doc.film().fps);
        const double now = doc.time();
        int lo = 0, hi = 0;
        const bool round = now < before;
        CHECK(doc.GoesRound(&lo, &hi) && lo == first && hi == first + 100);
        for (const int index : round ? ShotsPlayedRound(play, before, hi, lo, now, 30) : ShotsPlayed(play, before, now, 30)) ++fired[static_cast<size_t>(index)];
        for (const int frame : round ? ReloadsPlayedRound(play, before, hi, lo, now, 30) : ReloadsPlayed(play, before, now, 30)) {
          for (size_t i = 0; i < frames.size(); ++i) reloaded[i] += frames[i] == frame ? 1 : 0;
        }
        if (round && ++rounds == 5) break;
        before = now;
      }
      // Set off past its beginning: the two shots there are first fired as it goes round.
      for (size_t i = 0; i + 1 < frames.size(); ++i) {
        const bool to_come = i < 2 && frames[i] > doc.time();
        const bool leaves = i == 0 && first == 0 && doc.time() == 0;
        CHECK(fired[i] == 5 - (to_come || leaves ? 1 : 0));
      }
      CHECK(fired.back() == 0 && reloaded == fired);
    }
  }
  // The end of a film that is over is no loop's: what came since the last tick, the last frame in.
  Gunplay play;
  play.shots = {{596, 0, {}}, {598, 0, {}}, {599, 0, {}}};
  CHECK((ShotsPlayed(play, 596, 599, 30) == std::vector<int>{1, 2}));
  CHECK(ShotsPlayedRound(play, -1, 599, 100, 101, 30).empty());   // put near its end by hand
  play.reloads = {0, 3, 100, 299};
  CHECK((ReloadsPlayedRound(play, 297, 299, 0, 4, 30) == std::vector<int>{299, 0, 3}));
  CHECK((ReloadsPlayedRound(play, 297, 299, 100, 102, 30) == std::vector<int>{299, 100}));
  CHECK((ReloadsPlayedRound(play, -1, 299, 0, 4, 30) == std::vector<int>{0, 3}) && ReloadsPlayedRound(play, -1, 299, 0, 40, 30).empty());
}

// Thrown at what is far away, it goes that way as far as an arm throws.
void TestAThrowReachesAsFarAsAnArmThrows() {
  const float from[3] = {1, 2, 3}, near_by[3] = {11, 2, 3}, far_away[3] = {1, 2, 403};
  float to[3];
  ThrowTo(from, near_by, to);
  CHECK(to[0] == 11 && to[1] == 2 && to[2] == 3);
  ThrowTo(from, far_away, to);
  CHECK(std::fabs(to[2] - (3 + kThrowReach)) < 1e-3f && to[0] == 1 && to[1] == 2);
  ThrowTo(from, from, to);
  CHECK(to[0] == 1 && to[1] == 2 && to[2] == 3);
  // Out of a vehicle, that has driven far since they got in, or at somebody in one: where it was aimed.
  const float aimed[3] = {1, 2, 380};
  ThrownAbout(from, far_away, aimed, to);
  CHECK(std::fabs(to[2] - (3 + kThrowReach)) < 1e-3f);
  ThrownAbout(nullptr, aimed, aimed, to);
  CHECK(to[0] == 1 && to[1] == 2 && to[2] == 380);
  ThrownAbout(from, nullptr, aimed, to);
  CHECK(to[0] == 1 && to[1] == 2 && to[2] == 380);
}

void TestTheGunOfARecording() {
  constexpr uint32_t kPistol = 0x7F0243FEu;
  std::vector<GunSample> gun;
  for (int i = 0; i <= 180; ++i) {
    GunSample sample;
    sample.seconds = i / 30.0;
    sample.weapon = sample.seconds < 1.0 ? kUnarmedWeapon : kPistol;
    sample.aiming = sample.seconds >= 2.0 && sample.seconds <= 4.0 && i != 75;   // the aim dropped for a tick
    sample.shooting = i == 75 || i == 90 || i == 91 || i == 102;
    if (sample.aiming || sample.shooting) {
      sample.target = 0;
      sample.has_at = true;
      sample.at[0] = 20;
      sample.at[1] = 3;
      sample.at[2] = 60;
    }
    gun.push_back(sample);
  }
  const Gunplay play = GunplayOf(gun, 60, {7});
  // Nothing in the hand, then the pistol from the second it was drawn.
  CHECK(play.held.size() == 2 && play.held[0].frame == 0 && play.held[0].weapon == 0);
  CHECK(play.held.size() == 2 && play.held[1].frame == 60 && play.held[1].weapon == kPistol);
  // One aim, the dropped tick and the shots inside it, at the person it was on.
  CHECK(play.aims.size() == 1 && play.aims[0].from == 120 && play.aims[0].until == 240 && play.aims[0].target == 7);
  // Three shots: a shot two ticks long is one.
  CHECK(play.shots.size() == 3);
  CHECK(play.shots.size() == 3 && play.shots[0].frame == 150 && play.shots[1].frame == 180 && play.shots[2].frame == 204);
  CHECK(play.shots.size() == 3 && play.shots[0].target == 7 && std::fabs(play.shots[0].at[2] - 60) < 1e-6f);
  bool has = false;
  CHECK(HeldAt(play, 30, &has) == 0 && has);
  CHECK(HeldAt(play, 90, &has) == kPistol && has);
  CHECK(AimAt(play, 150) == 0 && AimAt(play, 300) == -1 && AimAt(play, 100) == -1);
  // A fight is begun ahead of its aim: within the lead, not before it, and not once the aim has begun.
  CHECK(AimComing(play, 100, 30) == 0 && AimComing(play, 80, 30) == -1 && AimComing(play, 120, 30) == -1);
  // How it is played back (the aim is of frames 120 to 240, at 60 a second).
  const auto at = [&](double frame, bool runs, AimNow was = {}, bool fights = true) { return AimToPlay(play, frame, 60, runs, was, fights); };
  const AimNow fight{0, AimBy::Fight}, hold{0, AimBy::Hold};
  // Played into, it is the game's fight, begun 1.2 s ahead; not before, nor after it.
  CHECK(at(40, true).by == AimBy::None && at(50, true).by == AimBy::Fight && at(120, true).by == AimBy::Fight && at(300, true).by == AimBy::None);
  CHECK(at(200, true, fight).by == AimBy::Fight);
  // A film that stands in it holds the weapon up; before it there is nothing yet. Played on from there it stays held.
  CHECK(at(200, false).by == AimBy::Hold && at(120, false).by == AimBy::Hold && at(100, false).by == AimBy::None);
  CHECK(at(200, true, hold).by == AimBy::Hold && at(200, false, fight).by == AimBy::Hold);
  // Begun in the middle of it (a video there) there is no time for a fight to raise the weapon.
  CHECK(at(200, true).by == AimBy::Hold && at(130, true).by == AimBy::Fight);
  // Without fights every aim is held, raised half a second ahead.
  CHECK(at(85, true, {}, false).by == AimBy::None && at(95, true, {}, false).by == AimBy::Hold && at(200, true, {}, false).by == AimBy::Hold);
  // An aim at no one is held on its place; at nothing known, it is not played.
  Gunplay place = play;
  place.aims[0].target = 0;
  place.aims[0].at[0] = place.aims[0].at[1] = place.aims[0].at[2] = 0;
  CHECK(AimToPlay(place, 200, 60, true, {}).by == AimBy::None);
  place.aims[0].at[2] = 60;
  CHECK(AimToPlay(place, 85, 60, true, {}).by == AimBy::None && AimToPlay(place, 95, 60, true, {}).by == AimBy::Hold &&
        AimToPlay(place, 200, 60, false, {}).by == AimBy::Hold);
  // The next aim is one of its own.
  Gunplay two = play;
  two.aims.push_back({250, 300, 7, {}});
  CHECK(AimToPlay(two, 245, 60, true, hold).by == AimBy::Fight && AimToPlay(two, 245, 60, true, hold).aim == 1);
  // The shot that kills someone is found by whom and when.
  CHECK(!play.shots.empty() && ShotAt(play, play.shots[0].target, play.shots[0].frame + 2) &&
        !ShotAt(play, play.shots[0].target, play.shots[0].frame + 3) && !ShotAt(play, play.shots[0].target + 1, play.shots[0].frame));
  // Played through a shot it is fired; jumped over, or played back, it is not.
  CHECK(ShotsPlayed(play, 149, 151, 30) == std::vector<int>{0});
  CHECK(ShotsPlayed(play, 0, 400, 30).empty() && ShotsPlayed(play, 151, 149, 30).empty() && ShotsPlayed(play, -1, 151, 30).empty());
  // A weapon that keeps firing fires at most every kShotEvery (0.048 s: every 2nd 30 Hz tick -> 8 shots over 15 ticks).
  std::vector<GunSample> burst;
  for (int i = 0; i < 15; ++i) {
    GunSample sample;
    sample.seconds = i / 30.0;
    sample.weapon = kPistol;
    sample.shooting = true;
    sample.has_at = true;
    burst.push_back(sample);
  }
  CHECK(GunplayOf(burst, 60, {}).shots.size() == 8);
  // Nothing in the hand all along, no aim, no shot: no gun.
  std::vector<GunSample> empty_handed(10);
  for (size_t i = 0; i < empty_handed.size(); ++i) empty_handed[i].seconds = static_cast<double>(i) / 30.0;
  CHECK(GunplayOf(empty_handed, 60, {}).empty());
  CHECK(DeadAt(210, 210) && !DeadAt(210, 209.9) && !DeadAt(-1, 5000));
  CHECK(AliveAgain(210, 209.9, true, true) && AliveAgain(210, 209.9, false, true));
  CHECK(!AliveAgain(210, 210, true, true) && !AliveAgain(210, 100, true, false));
  // Its death was trimmed off, or it is another film's now: the one the film killed goes, and no other.
  CHECK(AliveAgain(-1, 100, true, true));
  CHECK(!AliveAgain(-1, 100, false, true) && !AliveAgain(-1, 100, true, false));
}

// The hour jumps in the picture of a video somebody dies in, and the world runs for that light: they are shot once it is there. Fails if
// that is a stand of the film: no shot, and they lie there from that picture on. Who was put past their death does not wait: they fall in
// the time the world runs.
void TestADeathWaitsForTheLight() {
  constexpr double kWithin = 15;
  const Meets settles = FilmMeets(true, false, true), runs = FilmMeets(true, false, false);
  CHECK(DeathMet(settles, 210, 210.4, kWithin) == Meets::Waits);
  CHECK(DeathMet(runs, 210, 210.4, kWithin) == Meets::Plays);
  CHECK(DeathMet(settles, 210, 226, kWithin) == Meets::PutPast && DeathMet(runs, 210, 226, kWithin) == Meets::PutPast);
  CHECK(DeathMet(settles, 210, 209.9, kWithin) == Meets::PutPast);
  CHECK(DeathMet(settles, 0, 0, kWithin) == Meets::PutPast);   // dead in the film's first frame
  CHECK(DeathMet(settles, -1, 100, kWithin) == Meets::PutPast);
  CHECK(DeathMet(FilmMeets(true, true, true), 210, 210, kWithin) == Meets::PutPast);     // in a freeze of the shot
  CHECK(DeathMet(FilmMeets(false, false, false), 210, 210, kWithin) == Meets::PutPast);
}

void TestAnAimAtTheSkyHasAPlace() {
  // Level along -z, a quarter turn to the left along -x, and straight up: the line's end is its reach away.
  const float from[3] = {100, 5, 200};
  float end[3] = {};
  AimLineEnd(from, 0, 0, end);
  CHECK(std::fabs(end[0] - 100) < 1e-3f && std::fabs(end[1] - 5) < 1e-3f && std::fabs(end[2] - (200 - kAimReach)) < 1e-3f);
  AimLineEnd(from, 1.5707963f, 0, end);
  CHECK(std::fabs(end[0] - (100 - kAimReach)) < 1e-3f && std::fabs(end[2] - 200) < 1e-3f);
  AimLineEnd(from, 0, 1.5707963f, end);
  CHECK(std::fabs(end[1] - (5 + kAimReach)) < 1e-3f && std::fabs(end[2] - 200) < 1e-3f);
  // An aim and a shot there are kept, at nobody and at that place.
  std::vector<GunSample> gun;
  for (int i = 0; i <= 60; ++i) {
    GunSample sample;
    sample.seconds = i / 30.0;
    sample.weapon = 0x7F0243FEu;
    sample.aiming = i >= 15 && i <= 45;
    sample.shooting = i == 30;
    if (sample.aiming) {
      sample.has_at = true;
      AimLineEnd(from, 0.4f, 0.9f, sample.at);
    }
    gun.push_back(sample);
  }
  const Gunplay play = GunplayOf(gun, 60, {});
  CHECK(play.aims.size() == 1 && play.aims[0].target == 0 && play.aims[0].at[1] > 100);
  CHECK(play.shots.size() == 1 && play.shots[0].frame == 60 && play.shots[0].target == 0 && play.shots[0].at[1] > 100);
  CHECK(AimToPlay(play, 60, 60, true, {}, false).by == AimBy::Hold);
}

void TestAKillHasOneShot() {
  Gunplay gun;
  gun.shots = {{100, 7, {}}, {190, 8, {}}, {200, 0, {1, 2, 3}}};
  // Hit at frame 100, they are dead some time later: that shot was it.
  CHECK(ShotDead(gun, 7, 100, 60) && ShotDead(gun, 7, 103, 60) && ShotDead(gun, 7, 160, 60) && ShotDead(gun, 7, 220, 60));
  // Seen dead a frame or two before the shot was, as before.
  CHECK(ShotDead(gun, 7, 98, 60) && !ShotDead(gun, 7, 97, 60));
  // Too long ago, at a film of fewer frames a second too; at somebody else, or at nobody.
  CHECK(!ShotDead(gun, 7, 221, 60) && ShotDead(gun, 7, 160, 30) && !ShotDead(gun, 7, 161, 30));
  CHECK(!ShotDead(gun, 9, 200, 60) && !ShotDead({}, 7, 100, 60));
}

void TestARecordingKillsWhomItShot() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording walked = AWalk(6.0);
  // The one shot stands 40 m from the way the person went; as many as there is room for came nearer, alive.
  OtherTrack victim = APerson(0, 20, 60, 6.0);
  victim.died = 3.5;
  for (OtherSample& sample : victim.samples) {
    if (sample.body.seconds > 3.5) sample.body.place = {20.6f, 1.8f, 60.3f};   // fell, and lies there
  }
  walked.others.push_back(victim);
  for (int k = 1; k <= kMostKeptPeople; ++k) walked.others.push_back(APerson(k, 12 + k * 0.5f, 24, 6.0));
  for (int i = 0; i <= 180; ++i) {
    GunSample sample;
    sample.seconds = i / 30.0;
    sample.weapon = 0x7F0243FEu;
    sample.aiming = sample.seconds >= 2.0 && sample.seconds <= 4.0;
    sample.shooting = i == 75 || i == 90 || i == 104;
    sample.target = sample.aiming ? 0 : -1;
    walked.gun.push_back(sample);
  }
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", walked, MeasuredGaits());
  const Item* you = Find(doc, made.item);
  int people = 0;
  const Item* shot = nullptr;
  for (const int id : made.others) {
    const Item* other = Find(doc, id);
    if (!other || other->kind != ItemKind::Actor) continue;
    ++people;
    if (other->name == "Passer-by 1") shot = other;
  }
  // The one shot is kept though the others are nearer, and takes none of their places.
  CHECK(people == kMostKeptPeople + 1 && shot != nullptr);
  CHECK(you && shot && you->gun.aims.size() == 1 && you->gun.aims[0].target == shot->id);
  CHECK(you && shot && you->gun.shots.size() == 3 && you->gun.shots[2].target == shot->id);
  CHECK(you && you->gun.held.size() == 1 && you->gun.held[0].weapon == 0x7F0243FEu);
  // It dies at the moment it was first seen dead, shot by the person's actor, and walks no further.
  CHECK(shot && shot->dies_at == static_cast<int>(std::lround(3.5 * fps)) && shot->killed_by == made.item);
  CHECK(shot && !shot->walks.empty() && TakeSeconds(shot->walks.back().take) <= 3.5 + 1e-6);
  // Dead, it is in the scene to the end, where it fell.
  CHECK(shot && InScene(doc.shot(), *shot, 5.9 * fps, fps, MeasuredGaits()) && InScene(doc.shot(), *shot, doc.shot().length, fps, MeasuredGaits()));
  // Saved and opened again, the gun and the death are the same.
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &error));
  const Item* you_back = nullptr;
  const Item* shot_back = nullptr;
  for (const Item& item : read.shots.front().items) {
    if (you && item.id == you->id) you_back = &item;
    if (shot && item.id == shot->id) shot_back = &item;
  }
  CHECK(you_back && you_back->gun.held.size() == 1 && you_back->gun.aims.size() == 1 && you_back->gun.shots.size() == 3);
  CHECK(you_back && you && you_back->gun.shots[1].frame == you->gun.shots[1].frame && you_back->gun.aims[0].until == you->gun.aims[0].until);
  CHECK(shot_back && shot && shot_back->dies_at == shot->dies_at && shot_back->killed_by == shot->killed_by);
  // Recorded again without a weapon, the actor has no gun any more.
  const Recorded again = AddRecordedWalk(&doc, made.item, "player_story000_00", "You", "Lucia", AWalk(3.0), MeasuredGaits());
  CHECK(again.item == made.item && Find(doc, made.item)->gun.empty());
}

// The doors of a recording's vehicles go with their drives: the person's own, another they got into and one of the street,
// each at the moment it was seen so.
void TestTheDoorsMoveAsTheyDid() {
  DoorsOpen front, boot;
  front.open[0] = 100;
  boot.open[5] = 60;
  Document doc(GameFilm());
  Recording rec = ADrive(6);
  const double clock = rec.car.front().seconds;
  rec.car_doors = {{clock, front}, {clock + 1, front}, {clock + 1.5, {}}};
  RecordedCar second;
  second.kit = "Vehicles/Super/banshee/Banshee";
  second.title = "Second";
  for (int i = 0; i <= 30; ++i) {
    BodySample sample;
    sample.seconds = clock + 3 + i * 0.1;
    sample.place = {100.0f + i, 0, 0};
    second.samples.push_back(sample);
  }
  second.doors = {{clock + 4, {}}, {clock + 4.5, boot}};
  rec.other_cars.push_back(second);
  OtherTrack street;
  street.vehicle = true;
  street.key = 7;
  street.kit = "Vehicles/Sports/carbonizzare/Carbonizzare";
  street.name = "Street";
  for (int i = 0; i <= 30; ++i) {
    OtherSample sample;
    sample.body.seconds = 2 + i * 0.1;
    sample.body.place = {10.0f + i, 0, 20};
    street.samples.push_back(sample);
  }
  street.doors = {{2, {}}, {3, {}}, {3.2, front}, {4, front}, {4.2, {}}};
  rec.others.push_back(street);
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", rec, MeasuredGaits());
  CHECK(made.cars.size() == 1 && made.others.size() == 1);
  if (made.cars.size() != 1 || made.others.size() != 1) return;
  Film saved;
  std::string why;
  CHECK(FilmFromText(FilmToText(doc.film()), &saved, &why));
  const DriveTracks tracks = BakeDrives(saved.shots.front().items, saved.fps, DriveWorld());
  const auto at = [&](int item, float seconds) {
    const auto track = TrackOf(tracks, item);
    CHECK(track != nullptr);
    return track ? DoorsAt(track->doors, seconds) : DoorsOpen{};
  };
  CHECK(at(made.item, 0) == front && at(made.item, 0.9f) == front && at(made.item, 2).AllShut());
  CHECK(at(made.cars[0], 3.5f).AllShut() && at(made.cars[0], 5) == boot);
  CHECK(at(made.others[0], 2.5f).AllShut() && at(made.others[0], 3.6f) == front && at(made.others[0], 4.6f).AllShut());
}

// When a vehicle's engine ran is recorded with its drive (core/drive.h Drive::engine_off).
void TestTheEngineIsRecordedWithTheDrive() {
  const auto track_of = [](const Document& doc, int item) {
    Film saved;
    std::string why;
    CHECK(FilmFromText(FilmToText(doc.film()), &saved, &why));
    return TrackOf(BakeDrives(saved.shots.front().items, saved.fps, DriveWorld()), item);
  };
  const auto drive = [&](const Recording& rec, Document* doc) {
    return AddRecordedDrive(doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", rec, MeasuredGaits()).item;
  };
  {
    // Nothing recorded of it: it runs all along, and the film says nothing of it.
    Document doc(GameFilm());
    const auto track = track_of(doc, drive(ADrive(3), &doc));
    CHECK(track && track->engine_off_frames.empty() && !track->EngineOff(0));
    CHECK(FilmToText(doc.film()).find("engine_off") == std::string::npos);
  }
  {
    // Started half a second in, stopped for the last half second: off before the drive and after it too.
    Document doc(GameFilm());
    Recording rec = ADrive(3);
    for (size_t i = 0; i < rec.car.size(); ++i) rec.car[i].engine = i >= 15 && i < 76;
    const int item = drive(rec, &doc);
    const int start = Find(doc, item)->drives.front().start;
    const double fps = doc.film().fps;
    const auto track = track_of(doc, item);
    CHECK(track && track->EngineOff(start - 10) && track->EngineOff(start) && track->EngineOff(start + 0.4 * fps));
    CHECK(track && !track->EngineOff(start + 0.6 * fps) && !track->EngineOff(start + 2.4 * fps));
    CHECK(track && track->EngineOff(start + 2.7 * fps) && track->EngineOff(start + 100 * fps));
  }
  {
    // Left standing for four seconds and driven on: the engine stopped 0.2 s after it was left. It stands meanwhile.
    Recording rec = ADrive(3);
    const double left = rec.car.back().seconds;
    for (const BodySample& sample : ADrive(3).car) {
      rec.car.push_back(sample);
      rec.car.back().seconds += 7;
      rec.car.back().place = rec.car[90].place;
    }
    const size_t many = rec.car.size();
    for (BodySample& sample : rec.car) sample.radio = true;
    rec.car = WithEngine(rec.car, {{left + 0.2, false}});
    CHECK(rec.car.size() == many + 1 && !rec.car[91].engine && rec.car[91].place == rec.car[90].place && rec.car[92].engine);
    // With the engine its radio stops, and both are on again as they drive on.
    CHECK(rec.car[90].radio && !rec.car[91].radio && rec.car[92].radio);
    rec.seconds = 10;
    Document doc(GameFilm());
    const int item = drive(rec, &doc);
    const int start = Find(doc, item)->drives.front().start;
    const double fps = doc.film().fps;
    const auto track = track_of(doc, item);
    CHECK(track && !track->EngineOff(start + 3.1 * fps) && track->EngineOff(start + 3.3 * fps));
    CHECK(track && track->EngineOff(start + 6.9 * fps) && !track->EngineOff(start + 7.1 * fps));
  }
  {
    // Stopped by who left it at the end: off from there on. Long after it, that is nothing of the drive's.
    const Recording rec = ADrive(3);
    const double left = rec.car.back().seconds;
    const auto stopped = WithEngine(rec.car, {{left + 1, false}});
    CHECK(stopped.size() == rec.car.size() && !stopped.back().engine && stopped[88].engine);
    CHECK(WithEngine(rec.car, {{left + 60, false}}).back().engine);
    CHECK(WithEngine(rec.car, {}).size() == rec.car.size());
    Recording whole = rec;
    whole.car = stopped;
    Document doc(GameFilm());
    const int item = drive(whole, &doc);
    const int start = Find(doc, item)->drives.front().start;
    const auto track = track_of(doc, item);
    CHECK(track && !track->EngineOff(start + 2.9 * doc.film().fps) && track->EngineOff(start + 3.1 * doc.film().fps));
  }
}

// Which tyre went when is in the drive, on its clock, and stays right through the file, a trim, an undo and a second recording.
void TestTheTyresOfARecording() {
  Document doc(GameFilm());
  Recording recording = ADrive(6);
  recording.car_damage.tyres = {{500.0, {}}, {502.5, {0x10, 0}}, {504.0, {0x11, 0x10}}};
  recording.car_damage.condition = -77;
  recording.car_damage.found = {0.25f, 0.5f, true};
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
  Film saved;
  std::string why;
  CHECK(FilmFromText(FilmToText(doc.film()), &saved, &why));
  const int fps = saved.fps;
  const auto tyres = [&](const Film& film, float seconds) {
    const auto tracks = BakeDrives(film.shots.front().items, fps, DriveWorld());
    const auto track = TrackOf(tracks, made.item);
    return track ? TyresAt(track->tyres, seconds) : Sound(0xFF, 0xFF);
  };
  CHECK(tyres(saved, 0) == TyresBurst{} && tyres(saved, 2.49f) == TyresBurst{});
  CHECK(tyres(saved, 2.51f) == (TyresBurst{0x10, 0}) && tyres(saved, 5) == (TyresBurst{0x11, 0x10}));
  CHECK(TrackOf(BakeDrives(saved.shots.front().items, fps, DriveWorld()), made.item)->condition == -77);
  CHECK((TrackOf(BakeDrives(saved.shots.front().items, fps, DriveWorld()), made.item)->found == DamageLook{0.25f, 0.5f, true}));

  Film cut = saved;
  CHECK(TrimShot(&cut.shots.front(), 3 * fps, 5 * fps, fps, MeasuredGaits()));
  CHECK(tyres(cut, 0) == (TyresBurst{0x10, 0}) && tyres(cut, 0.95f) == (TyresBurst{0x10, 0}) && tyres(cut, 1.05f) == (TyresBurst{0x11, 0x10}));

  // Its end cut off, what came after that never happens, however much longer the shot is made.
  Film first = saved;
  CHECK(TrimShot(&first.shots.front(), 0, 3 * fps, fps, MeasuredGaits()));
  CHECK(tyres(first, 2.6f) == (TyresBurst{0x10, 0}) && tyres(first, 9) == (TyresBurst{0x10, 0}));
  for (const Item& item : first.shots.front().items) {
    if (item.id != made.item) continue;
    CHECK(item.drives.front().tyres.size() == 2 && item.drives.front().tyres.back().time <= item.drives.front().take.back().seconds);
  }

  // Recorded again without a burst it is whole all along, and known to be; with an undo the first is back.
  Recording whole = ADrive(6);
  whole.car_damage.tyres = {{500.0, {}}};
  CHECK(AddRecordedDrive(&doc, made.item, "", "", "", whole, MeasuredGaits()).item == made.item);
  CHECK(Find(doc, made.item)->drives.front().tyres.size() == 1 && tyres(doc.film(), 5) == TyresBurst{});
  CHECK(doc.Undo() && tyres(doc.film(), 5) == (TyresBurst{0x11, 0x10}));

  // A film without them: nobody looked. What is no list of them is left out.
  std::string text = FilmToText(doc.film());
  const size_t at = text.find("\"tyres\": [");
  CHECK(at != std::string::npos);
  const size_t end = text.find(']', at);
  Film read;
  CHECK(FilmFromText(text.substr(0, at) + "\"tyres\": [0, 0, 0, 2, 300, 64, 1, 1, 1, 3, 1" + text.substr(end), &read, &why));
  for (const Item& item : read.shots.front().items) {
    if (item.id != made.item) continue;
    CHECK(item.drives.front().tyres.size() == 2 && item.drives.front().tyres[1].tyres.flat == Sound(255, 64).flat);
  }
}

// A window broken to get in is broken from then on, through the file, a trim and an undo. A film without one says nothing of any.
void TestTheWindowsOfARecording() {
  Recording recording = ADrive(6);
  Document without(GameFilm());
  AddRecordedDrive(&without, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
  CHECK(FilmToText(without.film()).find("\"windows\"") == std::string::npos);
  Document doc(GameFilm());
  recording.car_damage.windows = {{502.5, 0x01}, {504.0, 0x05}};
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
  Film saved;
  std::string why;
  CHECK(FilmFromText(FilmToText(doc.film()), &saved, &why));
  CHECK(FilmToText(saved) == FilmToText(doc.film()));
  const int fps = saved.fps;
  const auto broken = [&](const Film& film, float seconds) -> int {
    const auto tracks = BakeDrives(film.shots.front().items, fps, DriveWorld());
    const auto track = TrackOf(tracks, made.item);
    return track ? WindowsAt(track->windows, seconds) : -1;
  };
  CHECK(broken(saved, 0) == 0 && broken(saved, 2.49f) == 0 && broken(saved, 2.51f) == 0x01 && broken(saved, 5) == 0x05);

  Film cut = saved;
  CHECK(TrimShot(&cut.shots.front(), 3 * fps, 5 * fps, fps, MeasuredGaits()));
  CHECK(broken(cut, 0) == 0x01 && broken(cut, 0.95f) == 0x01 && broken(cut, 1.05f) == 0x05);
  Film first = saved;
  CHECK(TrimShot(&first.shots.front(), 0, 3 * fps, fps, MeasuredGaits()));
  CHECK(broken(first, 2.4f) == 0 && broken(first, 9) == 0x01);

  Recording whole = ADrive(6);
  CHECK(AddRecordedDrive(&doc, made.item, "", "", "", whole, MeasuredGaits()).item == made.item);
  CHECK(broken(doc.film(), 5) == 0);
  CHECK(doc.Undo() && broken(doc.film(), 5) == 0x05);

  // What is no list of them is left out.
  std::string text = FilmToText(doc.film());
  const size_t at = text.find("\"windows\": [");
  CHECK(at != std::string::npos);
  const size_t end = text.find(']', at);
  Film read;
  CHECK(FilmFromText(text.substr(0, at) + "\"windows\": [1, 1, 0.5, 2, 2, 70000, 900, 1, 3" + text.substr(end), &read, &why));
  CHECK(broken(read, 0.9f) == 0 && broken(read, 1.5f) == 0x01 && broken(read, 5) == kEveryWindow);
}

// A vehicle that blew up in a recording blows up at that frame of the film (core/vehicle_cue.h), in the recording's one
// undo step. The next recording of it has its own blast or none.
void TestAVehicleBlowsUpWhenItDid() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(6.0);
  recording.car_blown = 502.5;
  RecordedCar second;
  for (const BodySample& sample : ADrive(2.0, 503.0).car) second.samples.push_back(sample);
  second.kit = second.title = "Second";
  second.blown = 504.0;
  recording.other_cars.push_back(second);
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
  const Item* car = Find(doc, made.item);
  CHECK(car && car->cues.size() == 1 && FirstExplodeFrame(car->cues) == static_cast<int>(std::lround(2.5 * fps)));
  const Item* other = made.cars.empty() ? nullptr : Find(doc, made.cars[0]);
  CHECK(other && FirstExplodeFrame(other->cues) == 4 * fps);
  // Its drive knows the moment on its own clock: what comes after is the way of the wreck (core/wreck_lead.h).
  CHECK(car && car->drives.size() == 1 && std::fabs(car->drives[0].blown - 2.5f) < 0.01f);
  CHECK(other && other->drives.size() == 1 && std::fabs(other->drives[0].blown - 1.0f) < 0.01f);
  // Whole at the first frame of its drive, though it went up at once.
  Recording at_once = ADrive(6.0);
  at_once.car_blown = 500.0;
  AddRecordedDrive(&doc, made.item, "", "", "", at_once, MeasuredGaits());
  car = Find(doc, made.item);
  CHECK(car && car->cues.size() == 1 && FirstExplodeFrame(car->cues) == 1);
  AddRecordedDrive(&doc, made.item, "", "", "", ADrive(4.0), MeasuredGaits());
  car = Find(doc, made.item);
  CHECK(car && car->cues.empty() && car->drives.front().blown < 0);
  CHECK(doc.Undo());
  car = Find(doc, made.item);
  CHECK(car && FirstExplodeFrame(car->cues) == 1);
}

// A blast set by hand stays when a vehicle that has no recording yet gets one it lives through.
void TestABlastSetByHandStays() {
  Document doc(GameFilm());
  const int id = doc.AddItem(ItemKind::Vehicle, "Car");
  if (Item* edit = doc.EditItem(id, "test")) edit->cues = {{40, VehicleCueKind::Explode}};
  AddRecordedDrive(&doc, id, "", "", "", ADrive(4.0), MeasuredGaits());
  const Item* car = Find(doc, id);
  CHECK(car && FirstExplodeFrame(car->cues) == 40 && car->drives.front().blown < 0);
  Recording blows = ADrive(4.0);
  blows.car_blown = 503.0;
  Document fresh(GameFilm());
  const int second = fresh.AddItem(ItemKind::Vehicle, "Car");
  if (Item* edit = fresh.EditItem(second, "test")) edit->cues = {{40, VehicleCueKind::Explode}};
  AddRecordedDrive(&fresh, second, "", "", "", blows, MeasuredGaits());
  car = Find(fresh, second);
  CHECK(car && car->cues.size() == 1 && FirstExplodeFrame(car->cues) == 3 * fresh.film().fps);
}

// So does the traffic around, each at its own time and only while it is there; a driver nobody saw dies in it.
void TestTheTrafficBlowsUpWhenItDid() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = AWalk(8.0);
  const auto car = [&](int key, float x, double from, double until, double blown) {
    OtherTrack track;
    track.vehicle = true;
    track.key = key;
    track.kit = track.name = "Car " + std::to_string(key);
    track.driver_kit = "driver";
    track.blown = blown;
    for (int i = 0; from + i / 30.0 <= until; ++i) track.samples.push_back({At(from + i / 30.0, x, 2, 20 + static_cast<float>(i) * 0.3f)});
    recording.others.push_back(track);
  };
  car(1, 20, 2.0, 7.0, 4.0);
  car(2, 26, 0.0, 7.0, 5.5);
  car(3, 32, 0.0, 7.0, -1.0);    // it did not, or was a wreck already
  car(4, 38, 0.0, 3.0, 3.1);     // seen no more just as it went up
  car(5, 44, 0.0, 3.0, 6.0);     // out of the scene by then
  car(6, 50, 3.0, 7.0, 1.0);     // and not in it yet
  car(7, 56, 1.0, 7.0, 3.0);     // stood there before it was seen: its drive begins with the film
  recording.others.back().stood = true;
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
  const auto blast = [&](int key) {
    const Item* item = Find(doc, made.Of(key));
    CHECK(item != nullptr);
    return item ? FirstExplodeFrame(item->cues) : -2;
  };
  const auto driver_dies = [&](int key) {
    for (const Item& item : doc.shot().items) {
      if (item.kind == ItemKind::Actor && item.rides != 0 && item.rides == made.Of(key)) return item.dies_at;
    }
    return -2;
  };
  CHECK(blast(1) == 4 * fps && driver_dies(1) == 4 * fps);
  CHECK(blast(2) == static_cast<int>(std::lround(5.5 * fps)));
  CHECK(blast(3) == -1 && driver_dies(3) == -1);
  CHECK(blast(4) == static_cast<int>(std::lround(2.9 * fps)));
  CHECK(blast(5) == -1 && blast(6) == -1);
  CHECK(blast(7) == 3 * fps);
  const auto blown = [&](int key) {
    const Item* item = Find(doc, made.Of(key));
    return item && !item->drives.empty() ? item->drives.front().blown : -9.0f;
  };
  CHECK(std::fabs(blown(1) - 2.0f) < 0.01f && std::fabs(blown(4) - 2.9f) < 0.01f && std::fabs(blown(7) - 3.0f) < 0.01f);
  CHECK(blown(3) == -1 && blown(5) == -1 && blown(6) == -1);
  const Item* there = Find(doc, made.Of(4));
  CHECK(there && InScene(doc.shot(), *there, blast(4) + 2, fps, MeasuredGaits()));   // a film that plays does not step over it
  // One step takes it all back.
  CHECK(doc.Undo() && !doc.CanUndo());
}

// Fails if one that was recorded and could not be put in is said not to have been recorded.
void TestWhatIsSaidOfOneThatIsNotInTheFilm() {
  CHECK(NotInTheFilmText(false, "the game stood still") == "Nothing was recorded: the game stood still.");
  CHECK(NotInTheFilmText(true, "no memory") == "The recording could not be put into the film: no memory.");
}

OtherTrack APasserBy() {
  OtherTrack track;
  track.kit = "a_f_y_aa_hiphop_casual_mixed_mid_00";
  track.name = "Passer-by";
  track.key = 7;
  return track;
}
const Item* PasserBy(const Document& doc) {
  for (const Item& item : doc.shot().items) {
    if (item.name == "Passer-by") return &item;
  }
  return nullptr;
}
// The slowest and the fastest they go from one frame to the next, from second `from` to second `until`, metres a second.
struct Speeds {
  float least = 1e9f, most = 0;
};
Speeds SpeedsOf(const Item& actor, double from, double until, int fps) {
  Speeds out;
  for (int frame = static_cast<int>(std::ceil(from * fps)); frame + 1 <= until * fps; ++frame) {
    const Stand a = StandOf(actor, frame, fps, MeasuredGaits()), b = StandOf(actor, frame + 1, fps, MeasuredGaits());
    const float speed = std::hypot(b.position[0] - a.position[0], b.position[2] - a.position[2]) * static_cast<float>(fps);
    out.least = std::min(out.least, speed);
    out.most = std::max(out.most, speed);
  }
  return out;
}

// Somebody far off, whom the game moves in only every sixth of its frames, a metre at once: in the film they run. Fails when
// they stand and hop as they were seen. The samples are 27 ms apart.
void TestWhoIsFarOffRunsEvenly() {
  constexpr double kFrame = 0.027;
  const auto recorded = [&](const OtherTrack& track, Document* doc) {
    Recording recording = AWalk(12);
    for (BodySample& sample : recording.body) sample.seconds -= 9;
    recording.movement = "0123456789abcdef";
    recording.others = {track};
    AddRecordedWalk(doc, 0, "player_story000_00", "You", "", recording, MeasuredGaits());
    return PasserBy(*doc);
  };
  OtherTrack runs = APasserBy();
  for (int i = 0; i <= 360; ++i) {
    OtherSample one;
    one.body = At(i * kFrame, 40 + static_cast<float>(i / 6) * 1.1f, 2, 60, 1.5f);
    runs.samples.push_back(one);
  }
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Item* they = recorded(runs, &doc);
  CHECK(they && they->walks.size() == 1);
  if (they && they->walks.size() == 1) {
    const Speeds speeds = SpeedsOf(*they, 0.05, 360 * kFrame - 0.05, fps);
    CHECK(speeds.least > 5 && speeds.most < 9);
    // And each is where they were seen when they came there.
    for (int i = 0; i <= 360; i += 60) {
      const Stand stand = StandOf(*they, i * kFrame * fps, fps, MeasuredGaits());
      CHECK(std::fabs(stand.position[0] - (40 + static_cast<float>(i / 6) * 1.1f)) < 0.15f);
    }
  }
  // With the movement of their body, whose places have the same steps, the take is as it was seen.
  OtherTrack followed = runs;
  followed.movement = 4;
  Document second(GameFilm());
  const Item* moves = recorded(followed, &second);
  CHECK(moves && moves->walks.size() == 1 && moves->walks[0].body.has());
  if (moves && moves->walks.size() == 1) CHECK(SpeedsOf(*moves, 0.05, 9, fps).least < 0.1f && SpeedsOf(*moves, 0.05, 9, fps).most > 30);
  // Who stands for a second between two walks stands, whatever is around it.
  OtherTrack stands = APasserBy();
  for (int i = 0; i <= 300; ++i) {
    OtherSample one;
    const int steps = i < 120 ? i / 6 : i < 160 ? 20 : 20 + (i - 160) / 6;
    one.body = At(i * kFrame, 40 + static_cast<float>(steps) * 0.3f, 2, 60, 1.5f);
    stands.samples.push_back(one);
  }
  Document third(GameFilm());
  const Item* waits = recorded(stands, &third);
  CHECK(waits && waits->walks.size() == 1);
  if (waits && waits->walks.size() == 1) {
    CHECK(SpeedsOf(*waits, 120 * kFrame + 0.03, 160 * kFrame - 0.03, fps).most < 0.05f);
    CHECK(SpeedsOf(*waits, 0.05, 119 * kFrame - 0.15, fps).least > 1);
  }
}

// What a standing is and what only waits for the game.
void TestWithoutFarSteps() {
  const auto seconds = [](const std::vector<BodySample>& samples) {
    std::vector<int> out;
    for (const BodySample& sample : samples) out.push_back(static_cast<int>(std::lround(sample.seconds * 100)));
    return out;
  };
  using Seconds = std::vector<int>;
  const std::vector<BodySample> steps = {At(0, 0, 0, 0),    At(0.03, 0, 0, 0), At(0.06, 1, 0, 0), At(0.09, 1, 0, 0),
                                         At(0.12, 1, 0, 0), At(0.15, 2, 0, 0), At(0.18, 2, 0, 0)};
  CHECK((seconds(WithoutFarSteps(steps)) == Seconds{0, 6, 15, 18}));
  std::vector<BodySample> turned = steps;   // somebody who turns on the spot is seen in each frame
  turned[3].heading = 0.1f;
  turned[4].heading = 0.2f;
  CHECK((seconds(WithoutFarSteps(turned)) == Seconds{0, 6, 9, 12, 15, 18}));
  std::vector<BodySample> creeps = steps;   // and who goes less than a hand's width between two
  for (BodySample& sample : creeps) sample.place[0] *= 0.02f;
  CHECK(WithoutFarSteps(creeps).size() == steps.size());
  CHECK(WithoutFarSteps({}).empty() && WithoutFarSteps({steps[0]}).size() == 1);
}

int main() {
  TestWhatIsSaidOfOneThatIsNotInTheFilm();
  TestTheDoorsMoveAsTheyDid();
  TestTheTyresOfARecording();
  TestTheWindowsOfARecording();
  {
    Document doc(GameFilm());
    Recording rec = ADrive(3);
    for (auto& s : rec.car) s.wheels = {0, {1, 2, -31, -47}, true};
    for (size_t i = 0; i < rec.car.size(); ++i) rec.car[i].rotor = i < 8 ? 0.25f : 1.0f;
    for (size_t i = 0; i < rec.car.size(); ++i)
      rec.car[i].burnout = (i >= 3 && i < 12) || (i >= 16 && i < 25);
    const auto made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", rec, MeasuredGaits());
    Film saved;
    std::string why;
    CHECK(FilmFromText(FilmToText(doc.film()), &saved, &why));
    const auto tracks = BakeDrives(saved.shots.front().items, saved.fps, DriveWorld());
    const auto track = TrackOf(tracks, made.item);
    CHECK(track != nullptr);
    if (track) {
      CHECK(!track->Burning(0));
      const auto w = WheelAt(track->wheels, .25f);
      CHECK(w.valid && w.omega[0] == 1 && w.omega[3] == -47);
      CHECK(!WheelAt(track->wheels, 10).valid);
      // The rotors' speed goes with the recording into the film and back; a run at one speed is two keys.
      CHECK(track->rotors.size() == 4);
      CHECK(RotorAt(track->rotors, 0.1f) == 0.25f && RotorAt(track->rotors, 1.0f) == 1.0f && RotorAt(track->rotors, 10) == -1);
      CHECK(track->RotorSpeed(10) == -1);   // a car's are nobody's business
      CHECK(track->Burning(0.25 * saved.fps));
      CHECK(!track->Burning(0.5 * saved.fps));
      CHECK(track->Burning(0.7 * saved.fps));
      CHECK(!track->Burning(0.95 * saved.fps));
    }
  }
  TestWhoIsFarOffRunsEvenly();
  TestWithoutFarSteps();
  TestAVehicleBlowsUpWhenItDid();
  TestABlastSetByHandStays();
  TestTheTrafficBlowsUpWhenItDid();
  TestTheEngineIsRecordedWithTheDrive();
  TestTheFilmIsAsLongAsTheRecording();
  TestARecordingIsOneBarAndNoKeys();
  TestTheVehicleGoesWhereThePersonDroveIt();
  TestADriveBegunLaterStartsLater();
  TestADriveBegunWithTheRecordingStartsTheFilm();
  TestWhatWasSeenALittleLateIsInTime();
  TestAVehicleStandsAsItStoodBeforeItsDrive();
  TestARecordingOnFootIsAnActorsWalk();
  TestARecordingBringsClothesAndPaint();
  TestARecordingBringsWhatTheyChangedInto();
  TestARecordingBringsTheLooksTheyWereIn();
  TestARecordingKeepsACActorsPerson();
  TestAnEarlierRecordingIsNotCutShort();
  TestADrivenTakeLeavesTheFilmItsLength();
  TestTheFilmIsLongerWhereItFreezes();
  TestARecordingWithNothingInItChangesNothing();
  TestASavedFilmKeepsTheDrive();
  TestThePolicesHelicopterFliesAsAnyOther();
  TestJumpsAreWhereTheyBegan();
  TestAJumpIsPlayedWhenTheFilmGoesOverIt();
  TestARecordedWalkKeepsItsJumps();
  TestADrivesWalksKeepTheirJumps();
  TestAVehicleRollsOnWithoutItsDriver();
  TestARecordingHasItsPlayerView();
  TestTheGunOfARecording();
  TestAThrowIsOfWhatTheHandLetGoOf();
  TestAThrowReachesAsFarAsAnArmThrows();
  TestWhatIsCarriedWithAnEmptyHand();
  TestAShotAtTheFirstFrameIsFiredOnce();
  TestTheLastShotsAreFiredBeforeTheEnd();
  TestEveryShotOfALoopIsFiredEachRound();
  TestADeathWaitsForTheLight();
  TestAnAimAtTheSkyHasAPlace();
  TestAKillHasOneShot();
  TestARecordingKillsWhomItShot();
  TestAVehicleTheDirectorHasNotIsLeftOut();
  return test::Finish("recording_tests");
}
