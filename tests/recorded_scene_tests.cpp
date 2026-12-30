#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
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

// The keys of a take, bit by bit.
std::string BodyKeysText(const std::vector<BodyKey>& take) { return std::string(reinterpret_cast<const char*>(take.data()), take.size() * sizeof(BodyKey)); }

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

// At most kMostVehiclesAtOnce vehicles at one time and kMostKeptPeople people, those nearest the way the person went
// first. Fails if a far one is kept in place of a near one, or more than the most.
void TheNearestAreKept() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < kMostKeptPeople + 3; ++i) tracks.push_back(APerson(0, 3, 5.0f + static_cast<float>(i) * 4.0f));
  for (int i = 0; i < kMostVehiclesAtOnce + 2; ++i) tracks.push_back(ACar(0, 3, 6.0f + static_cast<float>(i) * 5.0f));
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
  CHECK(people == kMostKeptPeople && vehicles == kMostVehiclesAtOnce);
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

// Where AFastCar is at a second of the recording: at 20 m/s along -z, turning a little and climbing.
constexpr double kFast = 20;
float FastZ(double seconds) { return static_cast<float>(100 - kFast * seconds); }

// Such a car, first seen at `from`, 30 samples a second until `until`; with everything of a drive that has a time.
OtherTrack AFastCar(double from, double until, int key) {
  OtherTrack track;
  track.vehicle = true;
  track.key = key;
  track.kit = "Vehicles/Sedans/allander/Allander";
  track.name = "Allander";
  for (int i = 0; from + i / 30.0 <= until + 1e-6; ++i) {
    const double t = from + i / 30.0;
    OtherSample sample = At(t, 4, static_cast<float>(2 + 0.5 * t), FastZ(t));
    sample.body.heading = static_cast<float>(3.1 + 0.2 * t);   // over the half turn
    sample.body.engine = t < 4;
    sample.body.siren = t >= 1 && t < 2;
    sample.body.radio = t < 3;     // on at the first look
    sample.body.burnout = t < 1.5;
    track.samples.push_back(sample);
  }
  const auto doors = [&](double at, uint8_t open) {
    DoorSample sample;
    sample.seconds = at;
    sample.doors.open[0] = open;
    track.doors.push_back(sample);
  };
  doors(from, 0);
  doors(2.5, 0);
  doors(2.6, 100);
  track.damage.tyres = {{from, {}}, {2.2, {1, 0}}};
  track.damage.condition = 7;
  track.damage.found.damage = 0.1f;
  DamageNote worse;
  worse.seconds = 3.2;
  worse.condition = 8;
  worse.found.damage = 0.5f;
  track.damage.later = {worse};
  track.blown = 4.5;
  return track;
}
OtherTrack ASeatIn(int key, int seat, double from, double until) {
  OtherTrack track = APerson(from, until - from, 0);
  track.key = 10 * key + seat;
  track.name = seat == 0 ? "Driver" : "Passenger";
  for (OtherSample& sample : track.samples) {
    sample.seated = true;
    sample.car = key;
    sample.seat = seat;
    sample.body.place = {4, 2, FastZ(sample.body.seconds)};
  }
  return track;
}
bool Near(double a, double b, double within = 1e-3) { return std::fabs(a - b) < within; }

// The recorder came round to a car at 20 m/s a tenth or a fifth of a second into the recording. It is there in the film's first
// picture, on its way, and has everything at its moment. Fails if it is ahead by as much as it was seen late, two to four metres, or
// stands where it was first seen until then.
void ACarSeenALittleLateIsWhereItWas() {
  for (const double from : {0.1, 0.2}) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = AWalk(6.0);
    recording.others = {AFastCar(from, 5, 7), ASeatIn(7, 0, from, 5), ASeatIn(7, 1, from + 0.02, 5)};
    const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
    Film opened;
    std::string error;
    CHECK(FilmFromText(FilmToText(doc.film()), &opened, &error));
    Document again(opened);
    for (const Document* film : {&doc, &again}) {
      const Item* car = Find(*film, made.Of(7));
      CHECK(car && car->drives.size() == 1);
      if (!car || car->drives.empty()) continue;
      const std::shared_ptr<const DriveTrack> track = TrackOf(BakeDrives(film->shot().items, fps, DriveWorld{}), car->id);
      CHECK(track != nullptr);
      if (!track) continue;
      for (const double second : {0.0, 0.05, 0.1, 0.2, 0.3, 1.0, 2.35, 4.0, 4.9}) {
        const VehiclePose pose = TrackAt(*track, second * fps);
        CHECK(Near(pose.position[2], FastZ(second), 0.03) && Near(pose.position[0], 4, 0.01));
        CHECK(Near(pose.position[1] - kVehicleRest, 2 + 0.5 * second, 0.03));
        CHECK(Near(std::remainder(pose.heading - (3.1 + 0.2 * second), 6.283185307), 0, 0.012));
        CHECK(InScene(film->shot(), *car, second * fps, fps, MeasuredGaits()));
      }
      for (const int rider : {made.Of(70), made.Of(71)}) {
        const Item* they = Find(*film, rider);
        CHECK(they && they->rides == car->id && they->rides_from == 0 && they->walks.empty());
        if (they) CHECK(InScene(film->shot(), *they, 0, fps, MeasuredGaits()) && InScene(film->shot(), *they, 4 * fps, fps, MeasuredGaits()));
      }
      const Drive& drive = car->drives[0];
      const float tick = 1 / 30.0f + 1e-3f;   // of the samples
      CHECK(drive.start == 0 && Near(drive.take.back().seconds, 5, tick));
      CHECK(car->cues.size() == 1 && car->cues[0].frame == static_cast<int>(std::lround(4.5 * fps)) && Near(track->blown, 4.5 * fps));
      CHECK(DoorsAt(track->doors, 0).AllShut() && DoorsAt(track->doors, 2.49f).AllShut() && DoorsAt(track->doors, 2.61f).open[0] == 100);
      CHECK(TyresAt(track->tyres, 2.19f).flat == 0 && TyresAt(track->tyres, 2.21f).flat == 1);
      CHECK(drive.condition == 7 && drive.later_damage.size() == 1 && Near(drive.later_damage[0].seconds, 3.2));
      CHECK(!track->EngineOff(0) && !track->EngineOff(3.99 * fps) && track->EngineOff((4 + tick) * fps));
      CHECK(!track->SirenOn(0.99 * fps) && track->SirenOn((1 + tick) * fps) && track->SirenOn(1.99 * fps) && !track->SirenOn((2 + tick) * fps));
      // What was so at the first look was so before it.
      CHECK(track->RadioOn(0) && track->RadioOn(2.99 * fps) && !track->RadioOn((3 + tick) * fps));
      CHECK(track->Burning(0) && track->Burning(1.49 * fps) && !track->Burning((1.5 + tick) * fps));
    }
  }
}

// One that stood until the first look at it stands there before that, though somebody drives it off at once.
void WhatStoodUntilTheFirstLookStandsBeforeIt() {
  Document doc(GameFilm());
  Recording recording = AWalk(6.0);
  recording.others = {AFastCar(0.2, 5, 7)};
  recording.others[0].stood = true;
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
  const std::shared_ptr<const DriveTrack> track = TrackOf(BakeDrives(doc.shot().items, doc.film().fps, DriveWorld{}), made.Of(7));
  CHECK(track != nullptr);
  if (!track) return;
  for (const double second : {0.0, 0.1, 0.2, 1.0, 4.0}) {
    CHECK(Near(TrackAt(*track, second * doc.film().fps).position[2], FastZ(std::max(second, 0.2)), 0.03));
  }
}

// Fails if a car that was there with the first look at the recording's start, or one that came later, is any other than it was.
void OneSeenAtTheStartOrLaterBeginsWithItsFirstSample() {
  for (const double from : {0.0, 0.3}) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = AWalk(6.0);
    recording.others = {AFastCar(from, 5, 7), APerson(from, 5, 6)};
    recording.others.back().key = 8;
    const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
    const Item* car = Find(doc, made.Of(7));
    const Item* walker = Find(doc, made.Of(8));
    CHECK(car && car->drives.size() == 1 && walker && walker->walks.size() == 1);
    if (!car || car->drives.empty() || !walker || walker->walks.empty()) continue;
    std::vector<BodySample> went;
    for (const OtherSample& sample : recording.others[0].samples) went.push_back(sample.body);
    const Drive& drive = car->drives[0];
    CHECK(drive.start == static_cast<int>(std::lround(from * fps)));
    CHECK(BodyKeysText(drive.take) == BodyKeysText(KeysOfBody(went)));
    CHECK(car->position[2] == went.front().place[2]);
    CHECK(car->cues.size() == 1 && car->cues[0].frame == static_cast<int>(std::lround(4.5 * fps)));
    CHECK(drive.doors.size() == 3 && drive.doors[2].time == static_cast<float>(2.6 - from));
    CHECK(drive.tyres.size() == 2 && drive.tyres[1].time == static_cast<float>(2.2 - from));
    CHECK(walker->walks[0].start == 0 && walker->walks[0].body.held_until < 0 && walker->position[0] == 0);
  }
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

// Of a vehicle that was there twice the film has the piece in which it was hit, though the other is longer.
void ThePieceItWasHitInIsPlayed() {
  OtherTrack track = ACar(1, 3, 5);
  const OtherTrack again = ACar(10, 6, 5);
  track.samples.insert(track.samples.end(), again.samples.begin(), again.samples.end());
  CHECK(PlayablePart(track).front().seconds >= 10 && PlayablePart(track, 12).front().seconds >= 10);
  const std::vector<BodySample> hit = PlayablePart(track, 2);
  CHECK(!hit.empty() && hit.front().seconds < 1.1 && hit.back().seconds < 4.1);
  CHECK(PlayablePart(track, 7).front().seconds >= 10);   // it was not seen then
}

// A drive through more traffic than a film has, all of it near for longer than the one that waits ahead and is run into. The film has that one,
// and as many as ever. Fails if it is left out, as it was: the person's vehicle was stopped by nothing.
void WhatThePersonRanIntoIsInTheFilm() {
  for (const bool rams : {true, false}) {
    Recording recording;
    recording.seconds = 8;
    recording.car_kit = "Vehicles/Sports/banshee/Banshee";
    float z = 100;
    for (int i = 0; i <= 240; ++i) {   // 15 m/s; at the fourth second they lose 9 of it at once
      BodySample sample;
      sample.seconds = 3 + i / 30.0;   // the recorder's clock
      sample.place = {0, 2, z};
      recording.car.push_back(sample);
      z -= (i < 120 || !rams ? 15.0f : 6.0f) / 30.0f;
    }
    for (int i = 0; i < kMostKeptVehicles + 5; ++i) {   // beside them all the way
      OtherTrack beside = ACar(0, 8, 6);
      beside.key = i;
      for (OtherSample& sample : beside.samples) sample.body.place = {6.0f, 2, 100 - static_cast<float>(sample.body.seconds) * 12 - static_cast<float>(i) * 0.1f};
      recording.others.push_back(beside);
    }
    OtherTrack ahead = ACar(3, 1.5, 0);
    ahead.key = 500;
    ahead.name = "Ahead";
    for (OtherSample& sample : ahead.samples) {
      const float pushed = rams ? std::fmax(0.0f, static_cast<float>(sample.body.seconds) - 4) * 8 : 0.0f;
      sample.body.place = {rams ? 0.0f : 7.0f, 2, 40 - 4.6f - pushed};
    }
    recording.others.push_back(ahead);
    Document doc(GameFilm());
    const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
    int vehicles = 0, hit = 0;
    for (const int id : made.others) {
      const Item* item = Find(doc, id);
      if (!item || item->kind != ItemKind::Vehicle) continue;
      ++vehicles;
      hit += item->name.rfind("Ahead", 0) == 0 ? 1 : 0;
    }
    CHECK(vehicles == kMostKeptVehicles);
    CHECK(hit == (rams ? 1 : 0));
    CHECK(made.kept.hit_vehicles == (rams ? 1 : 0) && made.kept.more_hit == 0 && made.kept.more_vehicles == 6);
  }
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

// The person standing still for `seconds`.
std::vector<BodySample> Stands(double seconds) {
  std::vector<BodySample> path;
  for (int i = 0; i <= static_cast<int>(seconds * 10); ++i) {
    BodySample sample;
    sample.seconds = 500 + i / 10.0;   // the recorder's clock
    sample.place = {0, 2, 0};
    path.push_back(sample);
  }
  return path;
}

// A car that goes round 40 m away for the whole of it stays, whatever passes for two seconds close by. Fails if the
// nearest approach alone decides.
void WhoIsThereLongestIsKept() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < kMostKeptVehicles + 5; ++i) tracks.push_back(ACar(i * 2.0, 2, 5.0f + static_cast<float>(i) * 0.1f));
  OtherTrack stays = ACar(0, 60, 0);
  for (OtherSample& sample : stays.samples) {
    const float at = static_cast<float>(sample.body.seconds) * 0.25f;
    sample.body.place = {40 * std::cos(at), 2, 40 * std::sin(at)};
  }
  tracks.push_back(stays);
  KeptCount count;
  const std::vector<KeptOther> kept = KeptOthers(tracks, Stands(60), {}, {}, {}, &count);
  CHECK(std::any_of(kept.begin(), kept.end(), [&](const KeptOther& one) { return one.track == &tracks.back(); }));
  CHECK(count.vehicles == kMostKeptVehicles && count.more_vehicles == 6 && count.short_vehicles == 0);
}

// A crowd in the first minute does not take the places of the few that come by later, far off as they are.
void NoPartOfItIsLeftEmpty() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < 80; ++i) tracks.push_back(ACar(i * 0.5, 8, 5.0f + static_cast<float>(i % 7)));
  const size_t crowd = tracks.size();
  for (int i = 0; i < 5; ++i) tracks.push_back(ACar(70 + i * 40, 8, 90));
  tracks.push_back(ACar(100, 0.5, 5));   // too short a time
  KeptCount count;
  const std::vector<KeptOther> kept = KeptOthers(tracks, Stands(300), {}, {}, {}, &count);
  size_t late = 0;
  for (const KeptOther& one : kept) late += one.track >= &tracks[crowd] ? 1 : 0;
  CHECK(late == 5);
  CHECK(count.vehicles + count.more_vehicles + count.short_vehicles == static_cast<int>(tracks.size()) && count.short_vehicles == 1);
}

// The recorder has cars from 250 m on: 150 that drive far down the street for the whole of it take no place of the 90 that come by. What
// is left is theirs, and a police car's is its own however far off it is. Fails when only how long and how near one was decides.
void FarOnesHaveWhatIsLeft() {
  for (const int near_ones : {90, 10}) {
    std::vector<OtherTrack> tracks;
    for (int i = 0; i < 150; ++i) {
      OtherTrack far_off = ACar(0, 60, 0);
      for (OtherSample& sample : far_off.samples) {
        const float at = static_cast<float>(sample.body.seconds) * 0.1f + static_cast<float>(i), away = 105.0f + static_cast<float>(i % 100);
        sample.body.place = {away * std::cos(at), 2, away * std::sin(at)};
      }
      tracks.push_back(far_off);
    }
    tracks[77].police = true;
    const size_t far_ones = tracks.size();
    for (int i = 0; i < near_ones; ++i) tracks.push_back(ACar(i * 0.6, 4, 40.0f + static_cast<float>(i % 40)));
    KeptCount count;
    int near_kept = 0;
    bool police = false;
    for (const KeptOther& one : KeptOthers(tracks, Stands(60), {}, {}, {}, &count)) {
      near_kept += one.track >= &tracks[far_ones] ? 1 : 0;
      police = police || one.track == &tracks[77];
    }
    CHECK((near_ones > kMostKeptVehicles ? count.vehicles == kMostKeptVehicles : count.vehicles >= kMostVehiclesAtOnce) && police);
    CHECK(near_kept == std::min(near_ones, kMostKeptVehicles - 1));
  }
}

// A minute of heavy traffic: forty come by, twelve at a time, each with who drives it and every second one with somebody beside them. All
// are in the film, for as long as they were there. Fails with a number for the whole recording alone, which was twenty.
void HeavyTrafficIsThereAsItWas() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < 40; ++i) {
    tracks.push_back(ACar(i, 12, 10.0f + static_cast<float>(i)));
    tracks.back().key = i;
    if (i % 2) continue;
    tracks.push_back(APerson(i, 12, 10));
    for (OtherSample& sample : tracks.back().samples) {
      sample.seated = true;
      sample.car = i;
      sample.seat = 1;
    }
  }
  KeptCount count;
  const std::vector<KeptOther> kept = KeptOthers(tracks, Stands(52), {}, {}, {}, &count);
  CHECK(count.vehicles == 40 && count.more_vehicles == 0 && count.people == 20 && count.lost_people == 0);
  for (const KeptOther& one : kept) {
    if (one.track->vehicle) CHECK(one.part.size() == one.track->samples.size());
  }
}

// Seventy that drive around for a whole minute are more than there are at one time in a film: the nearest are in it, each for all of it.
// The police's and one the person shot at are among them however far off, and who comes by alone when the others are gone. Fails when only
// the number for the whole recording counts.
void NoMoreAtOneTimeThanAFilmHas() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < 70; ++i) {
    OtherTrack round = ACar(0, 60, 0);
    for (OtherSample& sample : round.samples) {
      const float at = static_cast<float>(sample.body.seconds) * 0.2f, away = 20.0f + static_cast<float>(i);
      sample.body.place = {away * std::cos(at), 2, away * std::sin(at)};
    }
    round.key = i;
    tracks.push_back(round);
  }
  tracks[69].police = true;
  tracks.push_back(ACar(80, 8, 30));
  GunSample shot;
  shot.seconds = 5;
  shot.shooting = true;
  shot.target = 68;
  KeptCount count;
  const std::vector<KeptOther> kept = KeptOthers(tracks, Stands(100), {shot}, {}, {}, &count);
  CHECK(count.vehicles == kMostVehiclesAtOnce + 1);
  for (const KeptOther& one : kept) {
    const int which = static_cast<int>(one.track - tracks.data());
    CHECK((which < kMostVehiclesAtOnce - 2 || which >= 68) && one.part.size() == one.track->samples.size());
  }
}

// A jam: as many as there are at one time in a film wait 60 to 95 m off for a minute, and eight drive past in front of them for ten seconds
// each. All eight are in the film. Fails when the number at one time counts for them too: those that wait are there for longer.
void WhoComesPastAJamIsThere() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < 8; ++i) tracks.push_back(ACar(1 + i * 7, 10, 5));
  for (int i = 0; i < kMostVehiclesAtOnce; ++i) {
    tracks.push_back(ACar(0, 65, 60 + static_cast<float>(i % 36)));
    for (OtherSample& sample : tracks.back().samples) sample.body.place[2] = 0;
  }
  KeptCount count;
  int past = 0;
  for (const KeptOther& one : KeptOthers(tracks, Stands(65), {}, {}, {}, &count)) past += one.track - tracks.data() < 8 ? 1 : 0;
  CHECK(past == 8 && count.vehicles == std::min(kMostVehiclesAtOnce + 8, kMostKeptVehicles));
}

// The person drives at 15 m/s: one at the same speed `ahead` of them or behind, or one that comes the other way and passes them at second
// `meets`, 4 m beside.
OtherTrack OnTheSameRoad(double seconds, float ahead, double meets = -1) {
  OtherTrack track = ACar(0, seconds, 0);
  for (OtherSample& sample : track.samples) {
    const float at = static_cast<float>(sample.body.seconds);
    sample.body.place = {0, 2, -15 * at - ahead};
    if (meets >= 0) sample.body.place = {4, 2, 15 * at - 30 * static_cast<float>(meets)};
  }
  const auto gone = [&](const OtherSample& sample) { return meets >= 0 && std::fabs(sample.body.seconds - meets) > 5; };
  track.samples.erase(std::remove_if(track.samples.begin(), track.samples.end(), gone), track.samples.end());
  return track;
}

// Near is who was near at the time. Of those that keep far ahead of the person or behind them on the same road, over the places they come
// to or come from, none takes a place of those that pass, the police neither. Fails when any place of the way counts at any time.
void WhoDrivesFarAheadNeverWasNear() {
  const auto drives = [](double seconds) {
    std::vector<BodySample> path = Stands(seconds);
    for (BodySample& sample : path) sample.place[2] = -15 * static_cast<float>(sample.seconds - 500);
    return path;
  };
  for (const bool police : {false, true}) {
    std::vector<OtherTrack> tracks;
    for (int i = 0; i < 23; ++i) tracks.push_back(OnTheSameRoad(60, (i % 2 ? -1.0f : 1.0f) * (110.0f + static_cast<float>(i) * 5)));
    const size_t far_ones = tracks.size();
    for (int i = 0; i < kMostKeptVehicles + 9; ++i) tracks.push_back(OnTheSameRoad(60, 0, i * 58.0 / (kMostKeptVehicles + 9)));
    for (OtherTrack& track : tracks) track.police = police;
    int near_kept = 0;
    for (const KeptOther& one : KeptOthers(tracks, drives(60))) near_kept += one.track >= &tracks[far_ones] && one.nearest < 6 ? 1 : 0;
    CHECK(near_kept == kMostKeptVehicles);
  }
  // In an hour on the road one that stands beside it was as near as it stood, however many places the way has.
  std::vector<OtherTrack> stands = {ACar(1003, 14, 5)};
  for (OtherSample& sample : stands[0].samples) sample.body.place[2] = -15 * 1010.0f;
  const std::vector<KeptOther> kept = KeptOthers(stands, drives(3600));
  CHECK(kept.size() == 1 && kept[0].nearest < 6);
}

// However full the street was and however often it is recorded, a film has no more of them than the game was seen to hold:
// the drivers nobody saw are counted, and a second recording brings fewer.
void NeverTooManyOfThem() {
  Document doc(GameFilm());
  constexpr int kCars = 2 * kMostVehiclesAtOnce + 10;
  int before = 0;
  for (int take = 0; take < 6; ++take) {
    Recording recording = AWalk(20);
    for (int i = 0; i < kCars; ++i) {   // half of them come when the others are gone
      const double from = i % 2 * 10;
      recording.others.push_back(ACar(from, 8, 5.0f + static_cast<float>(i)));
      recording.others.back().key = i;
      recording.others.push_back(APerson(0, 18, 5.0f + static_cast<float>(i)));
      OtherTrack passenger = APerson(from, 8, 5);
      for (OtherSample& sample : passenger.samples) {
        sample.seated = true;
        sample.car = i;
        sample.seat = 2;
      }
      recording.others.push_back(passenger);
    }
    const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You " + std::to_string(take), "Lucia", recording, MeasuredGaits());
    int vehicles = 0, walkers = 0, riders = 0, passing = 0;
    for (const int id : made.others) {
      const Item* item = Find(doc, id);
      if (!item) continue;
      if (item->kind == ItemKind::Vehicle) ++vehicles;
      else ++(item->rides ? riders : walkers);
    }
    for (const Item& item : doc.shot().items) passing += item.passing ? 1 : 0;
    if (take == 0) CHECK(vehicles == kMostKeptVehicles && walkers == kMostKeptPeople && riders == kMostKeptRiders);
    // Whoever is on foot in the second has what its traffic leaves, so that there is something of each kind for the third.
    if (take == 1) CHECK(vehicles == kMostFurtherVehicles && walkers == 10 && riders == kMostFurtherRiders);
    if (take == 2) CHECK(2 * vehicles >= kMostFurtherVehicles && walkers >= 5 && 2 * riders >= kMostFurtherRiders);
    CHECK(passing < kMostPassingInAFilm + kMostFurtherVehicles + kMostFurtherPeople + kMostFurtherRiders);
    CHECK(made.kept.vehicles == vehicles);
    CHECK(made.kept.more_vehicles == kCars - vehicles);
    before = passing;
  }
  CHECK(before >= kMostPassingInAFilm);
}

// Fights recorded one after the other into one film: each brings who fought and their vehicles, up to the most a film ever
// has.
void AFilmOfFightsHasAnEnd() {
  Document doc(GameFilm());
  constexpr int kFighters = 40, kCars = 13;
  int left_out = 0;
  for (int take = 0; take < 5; ++take) {
    Recording recording = AWalk(20);
    for (int i = 0; i < kFighters; ++i) {
      OtherTrack one = APerson(0, 18, 5.0f + static_cast<float>(i));
      one.key = i;
      one.fought = true;
      if (i % 4 == 0) one.died = 9;
      if (i % 4 == 1) {
        one.gun.resize(1);
        one.gun[0].seconds = 4;
        one.gun[0].shooting = true;
      }
      if (i < kCars) {
        for (OtherSample& sample : one.samples) {
          sample.seated = true;
          sample.car = 100 + i;
          sample.seat = 0;
        }
      }
      recording.others.push_back(one);
    }
    for (int i = 0; i < kCars; ++i) {
      recording.others.push_back(ACar(0, 18, 5.0f + static_cast<float>(i)));
      recording.others.back().driver_kit.clear();
      recording.others.back().key = 100 + i;
    }
    for (int i = 0; i < 30; ++i) recording.others.push_back(APerson(0, 18, 3));
    const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You " + std::to_string(take), "Lucia", recording, MeasuredGaits());
    const auto passing = std::count_if(doc.shot().items.begin(), doc.shot().items.end(), [](const Item& item) { return item.passing; });
    CHECK(passing <= kMostInAFilm);
    CHECK(made.kept.people + made.kept.more_people + made.kept.lost_people + made.kept.short_people == kFighters + 30);
    if (take == 0) CHECK(made.kept.more_fighters == 0 && made.kept.people >= kFighters && made.kept.vehicles >= kCars);
    left_out += made.kept.more_fighters;
  }
  CHECK(left_out > 0);
}

// With too little room those who died, shot or were shot at stay before those only aimed at, the nearest first, and with a
// driver their vehicle; who goes with the person always does.
void WhoFoughtMostIsKeptFirst() {
  std::vector<OtherTrack> tracks;
  std::vector<GunSample> gun;
  // The farther off, the more they had to do with it; the last in a vehicle.
  for (int i = 0; i < 12; ++i) {
    OtherTrack one = APerson(0, 8, 5.0f + static_cast<float>(i));
    one.key = i;
    one.fought = true;
    if (i == 6 || i == 10) one.died = 5;
    if (i == 7) {
      one.gun.resize(1);
      one.gun[0].shooting = true;
    }
    if (i == 8 || i == 9) {
      gun.emplace_back();
      gun.back().target = i;
      gun.back().shooting = i == 9;
      gun.back().aiming = true;
    }
    if (i == 11) one.died = 5;
    if (i == 11) {
      for (OtherSample& sample : one.samples) {
        sample.seated = true;
        sample.car = 50;
        sample.seat = 0;
      }
    }
    tracks.push_back(one);
  }
  tracks.push_back(ACar(0, 8, 16));
  tracks.back().driver_kit.clear();
  tracks.back().key = 50;
  OtherTrack company = APerson(0, 8, 90);
  company.key = 60;
  company.with = true;
  tracks.push_back(company);
  const auto kept_of = [&](int most) {
    KeptRoom room;
    room.most = most;
    KeptCount count;
    std::vector<int> keys;
    for (const KeptOther& one : KeptOthers(tracks, Stands(8), gun, {}, room, &count)) keys.push_back(one.track->key);
    std::sort(keys.begin(), keys.end());
    CHECK(static_cast<int>(keys.size()) <= most && static_cast<int>(keys.size()) == count.people + count.vehicles);
    CHECK(count.people + count.more_people == 13 && count.vehicles + count.more_vehicles == 1);
    return keys;
  };
  CHECK((kept_of(3) == std::vector<int>{6, 7, 60}));
  CHECK((kept_of(5) == std::vector<int>{6, 7, 9, 10, 60}));
  CHECK((kept_of(7) == std::vector<int>{6, 7, 9, 10, 11, 50, 60}));
  CHECK((kept_of(9) == std::vector<int>{0, 1, 6, 7, 9, 10, 11, 50, 60}));
  CHECK(kept_of(14).size() == 14);
}

// What the scene needs first is made first: those in it, those to come, the soonest first, and those that were.
void WhatIsNeededFirst() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = AWalk(20);
  recording.others = {ACar(2, 3, 9), ACar(8, 4, 9), ACar(14, 4, 9)};
  for (OtherTrack& car : recording.others) car.driver_kit.clear();
  AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
  std::vector<std::pair<double, double>> needed;   // by the frame it comes in
  for (const Item& item : doc.shot().items) {
    const double in = NeededIn(doc.shot(), item, 9.0 * fps, fps, MeasuredGaits());
    if (item.kind == ItemKind::Actor) CHECK(in < 0);
    if (item.kind == ItemKind::Vehicle) needed.emplace_back(item.drives.front().start, in);
  }
  std::sort(needed.begin(), needed.end());
  CHECK(needed.size() == 3 && needed[1].second < 0 && needed[2].second == 5.0 * fps && needed[0].second > 1e8);
  // Workspace [7s, 13s] includes the middle car [8..12s] and the lead actor, and excludes [2..5s] and [14..18s].
  int in_ws_cars = 0;
  for (const Item& item : doc.shot().items) {
    if (item.kind == ItemKind::Vehicle && InWorkspace(doc.shot(), item, 7.0 * fps, 13.0 * fps, fps, MeasuredGaits())) ++in_ws_cars;
  }
  CHECK(in_ws_cars == 1);
}

// Ten minutes of a full street: hundreds of them, some for a minute.
void AFullStreetComesInQuickly() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < 300; ++i) tracks.push_back(ACar(i * 2.0, 40, 5.0f + static_cast<float>(i % 60)));
  for (int i = 0; i < 300; ++i) tracks.push_back(APerson(i * 2.0, 40, 5.0f + static_cast<float>(i % 60)));
  const std::vector<BodySample> path = Stands(640);
  const auto from = std::chrono::steady_clock::now();
  const std::vector<KeptOther> kept = KeptOthers(tracks, path);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
  std::printf("  600 of them, %zu kept in %.0f ms\n", kept.size(), ms);
  CHECK(ms < 1000);
}

// The person jumps out after two seconds and the vehicle rolls on by itself: who is around is looked for where the person
// is, not at the vehicle. The same for one of the other vehicles they were in.
void WhoIsAroundIsLookedForWhereThePersonIs() {
  for (const bool other : {false, true}) {
    Document doc(GameFilm());
    Recording recording;
    recording.seconds = 20;
    std::vector<BodySample> rolls;
    for (int i = 0; i <= 200; ++i) {
      BodySample sample;
      sample.seconds = 500 + i / 10.0;
      sample.place = {0, 2, 0};
      if (i > 20) recording.body.push_back(sample);
      else recording.seats.push_back({sample.seconds, other ? 0 : -1, 0});
      sample.place[0] = static_cast<float>(i) * 2.0f;
      if (i > 20) sample.place[0] = std::min(sample.place[0], 200.0f);
      rolls.push_back(sample);
    }
    if (other) {
      recording.other_cars.resize(1);
      recording.other_cars[0].samples = rolls;
    } else {
      recording.car = rolls;
    }
    for (int i = 0; i < 80; ++i) {
      recording.others.push_back(APerson(11, 9, 3.0f + static_cast<float>(i) * 0.1f));
      for (OtherSample& sample : recording.others.back().samples) sample.body.place[0] += 200;
    }
    recording.others.push_back(APerson(11, 9, 4));
    recording.others.back().name = "Beside them";
    AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
    const std::vector<Item>& items = doc.shot().items;
    CHECK(std::any_of(items.begin(), items.end(), [](const Item& item) { return item.name == "Beside them"; }));
  }
}

// A car that stands at `x`, seen between two seconds, with nobody in it.
OtherTrack AStandingCar(double from, double until, float x, int key = -1) {
  OtherTrack track;
  track.vehicle = true;
  track.key = key;
  track.kit = "Vehicles/Sedans/allander/Allander";
  track.name = "Allander";
  for (int i = 0; from + i / 30.0 <= until + 1e-6; ++i) track.samples.push_back(At(from + i / 30.0, x, 2, 40));
  return track;
}

// How long each of the vehicles of a recording of 20 seconds is there, in the order they were given (by `nearest` they are not).
std::vector<std::pair<double, double>> ThereFor(const std::vector<OtherTrack>& tracks, const std::vector<BodySample>& path = AWalk(20).body) {
  std::vector<BodySample> way = path;
  for (BodySample& sample : way) sample.seconds -= 3;   // AWalk begins at the third second of the clock
  std::vector<KeptOther> kept = KeptOthers(tracks, way);
  StandOn(&kept, way, 20);
  std::vector<std::pair<double, double>> there;
  for (const OtherTrack& track : tracks) {
    for (const KeptOther& one : kept) {
      if (one.track == &track && track.vehicle) there.push_back({one.part.front().seconds, one.part.back().seconds});
    }
  }
  return there;
}
bool Is(const std::pair<double, double>& one, double from, double until) { return std::fabs(one.first - from) < 0.05 && std::fabs(one.second - until) < 0.05; }

// Fails if a standing car comes into the scene when it was first seen, or goes when the game took it away.
void WhatStoodStandsOn() {
  std::vector<OtherTrack> tracks = {AStandingCar(5, 12, 0)};
  CHECK(Is(ThereFor(tracks)[0], 0, 20));
  // The game made it while the recorder looked at its place: there from then on.
  tracks[0].came = true;
  CHECK(Is(ThereFor(tracks)[0], 5, 20));
  tracks[0].came = false;
  // It drove, and stood at last: there to the end, but not from the start. The other way round neither.
  OtherTrack stops = ACar(4, 6, 50);
  for (int i = 1; i <= 60; ++i) {
    stops.samples.push_back(stops.samples.back());
    stops.samples.back().body.seconds += 1 / 30.0;
  }
  CHECK(Is(ThereFor({stops})[0], 4, 20));
  OtherTrack starts = AStandingCar(5, 8, 0);
  for (int i = 1; i <= 90; ++i) starts.samples.push_back(At(8 + i / 30.0, static_cast<float>(i) * 0.4f, 2, 40));
  CHECK(Is(ThereFor({starts})[0], 5, 11));
  CHECK(Is(ThereFor({ACar(4, 6, 50)})[0], 4, 10));
  // A wreck, one that blew up and one that fell through the world are there as they were seen.
  tracks[0].wreck = true;
  CHECK(Is(ThereFor(tracks)[0], 5, 12));
  tracks[0].wreck = false;
  tracks[0].blown = 11;
  CHECK(Is(ThereFor(tracks)[0], 5, 12));
  OtherTrack fell = AStandingCar(5, 12, 0);
  for (OtherSample& sample : fell.samples) sample.body.place[1] = sample.body.seconds < 10 ? 2.0f : std::max(-3.0f, 2.0f - static_cast<float>(sample.body.seconds - 10) * 8);
  CHECK(Is(ThereFor({fell})[0], 5, 12));
}

// A car stands there from the start and to the end of the recording, but its horn sounds only as long as it was heard: not for the
// 20 s after it was seen last, and not in the half second before it was seen first.
void ItsHornIsNotCarriedAlong() {
  struct Case { double from, until, on, off; };
  for (const Case& one : {Case{5, 20, 19, 20}, Case{0.5, 15, 0.5, 2}}) {
    Recording recording = AWalk(40);
    OtherTrack car = AStandingCar(one.from, one.until, 0);
    for (OtherSample& sample : car.samples) sample.body.horn = sample.body.seconds > one.on - 0.01 && sample.body.seconds < one.off + 0.01;
    recording.others.push_back(car);
    Document doc(GameFilm());
    AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
    const Drive* drive = nullptr;
    for (const Item& item : doc.shot().items) {
      if (item.kind == ItemKind::Vehicle && item.drives.size() == 1) drive = &item.drives[0];
    }
    CHECK(drive && drive->start == 0 && drive->take.back().seconds > 39.9f && drive->horn_on.size() == 2);
    if (!drive || drive->horn_on.size() != 2) continue;
    CHECK(std::fabs(drive->horn_on[0] - one.on) < 0.05 && std::fabs(drive->horn_on[1] - one.off) < 0.05);
  }
}

// Fails if two are solid in one place.
void NobodyDrivesThroughWhatStands() {
  // ACar comes by 40 on z at 5 seconds into its drive.
  const auto beside = [](double from, float x) { return ThereFor({AStandingCar(9, 12, 0), ACar(from, 7, x)})[0]; };
  CHECK(Is(beside(1, 0), 9, 20));       // before it was seen
  CHECK(Is(beside(1, 3.5f), 0, 20));    // in the next lane
  CHECK(Is(beside(11, 0), 0, 12));      // after it
  // Another stood there later.
  const std::vector<std::pair<double, double>> both = ThereFor({AStandingCar(2, 6, 0), AStandingCar(12, 16, 0.4f)});
  CHECK(Is(both[0], 0, 6) && Is(both[1], 12, 20));
  // The person's own way.
  std::vector<BodySample> path = AWalk(20).body;
  for (BodySample& sample : path) sample.place = {0, 2, static_cast<float>((sample.seconds - 3) * 20)};
  CHECK(Is(ThereFor({AStandingCar(9, 12, 0)}, path)[0], 9, 20));
  for (BodySample& sample : path) sample.place[1] = 9;   // over a bridge
  CHECK(Is(ThereFor({AStandingCar(9, 12, 0)}, path)[0], 0, 20));
}

// ... and in the film it is in the scene all along, its doors and its engine as they were at first and at last.
void WhatStandsIsInTheWholeFilm() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = AWalk(20);
  OtherTrack car = AStandingCar(5, 12, 0, 1);
  DoorSample open;
  open.seconds = 5;
  open.doors.open[0] = 200;
  car.doors = {open};
  for (OtherSample& sample : car.samples) sample.body.engine = sample.body.seconds < 10;
  recording.others = {car};
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
  const Item* item = Find(doc, made.Of(1));
  CHECK(item && item->passing && item->drives.size() == 1);
  if (!item || item->drives.empty()) return;
  for (const int second : {0, 3, 8, 14, 20}) CHECK(InScene(doc.shot(), *item, second * fps, fps, MeasuredGaits()));
  const Drive& drive = item->drives[0];
  CHECK(drive.start == 0 && drive.take.size() >= 2);
  for (const BodyKey& key : drive.take) CHECK(key.place == drive.take.front().place);
  CHECK(DoorsAt(drive.doors, 0).open[0] == 200 && DoorsAt(drive.doors, 18).open[0] == 200);
  CHECK(drive.engine_off.size() == 2 && std::fabs(drive.engine_off[0] - 10) < 0.05f && std::fabs(drive.engine_off[1] - 20) < 0.05f);
  CHECK(std::none_of(doc.shot().items.begin(), doc.shot().items.end(), [&](const Item& one) { return one.rides == item->id; }));
}

// Somebody by the name of `name`, on the seats of vehicles as `rides` has them, a vehicle's key and a seat, for 30 samples each.
OtherTrack ARider(const std::string& name, const std::vector<std::pair<int, int>>& rides) {
  OtherTrack track;
  track.name = name;
  for (const auto& [car, seat] : rides) {
    for (int i = 0; i < 30; ++i) {
      track.samples.push_back(At(static_cast<double>(track.samples.size()) / 30.0, 0, 2, 0, car >= 0));
      track.samples.back().car = car;
      track.samples.back().seat = seat;
    }
  }
  return track;
}

// Fails if the name of a vehicle's driver is not that of the first of the people who sat at its wheel at some time.
void TheFirstAtTheWheelIsTheDriver() {
  using Names = std::map<int, std::string>;
  CHECK(FirstAtTheWheel({}).empty());
  // One after the other at one wheel: the first of the list has it, though the second drove another before.
  CHECK(FirstAtTheWheel({ARider("A", {{-1, -1}, {4, 0}}), ARider("B", {{7, 0}, {4, 0}})}) == (Names{{4, "A"}, {7, "B"}}));
  // They change places, and back: the other's is the vehicle only the other drove.
  CHECK(FirstAtTheWheel({ARider("A", {{4, 0}, {7, 1}, {4, 0}}), ARider("B", {{4, 1}, {7, 0}, {4, 0}, {0, 0}})}) == (Names{{0, "B"}, {4, "A"}, {7, "B"}}));
  // Beside the driver, on a seat not known, or at the wheel of a vehicle not known: nobody's driver.
  CHECK(FirstAtTheWheel({ARider("A", {{4, 1}, {4, -1}, {-1, 0}})}).empty());
  // A vehicle's own track is no driver, before or after them.
  OtherTrack car = ARider("Allander", {{4, 0}, {7, 0}});
  car.vehicle = true;
  CHECK(FirstAtTheWheel({car, ARider("A", {{4, 0}}), car}) == (Names{{4, "A"}}));
  // Many of them in and out of a few vehicles: as each vehicle by itself has it, asked of everybody.
  std::mt19937 random(4);
  for (int round = 0; round < 50; ++round) {
    std::vector<OtherTrack> tracks;
    for (int i = 0; i < 12; ++i) {
      std::vector<std::pair<int, int>> rides;
      for (int n = 0; n < 5; ++n) {
        const int car_key = static_cast<int>(random() % 12) - 1;
        rides.emplace_back(car_key, static_cast<int>(random() % 4) - 1);
      }
      tracks.push_back(ARider("Passer-by " + std::to_string(i), rides));
      tracks.back().vehicle = random() % 4 == 0;
    }
    Names each;
    for (int key = 0; key < 12; ++key) {
      const auto drove = std::find_if(tracks.begin(), tracks.end(), [&](const OtherTrack& track) {
        return !track.vehicle && std::any_of(track.samples.begin(), track.samples.end(), [&](const OtherSample& sample) { return sample.car == key && sample.seat == 0; });
      });
      if (drove != tracks.end()) each[key] = drove->name;
    }
    CHECK(FirstAtTheWheel(tracks) == each);
  }
}

// The end of a ten minutes' chase: 400 vehicles, most with nobody of the 300 people seen in them. Fails if all people are
// walked through again for each vehicle.
void TheDriversOfAChaseAreFoundQuickly() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < 300; ++i) {
    tracks.push_back(APerson(i * 2.0, 50, 5));
    tracks.back().name = std::to_string(i);
    if (i % 3) continue;
    for (OtherSample& sample : tracks.back().samples) {
      sample.car = i;
      sample.seat = 0;
    }
  }
  for (int i = 0; i < 400; ++i) tracks.push_back(AStandingCar(0, 1, 5, i));
  const auto from = std::chrono::steady_clock::now();
  const std::map<int, std::string> drivers = FirstAtTheWheel(tracks);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
  std::printf("  the drivers of 400 vehicles among 300 people in %.1f ms\n", ms);
  CHECK(drivers.size() == 100 && drivers.at(297) == "297");
  CHECK(ms < 60);
}

// Fails if a police car that stands far off has to make room for the traffic.
void ThePolicesCarsComeBeforeTheTraffic() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < kMostKeptVehicles + 5; ++i) tracks.push_back(ACar(0, 6, 6.0f + static_cast<float>(i)));
  tracks.push_back(AStandingCar(4, 6, 70));
  const auto kept = [&] {
    const std::vector<KeptOther> all = KeptOthers(tracks, {});
    return std::pair<size_t, bool>(all.size(), std::any_of(all.begin(), all.end(), [&](const KeptOther& one) { return one.track == &tracks.back(); }));
  };
  CHECK(!kept().second);
  tracks.back().police = true;
  CHECK(kept().second && kept().first == static_cast<size_t>(kMostKeptVehicles));
  // However many there are, no more than a film has.
  for (OtherTrack& track : tracks) track.police = true;
  CHECK(kept().first == static_cast<size_t>(kMostKeptVehicles));
}

void CustomRecordingBudgetScalesRoom() {
  const KeptRoom standard = RoomBeside(0);
  const KeptRoom light = RoomBeside(0, PresetBudget(RecordingSize::Light));
  const KeptRoom high = RoomBeside(0, PresetBudget(RecordingSize::High));
  CHECK(light.vehicles == 30 && light.people == 30 && light.most == 180);
  CHECK(standard.vehicles == kMostKeptVehicles && standard.people == kMostKeptPeople && standard.most == kMostInAFilm);
  CHECK(high.vehicles == 100 && high.people == 80 && high.most == 450 && high.at_once >= 60);
  const KeptRoom full = RoomBeside(450, PresetBudget(RecordingSize::High));
  CHECK(full.vehicles == 0 && full.people == 0 && full.most == 0);
}

int main() {
  WhatStoodStandsOn();
  ItsHornIsNotCarriedAlong();
  NobodyDrivesThroughWhatStands();
  WhatStandsIsInTheWholeFilm();
  ThePolicesCarsComeBeforeTheTraffic();
  TheFirstAtTheWheelIsTheDriver();
  TheDriversOfAChaseAreFoundQuickly();
  WhoIsAroundIsLookedForWhereThePersonIs();
  WhoIsThereLongestIsKept();
  NoPartOfItIsLeftEmpty();
  FarOnesHaveWhatIsLeft();
  HeavyTrafficIsThereAsItWas();
  NoMoreAtOneTimeThanAFilmHas();
  WhoComesPastAJamIsThere();
  WhoDrivesFarAheadNeverWasNear();
  NeverTooManyOfThem();
  AFilmOfFightsHasAnEnd();
  WhoFoughtMostIsKeptFirst();
  WhatIsNeededFirst();
  AFullStreetComesInQuickly();
  ALongRecordingComesInQuickly();
  APersonIsPlayedOnFootInOnePiece();
  TheNearestAreKept();
  TheSceneComesWithTheRecording();
  QueuedTrafficDrivesOneAfterAnother();
  SomeoneFoundLateWasThereFromTheStart();
  ACarSeenALittleLateIsWhereItWas();
  WhatStoodUntilTheFirstLookStandsBeforeIt();
  OneSeenAtTheStartOrLaterBeginsWithItsFirstSample();
  APassersByJumpComesWithItsWalk();
  ADriveBringsItsSceneAndTheFileKeepsIt();
  ThePieceItWasHitInIsPlayed();
  WhatThePersonRanIntoIsInTheFilm();
  TheFilmsOwnAreAlwaysThere();
  CustomRecordingBudgetScalesRoom();
  return test::Finish("recorded_scene_tests");
}
