#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "check.h"
#include "core/drive_plan.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

OtherSample At(double seconds, float x, float y, float z, bool seated = false) {
  OtherSample sample;
  sample.body.seconds = seconds;
  sample.body.place = {x, y, z};
  sample.seated = seated;
  return sample;
}

// Someone walking along +x at 1.5 m/s from `from` seconds for `seconds`, 30 samples a second, `z` across.
OtherTrack APerson(double from, double seconds, float z, const std::string& model = "a_f_y_aa_hiphop_casual_mixed_mid_00") {
  OtherTrack track;
  track.kit = model;
  track.name = "Passer-by";
  for (int i = 0; i <= static_cast<int>(seconds * 30); ++i) {
    const double t = i / 30.0;
    track.samples.push_back(At(from + t, static_cast<float>(t * 1.5), 2, z));
  }
  return track;
}

// A car going along -z at 12 m/s with a driver, `x` across.
OtherTrack ACar(double from, double seconds, float x) {
  OtherTrack track;
  track.vehicle = true;
  track.kit = "Vehicles/Sedans/allander/Allander";
  track.name = "Allander";
  track.driver_kit = "s_m_x_aa_taxidriver_00";
  track.driver_name = "Driver";
  for (int i = 0; i <= static_cast<int>(seconds * 30); ++i) {
    const double t = i / 30.0;
    track.samples.push_back(At(from + t, x, 2, 100 - static_cast<float>(t * 12)));
  }
  return track;
}

Recording AWalk(double seconds) {
  Recording recording;
  recording.seconds = seconds;
  for (int i = 0; i <= static_cast<int>(seconds * 30); ++i) {
    BodySample sample;
    sample.seconds = 3.0 + i / 30.0;
    sample.place = {static_cast<float>(i / 30.0), 2, 0};
    recording.body.push_back(sample);
  }
  return recording;
}

const Item* Find(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

// A person is played only on foot, and only in one piece: a stretch in a vehicle, a gap or a jump no one
// walks (the game putting them elsewhere, seen on 2026-12-16 as 132 m "walked" in 15 s) cuts the track and
// the longest piece is kept. Fails if a seated stretch or a jump is walked.
void APersonIsPlayedOnFootInOnePiece() {
  OtherTrack track = APerson(0, 6, 5);
  for (OtherSample& sample : track.samples) {
    if (sample.body.seconds > 2 && sample.body.seconds < 3) sample.seated = true;
  }
  std::vector<BodySample> part = PlayablePart(track);
  CHECK(part.size() > 2 && part.front().seconds >= 3 && std::fabs(part.back().seconds - 6) < 1e-6);
  // A jump of 40 m in a tick: the piece after it is the longer and is kept.
  OtherTrack jumped = APerson(0, 6, 5);
  for (OtherSample& sample : jumped.samples) {
    if (sample.body.seconds > 1.5) sample.body.place[0] += 40;
  }
  part = PlayablePart(jumped);
  CHECK(!part.empty() && part.front().seconds > 1.5 && part.front().place[0] > 40);
  // A gap of two seconds with no sample cuts it too.
  OtherTrack gapped = APerson(0, 6, 5);
  std::vector<OtherSample> kept;
  for (const OtherSample& sample : gapped.samples) {
    if (sample.body.seconds < 1 || sample.body.seconds > 3) kept.push_back(sample);
  }
  gapped.samples = kept;
  part = PlayablePart(gapped);
  CHECK(!part.empty() && part.front().seconds > 3);
  // Shorter than a second all told: nothing to play.
  CHECK(PlayablePart(APerson(0, 0.8, 5)).empty());
  // A car goes as fast as a car: 12 m/s is no jump for it, and its seated flag means nothing.
  CHECK(PlayablePart(ACar(0, 4, 3)).size() == ACar(0, 4, 3).samples.size());
}

// At most kMostKeptVehicles vehicles and kMostKeptPeople people, those nearest the way the person went
// first. Fails if a far one is kept in place of a near one, or more than the most.
void TheNearestAreKept() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < kMostKeptPeople + 3; ++i) tracks.push_back(APerson(0, 3, 5.0f + static_cast<float>(i) * 4.0f));
  for (int i = 0; i < kMostKeptVehicles + 2; ++i) tracks.push_back(ACar(0, 3, 6.0f + static_cast<float>(i) * 5.0f));
  std::vector<BodySample> path;
  for (int i = 0; i < 90; ++i) {
    BodySample sample;
    sample.seconds = i / 30.0;
    sample.place = {static_cast<float>(i) * 0.05f, 2, 0};
    path.push_back(sample);
  }
  const std::vector<KeptOther> kept = KeptOthers(tracks, path);
  int people = 0, vehicles = 0;
  float farthest_person = 0;
  for (const KeptOther& one : kept) {
    (one.track->vehicle ? vehicles : people) += 1;
    if (!one.track->vehicle) farthest_person = std::max(farthest_person, one.track->samples.front().body.place[2]);
  }
  CHECK(people == kMostKeptPeople && vehicles == kMostKeptVehicles);
  CHECK(farthest_person < 5.0f + kMostKeptPeople * 4.0f);   // the three farthest are left out
  for (size_t i = 1; i < kept.size(); ++i) CHECK(kept[i - 1].nearest <= kept[i].nearest);
}

// The scene comes with the recording, in its one undo step: a vehicle with its drive and its driver
// riding it, a person with a walk, each in the scene only while its take plays, the takes named for the
// recording and starting when each was first seen, a vehicle in the look it was seen in. Fails if a
// passer-by stands in the film before it came or after it went, or the undo leaves some of it.
void TheSceneComesWithTheRecording() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const size_t items = doc.shot().items.size();
  Recording recording = AWalk(10.0);
  recording.others.push_back(ACar(2.0, 5.0, 4));      // came after 2 s, gone after 7
  recording.others.back().parts = {{0xFDB508CBu, 0xD03471E1u}, {0xBC96A7E5u, 0x0750AC6Au}};   // red, a hardtop
  recording.others.push_back(APerson(0.0, 10.0, 6));  // there all along
  recording.others.push_back(APerson(4.0, 0.5, 6));   // too short: left out
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
  CHECK(made.item > 0 && made.others.size() == 3);
  CHECK(doc.shot().items.size() == items + 4);
  const Item* car = nullptr;
  const Item* driver = nullptr;
  const Item* walker = nullptr;
  for (const int id : made.others) {
    const Item* item = Find(doc, id);
    if (!item) continue;
    CHECK(item->passing);
    if (item->kind == ItemKind::Vehicle) car = item;
    else if (item->rides) driver = item;
    else walker = item;
  }
  CHECK(car && car->kit == "Vehicles/Sedans/allander/Allander" && car->drives.size() == 1);
  CHECK(car && car->drives[0].name == made.name && car->drives[0].start == 2 * fps && car->drives[0].take.size() >= 2);
  CHECK(car && std::fabs(car->position[2] - 100) < 1e-3f);
  // In the colours it was seen in (core/vehicle_parts.h): the film makes it so.
  CHECK(car && car->parts.size() == 2 && car->parts[0].item == 0xD03471E1u && car->parts[1].item == 0x0750AC6Au);
  CHECK(driver && car && driver->rides == car->id && driver->seat == 0 && driver->rides_from == 0 && driver->kit == "s_m_x_aa_taxidriver_00");
  CHECK(walker && walker->walks.size() == 1 && walker->walks[0].start == 0 && walker->walks[0].name == made.name && walker->marked);
  const GaitTable gaits = MeasuredGaits();
  if (car && driver && walker) {
    CHECK(!InScene(doc.shot(), *car, 2 * fps - 1, fps, gaits));
    CHECK(InScene(doc.shot(), *car, 2 * fps, fps, gaits) && InScene(doc.shot(), *car, 6 * fps, fps, gaits));
    CHECK(!InScene(doc.shot(), *car, 8 * fps, fps, gaits));
    CHECK(!InScene(doc.shot(), *driver, fps, fps, gaits) && InScene(doc.shot(), *driver, 3 * fps, fps, gaits));
    CHECK(!InScene(doc.shot(), *driver, 8 * fps, fps, gaits));
    CHECK(InScene(doc.shot(), *walker, 0, fps, gaits) && InScene(doc.shot(), *walker, 9 * fps, fps, gaits));
  }
  // The person's own actor is no passer-by: there all along.
  const Item* you = Find(doc, made.item);
  CHECK(you && !you->passing && InScene(doc.shot(), *you, 9.5 * fps, fps, gaits));
  CHECK(doc.shot().length == 10 * fps);
  CHECK(doc.UndoLabel() == "Record");
  CHECK(doc.Undo());
  CHECK(doc.shot().items.size() == items);
}

// Someone found a little into a recording (the recorder looks around in turn) stood where they were found
// from the film's start, and walks from when they were found. Fails if the person pops in late, or walks
// early.
void SomeoneFoundLateWasThereFromTheStart() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = AWalk(6.0);
  recording.others.push_back(APerson(0.6, 5.0, 6));
  recording.others.push_back(ACar(0.6, 5.0, 4));
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
  const Item* walker = nullptr;
  const Item* car = nullptr;
  for (const int id : made.others) {
    const Item* item = Find(doc, id);
    if (item && item->kind == ItemKind::Vehicle) car = item;
    else if (item && !item->rides) walker = item;
  }
  CHECK(walker && walker->walks.size() == 1 && walker->walks[0].start == 0);
  if (walker && !walker->walks.empty() && walker->walks[0].take.size() >= 3) {
    const std::vector<BodyKey>& take = walker->walks[0].take;
    CHECK(take[0].seconds == 0 && std::fabs(take[1].seconds - 0.6f) < 1e-3f);
    CHECK(take[0].place[0] == take[1].place[0] && take[0].place[2] == take[1].place[2]);
  }
  CHECK(car && car->drives.size() == 1 && car->drives[0].start == static_cast<int>(std::lround(0.6 * fps)));
}

// A passer-by's jumps come with its walk, on the walk's clock: one found late jumps as late into it as it was
// found. Fails if the jump is a tick for every frame in the air, or early by the time it was found.
void APassersByJumpComesWithItsWalk() {
  Document doc(GameFilm());
  Recording recording = AWalk(6.0);
  recording.others.push_back(APerson(0.6, 5.0, 6));
  for (OtherSample& sample : recording.others.back().samples) {
    sample.body.jumping = sample.body.seconds >= 2.0 - 1e-9 && sample.body.seconds < 2.5;
  }
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
  const Item* walker = nullptr;
  for (const int id : made.others) {
    const Item* item = Find(doc, id);
    if (item && item->kind == ItemKind::Actor && !item->rides) walker = item;
  }
  CHECK(walker && walker->walks.size() == 1 && walker->walks[0].jumps.size() == 1);
  if (walker && !walker->walks.empty() && !walker->walks[0].jumps.empty()) CHECK(std::fabs(walker->walks[0].jumps[0] - 2.0f) < 1e-3f);
}

// Traffic recorded queued at a crossing: each car of the queue sets off from the spot the one before it
// left, so their marks overlap. Each drives all the same, and none holds another (2026-12-16: three such
// stood held on their marks, each inside the next one's, and the two out of the scene were never made).
// Fails if the baker holds a passer-by on its mark or behind another.
void QueuedTrafficDrivesOneAfterAnother() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = AWalk(8.0);
  recording.others.push_back(ACar(0.0, 4.0, 4));
  recording.others.push_back(ACar(1.0, 4.0, 4));
  recording.others.push_back(ACar(2.0, 4.0, 4));
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
  std::vector<const Item*> cars;
  for (const int id : made.others) {
    const Item* item = Find(doc, id);
    if (item && item->kind == ItemKind::Vehicle) cars.push_back(item);
  }
  CHECK(cars.size() == 3);
  const DriveTracks tracks = BakeDrives(doc.shot().items, fps, DriveWorld{});
  CHECK(tracks.clashes.empty());
  for (const Item* car : cars) {
    const std::shared_ptr<const DriveTrack> track = TrackOf(tracks, car->id);
    CHECK(track && !track->clash.item);
    if (!track || car->drives.empty()) continue;
    // Three seconds into its take it is about 36 m down the street.
    const VehiclePose pose = TrackAt(*track, car->drives[0].start + 3 * fps);
    CHECK(std::fabs(pose.position[2] - (100 - 36)) < 1.5f);
  }
}

// A drive brings its scene too, and a saved film keeps who is a passer-by.
void ADriveBringsItsSceneAndTheFileKeepsIt() {
  Document doc(GameFilm());
  Recording recording;
  recording.seconds = 6;
  for (int i = 0; i <= 180; ++i) {
    BodySample sample;
    sample.seconds = i / 30.0;
    sample.place = {0, 2, 100 - static_cast<float>(i) * 0.3f};
    recording.car.push_back(sample);
  }
  recording.others.push_back(APerson(1.0, 4.0, 90));
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
  CHECK(made.item > 0 && made.others.size() == 1);
  const std::string text = FilmToText(doc.film());
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error));
  int passing = 0, items = 0;
  for (const Item& item : read.shots[0].items) {
    passing += item.passing ? 1 : 0;
    items += item.id == made.others.front() && item.passing && item.walks.size() == 1 && item.walks[0].start == doc.film().fps ? 1 : 0;
  }
  CHECK(passing == 1 && items == 1);
  // A camera never reads as one.
  Document other(GameFilm());
  const int camera = other.AddItem(ItemKind::Camera, "Camera");
  if (Item* edit = other.EditItem(camera, "test")) edit->passing = true;
  Film back;
  CHECK(FilmFromText(FilmToText(other.film()), &back, &error));
  bool seen = false;
  for (const Item& item : back.shots[0].items) {
    if (item.id != camera) continue;
    seen = true;
    CHECK(!item.passing);
  }
  CHECK(seen);
}

// A vehicle that is not a passer-by is always in the scene, and so is an actor that rides it.
void TheFilmsOwnAreAlwaysThere() {
  Document doc(GameFilm());
  const int car = doc.AddItem(ItemKind::Vehicle, "Car");
  const int actor = doc.AddItem(ItemKind::Actor, "Rider");
  if (Item* edit = doc.EditItem(actor, "seat")) {
    edit->rides = car;
    edit->rides_from = 10;
  }
  const GaitTable gaits = MeasuredGaits();
  CHECK(InScene(doc.shot(), *Find(doc, car), 5, doc.film().fps, gaits));
  CHECK(InScene(doc.shot(), *Find(doc, actor), 50, doc.film().fps, gaits));
}

}  // namespace

// A recording as long as the person's (47 s at 30 samples a second, a winding walk, 7 people and 4 cars around it, the
// game's view each tick) comes into the film quickly: it is added with the director's lock held, and the editor draws no
// frame meanwhile (2026-12-18: 1.5 s after each of the person's takes), three such in the film already. Fails if it
// takes more than 250 ms.
void ALongRecordingComesInQuickly() {
  Document doc(GameFilm());
  Recording recording;
  recording.seconds = 47.2;
  for (int i = 0; i <= 47 * 30; ++i) {
    const double t = i / 30.0;
    BodySample sample;
    sample.seconds = t;
    sample.place = {static_cast<float>(t * 1.4), 2, static_cast<float>(std::sin(t * 0.4) * 6.0)};
    sample.heading = static_cast<float>(std::cos(t * 0.4));
    recording.body.push_back(sample);
    PlayedView view;
    view.frame = t;
    view.position[0] = static_cast<float>(t * 1.4 - 3.0);
    view.position[1] = 3.5f;
    view.position[2] = sample.place[2] + 1.0f;
    recording.views.push_back(view);
  }
  for (int i = 0; i < 7; ++i) recording.others.push_back(APerson(0.0, 45.0, 4.0f + static_cast<float>(i) * 2.0f));
  for (int i = 0; i < 4; ++i) recording.others.push_back(ACar(static_cast<double>(i) * 5.0, 30.0, 8.0f + static_cast<float>(i) * 4.0f));
  // Three recordings in the film before it, as in the person's film.
  for (int i = 0; i < 3; ++i) AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
  const auto began = std::chrono::steady_clock::now();
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
  std::printf("a 47 s recording with 11 around it came in in %.1f ms (%zu items in the film)\n", ms, doc.shot().items.size());
  CHECK(made.item > 0 && made.others.size() >= 11);
  CHECK(ms < 250.0);
}

int main() {
  ALongRecordingComesInQuickly();
  APersonIsPlayedOnFootInOnePiece();
  TheNearestAreKept();
  TheSceneComesWithTheRecording();
  QueuedTrafficDrivesOneAfterAnother();
  SomeoneFoundLateWasThereFromTheStart();
  APassersByJumpComesWithItsWalk();
  ADriveBringsItsSceneAndTheFileKeepsIt();
  TheFilmsOwnAreAlwaysThere();
  return test::Finish("recorded_scene_tests");
}
