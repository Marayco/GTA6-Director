// The people of a recording from its start to its end: on foot, on a seat of a vehicle, on foot again; those who go with
// the person, and the two the person played one after the other.

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/body_follow.h"
#include "core/body_play.h"
#include "core/drive_plan.h"
#include "core/feet_height.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/first_look.h"
#include "core/leads.h"
#include "core/model_key.h"
#include "core/played_people.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/ride.h"
#include "core/seat_watch.h"
#include "core/trim.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr char kJason[] = "player_story000_01";
constexpr char kLucia[] = "player_story000_00";
constexpr char kStreet[] = "a_f_y_aa_hiphop_casual_mixed_mid_00";
constexpr char kFile[] = "0123456789abcdef";
constexpr int kOwnCar = 90;    // the key of the vehicle the person was in
constexpr int kThatCar = 91;   // of another one

BodySample Body(double seconds, float x, float z, float heading = 0) {
  BodySample sample;
  sample.seconds = seconds;
  sample.place = {x, 2, z};
  sample.heading = heading;
  return sample;
}

// Adds ticks from `from` up to, not including, `until`, 30 a second.
void OnFoot(std::vector<OtherSample>* out, double from, double until, float x, float z, float speed = 1.5f) {
  for (int i = 0; from + i / 30.0 < until - 1e-9; ++i) {
    OtherSample one;
    one.body = Body(from + i / 30.0, x + static_cast<float>(i) / 30.0f * speed, z);
    out->push_back(one);
  }
}
void InSeat(std::vector<OtherSample>* out, double from, double until, int car, int seat, float x = 100, float z = 200) {
  for (int i = 0; from + i / 30.0 < until - 1e-9; ++i) {
    OtherSample one;
    one.body = Body(from + i / 30.0, x, z);
    one.seated = true;
    one.car = car;
    one.seat = seat;
    out->push_back(one);
  }
}

// The person: on foot up to `in`, at the wheel until `out`, on foot to the end at `seconds`; the vehicle is there while
// they are in it. The clock of its samples begins at 50.
Recording ADrive(double in, double out, double seconds) {
  Recording recording;
  recording.seconds = seconds;
  recording.car_key = kOwnCar;
  recording.car_from = in;
  for (int i = 0; i / 30.0 < seconds - 1e-9; ++i) {
    const double t = i / 30.0;
    if (t < in - 1e-9) recording.body.push_back(Body(50 + t, 90 + static_cast<float>(t), 201));
    else if (t < out - 1e-9) recording.car.push_back(Body(50 + t, 100, 200 - static_cast<float>(t - in) * 8));
    else recording.body.push_back(Body(50 + t, 98 - static_cast<float>(t - out) * 1.5f, 200 - static_cast<float>(out - in) * 8));
  }
  return recording;
}

OtherTrack Someone(int key, const std::string& kit, const std::string& name, bool with) {
  OtherTrack track;
  track.key = key;
  track.kit = kit;
  track.name = name;
  track.with = with;
  return track;
}

// Another vehicle, going along -z at 10 m/s from `from` to `until`.
OtherTrack ThatCar(double from, double until, float x = 104) {
  OtherTrack track;
  track.vehicle = true;
  track.key = kThatCar;
  track.kit = "Vehicles/Sedans/allander/Allander";
  track.name = "Allander";
  for (int i = 0; from + i / 30.0 < until - 1e-9; ++i) {
    OtherSample one;
    one.body = Body(from + i / 30.0, x, 200 - static_cast<float>(i) / 3.0f);
    track.samples.push_back(one);
  }
  return track;
}

const Item* Find(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}
const Item* Named(const Document& doc, const std::string& name) {
  for (const Item& item : doc.shot().items) {
    if (item.name == name) return &item;
  }
  return nullptr;
}
int People(const Document& doc) {
  int people = 0;
  for (const Item& item : doc.shot().items) people += item.kind == ItemKind::Actor ? 1 : 0;
  return people;
}

// The film as it is when it was saved and opened again.
Document OpenedAgain(const Document& doc) {
  Film film;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &film, &error));
  return Document(film);
}
bool SameRides(const Document& a, const Document& b) {
  for (const Item& item : a.shot().items) {
    const Item* other = Find(b, item.id);
    if (!other) return false;
    const std::vector<Ride> had = RidesOf(item), has = RidesOf(*other);
    if (had.size() != has.size()) return false;
    for (size_t i = 0; i < had.size(); ++i) {
      if (had[i].vehicle != has[i].vehicle || had[i].seat != has[i].seat || had[i].from != has[i].from || had[i].until != has[i].until) return false;
    }
  }
  return true;
}

Recorded Drive(Document* doc, const Recording& recording) {
  RecordedDriver driver;
  driver.kit = kLucia;
  driver.name = "Lucia";
  return AddRecordedDrive(doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits(), &driver);
}

// Two leads in one car: whoever sits beside the person sits there in the film too. Fails when a rider is left out.
void WhoSitsBesideThePersonComesToo() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(0, 10, 10);
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  InSeat(&jason.samples, 0, 10, kOwnCar, 1);
  OtherTrack behind = Someone(1, kStreet, "Passenger", true);
  InSeat(&behind.samples, 0.1, 10, kOwnCar, 3);
  recording.others = {jason, behind};
  const Recorded made = Drive(&doc, recording);
  CHECK(made.item > 0 && made.driver > 0 && made.others.size() == 2 && People(doc) == 3);
  const Item* beside = Named(doc, "Jason");
  const Item* back = Named(doc, "Passenger");
  CHECK(beside && beside->kit == kJason && beside->rides == made.item && beside->seat == 1 && beside->rides_from == 0 && beside->rides_until == -1);
  CHECK(back && back->rides == made.item && back->seat == 3 && back->rides_from == 0);
  CHECK(RiderOn(doc.shot(), made.item, 0) == made.driver);
  if (beside) {
    for (int frame = 0; frame <= 10 * fps; frame += 7) CHECK(InScene(doc.shot(), *beside, frame, fps, MeasuredGaits()));
  }
  CHECK(doc.UndoLabel() == "Record" && doc.Undo() && People(doc) == 0);
}

// Somebody who walks to the car, rides and gets out again is one person from the start to the end, moving as they did all
// the way. Fails when only their longest piece on foot is in the film, or when they are out of it for a frame between.
void ACompanionIsThereFromStartToEnd() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(4, 12, 16);
  recording.movement = kFile;
  recording.movement_track = 0;
  recording.movement_from = 50;
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  OnFoot(&jason.samples, 0, 4.5, 95, 203);
  InSeat(&jason.samples, 4.5, 11.4, kOwnCar, 1);
  OnFoot(&jason.samples, 11.4, 16, 103, 137);
  jason.movement = 2;
  jason.movement_from = 0.25;
  recording.others = {jason};
  const Recorded made = Drive(&doc, recording);
  CHECK(made.others.size() == 1 && People(doc) == 2);
  const Item* you = Named(doc, "Jason");
  CHECK(you && you->walks.size() == 2 && you->rides == made.item && you->seat == 1 && you->later_rides.empty());
  if (!you || you->walks.size() != 2) return;
  const int in = static_cast<int>(std::lround(4.5 * fps)), out = static_cast<int>(std::lround(11.4 * fps));
  CHECK(you->rides_from == in && you->rides_until == out);
  CHECK(you->walks[0].start == 0 && you->walks[1].start == out && IsTake(you->walks[1]) && you->walks[1].name == made.name);
  CHECK(std::fabs(StandOf(*you, out, fps, MeasuredGaits()).position[0] - 103) < 0.1f);
  CHECK(std::fabs(StandOf(*you, 16 * fps - 1, fps, MeasuredGaits()).position[0] - (103 + 4.6f * 1.5f)) < 0.2f);
  for (double frame = 0; frame <= 16 * fps - 1; frame += 0.5) CHECK(InScene(doc.shot(), *you, frame, fps, MeasuredGaits()));
  // One movement for all of it, each piece from its own moment.
  CHECK(you->walks[0].body.file == kFile && you->walks[0].body.track == 2 && std::fabs(you->walks[0].body.from - 0.25f) < 1e-3f);
  CHECK(std::fabs(you->walks[1].body.from - (11.4f + 0.25f)) < 0.02f);
  CHECK(you->seat_body.file == kFile && you->seat_body.track == 2 && you->seat_body_at == in &&
        std::fabs(you->seat_body.from - (static_cast<float>(in) / static_cast<float>(fps) + 0.25f)) < 1e-3f);
  // And a saved film keeps it.
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &error));
  bool kept = false;
  for (const Item& item : read.shots[0].items) kept = kept || (item.name == "Jason" && item.passing && item.walks.size() == 2 && item.rides_until == out);
  CHECK(kept);
}

// First seen a moment into the recording, they stand there before it, and climb when they climbed.
void ACompanionSeenLateClimbsWhenTheyDid() {
  Document doc(GameFilm());
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  OnFoot(&jason.samples, 0.5, 8, 104, 200, 4);
  for (OtherSample& one : jason.samples) {
    const double into = one.body.seconds - 2.5;   // a climb of 1.8 s, 1.33 m up
    if (into < -1e-6) continue;
    one.body.climbing = into < 1.8;
    one.body.place[1] += 1.33f * static_cast<float>(std::min(1.0, into / 1.8));
  }
  Recording recording = ADrive(0, 8, 8);
  recording.others = {jason};
  Drive(&doc, recording);
  const Item* you = Named(doc, "Jason");
  CHECK(you && you->walks.size() == 1 && you->walks[0].start == 0 && you->walks[0].climbs.size() == 1);
  if (!you || you->walks.size() != 1 || you->walks[0].climbs.size() != 1) return;
  CHECK(std::fabs(you->walks[0].climbs[0].from - 2.5f) < 0.05f);
  CHECK(std::fabs(you->walks[0].climbs[0].until - 4.3f) < 0.05f);
}

// Beside the car without a step, in and out: they stand there, they are not gone.
void WhoOnlyStandsBetweenRidesIsThere() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(0, 14, 14);
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  InSeat(&jason.samples, 0, 4, kOwnCar, 1);
  OnFoot(&jason.samples, 4, 8, 102, 170, 0);
  InSeat(&jason.samples, 8, 14, kOwnCar, 2);
  recording.others = {jason};
  const Recorded made = Drive(&doc, recording);
  const Item* you = Named(doc, "Jason");
  CHECK(you && RidesOf(*you).size() == 2 && you->rides_until == 4 * fps && you->later_rides.size() == 1);
  if (!you || you->later_rides.empty()) return;
  CHECK(you->later_rides[0].vehicle == made.item && you->later_rides[0].seat == 2 && you->later_rides[0].from == 8 * fps && you->later_rides[0].until == -1);
  for (int frame = 0; frame < 14 * fps; ++frame) CHECK(InScene(doc.shot(), *you, frame, fps, MeasuredGaits()));
}

// A tick on foot, or on no known seat, is no getting out: the game says so while someone shuffles about.
void ATickOnFootIsNoGettingOut() {
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  InSeat(&jason.samples, 0, 3, kOwnCar, 1);
  OnFoot(&jason.samples, 3, 3.2, 100, 200);
  InSeat(&jason.samples, 3.2, 6, kOwnCar, 1);
  jason.samples[40].seat = -1;
  jason.samples[0].seat = -1;
  const PersonWay way = WayOf(jason, {kOwnCar});
  CHECK(way.parts.size() == 1 && way.parts[0].car == kOwnCar && way.parts[0].seat == 1 && !way.lost);
}

// The other way round: the person sits beside, somebody else drives. Fails when the person has the wheel in the film.
void ThePersonSitsWhereTheySat() {
  Document doc(GameFilm());
  Recording recording = ADrive(0, 8, 8);
  for (const BodySample& sample : recording.car) recording.seats.push_back({sample.seconds, -1, 1});
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  InSeat(&jason.samples, 0, 8, kOwnCar, 0);
  recording.others = {jason};
  const Recorded made = Drive(&doc, recording);
  const Item* you = Find(doc, made.driver);
  const Item* he = Named(doc, "Jason");
  CHECK(you && you->rides == made.item && you->seat == 1);
  CHECK(he && he->rides == made.item && he->seat == 0);
  // They slid over to the wheel half way: two rides of the same car.
  Document slid(GameFilm());
  recording.others.clear();
  for (RecordedSeat& seat : recording.seats) seat.seat = seat.seconds < 54 ? 1 : 0;
  const Recorded over = Drive(&slid, recording);
  you = Find(slid, over.driver);
  CHECK(you && you->seat == 1 && you->later_rides.size() == 1 && you->later_rides[0].seat == 0 && you->later_rides[0].from == you->rides_until);
}

// A car taken from its driver: it comes along the street with them, they are out of it, and the person has the wheel. One
// has the wheel at a time.
void ACarIsTakenFromItsDriver() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(6, 14, 14);
  // The car was seen from the second second on, before the person was in it.
  std::vector<BodySample> before;
  for (int i = 0; i < 4 * 30; ++i) before.push_back(Body(52 + i / 30.0, 100, 230 - static_cast<float>(i) * 0.25f));
  for (const BodySample& sample : recording.car) recording.seats.push_back({sample.seconds, -1, 0});
  recording.car.insert(recording.car.begin(), before.begin(), before.end());
  recording.car_from = 2;
  OtherTrack driver = Someone(0, kStreet, "Driver", false);
  InSeat(&driver.samples, 2, 6.2, kOwnCar, 0);   // the game has both on the seat for a moment
  OnFoot(&driver.samples, 6.2, 12, 102, 200, 3);
  recording.others = {driver};
  const Recorded made = Drive(&doc, recording);
  const Item* you = Find(doc, made.driver);
  const Item* they = Named(doc, "Driver");
  CHECK(you && you->rides == made.item && you->rides_from == 6 * fps && you->seat == 0 && you->walks.size() == 1);
  CHECK(they && they->rides == made.item && they->seat == 0 && they->rides_from <= 2 * fps && they->rides_until == 6 * fps);
  CHECK(they && they->walks.size() == 1 && they->walks[0].start == static_cast<int>(std::lround(6.2 * fps)));
  if (you && they) {
    for (int frame = 0; frame < 14 * fps; ++frame) CHECK(!(RidesAt(doc.shot(), *you, frame) && RidesAt(doc.shot(), *they, frame)));
  }
  const Item* car = Find(doc, made.item);
  CHECK(car && car->drives.size() == 1 && car->drives[0].start == 2 * fps && std::fabs(car->position[2] - 230) < 1e-3f);
  CHECK(SameRides(doc, OpenedAgain(doc)));
}

// The leads change seats on the way, and the film that was saved has both where they sat.
void ChangedSeatsStayWhenTheFilmIsOpenedAgain() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(0, 10, 10);
  for (const BodySample& sample : recording.car) recording.seats.push_back({sample.seconds, -1, sample.seconds < 55 ? 0 : 1});
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  InSeat(&jason.samples, 0, 5, kOwnCar, 1);
  InSeat(&jason.samples, 5, 10, kOwnCar, 0);
  recording.others = {jason};
  const Recorded made = Drive(&doc, recording);
  const Item* he = Named(doc, "Jason");
  const Item* she = Find(doc, made.driver);
  CHECK(he && she && RidesOf(*he).size() == 2 && RidesOf(*she).size() == 2 && RidesOf(*he)[1].seat == 0 && RidesOf(*he)[1].from == 5 * fps);
  const Document again = OpenedAgain(doc);
  CHECK(SameRides(doc, again));
  // Two who would sit on one seat at one time do not: the one further down walks.
  Document two(doc.film());
  if (Item* also = two.EditItem(he ? he->id : 0, "Both at the wheel")) {
    also->seat = 0;
    also->rides_until = -1;
    also->later_rides.clear();
  }
  const Document one = OpenedAgain(two);
  int at_the_wheel = 0;
  for (const Item& item : one.shot().items) at_the_wheel += item.kind == ItemKind::Actor && RidesAt(one.shot(), item, 10) ? 1 : 0;
  CHECK(at_the_wheel == 1);
}

// Everybody in a car that passes comes with it, each on their own seat, and they do not take the places of the people on foot.
void EverybodyInAPassingCarComesWithIt() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(0, 12, 12);
  recording.others.push_back(ThatCar(2, 9));
  for (int seat = 0; seat < 4; ++seat) {
    OtherTrack rider = Someone(10 + seat, kStreet, seat == 0 ? "Driver" : "Passenger " + std::to_string(seat), false);
    InSeat(&rider.samples, 2, 9, kThatCar, seat, 104);
    recording.others.push_back(rider);
  }
  for (int i = 0; i < kMostKeptPeople + 2; ++i) {
    OtherTrack walker = Someone(30 + i, kStreet, "Passer-by " + std::to_string(i + 1), false);
    OnFoot(&walker.samples, 0, 10, 100 + static_cast<float>(i), 190);
    recording.others.push_back(walker);
  }
  const Recorded made = Drive(&doc, recording);
  const Item* car = Named(doc, "Allander");
  CHECK(car && car->passing);
  int riders = 0, walkers = 0;
  for (const int id : made.others) {
    const Item* item = Find(doc, id);
    if (!item || item->kind != ItemKind::Actor) continue;
    if (item->rides == 0) {
      ++walkers;
      continue;
    }
    ++riders;
    CHECK(car && item->rides == car->id && item->passing);
    CHECK(RiderOn(doc.shot(), item->rides, item->seat) == item->id);
    CHECK(!InScene(doc.shot(), *item, fps, fps, MeasuredGaits()) && InScene(doc.shot(), *item, 5 * fps, fps, MeasuredGaits()) &&
          !InScene(doc.shot(), *item, 10 * fps, fps, MeasuredGaits()));
  }
  CHECK(riders == 4 && walkers == kMostKeptPeople);
}

// The street's people are those who came by, on foot or in a vehicle that did: neither a lead nor who sat with the person.
void TheStreetIsNotWhoGoesWithThePerson() {
  Document doc(GameFilm());
  Recording recording = ADrive(0, 10, 10);
  recording.others.push_back(ThatCar(2, 9));
  OtherTrack driver = Someone(10, kStreet, "Driver", false), jason = Someone(11, kJason, "Jason", true);
  OtherTrack rider = Someone(12, kStreet, "Passenger", true), walker = Someone(13, kStreet, "Passer-by", false);
  InSeat(&driver.samples, 2, 9, kThatCar, 0, 104);
  OnFoot(&jason.samples, 0, 10, 100, 190);
  OnFoot(&rider.samples, 0, 4, 100, 195);
  InSeat(&rider.samples, 4, 10, kOwnCar, 1);
  OnFoot(&walker.samples, 0, 10, 101, 192);
  recording.others.insert(recording.others.end(), {driver, jason, rider, walker});
  const Recorded made = Drive(&doc, recording);
  const Document again = OpenedAgain(doc);
  for (const Document* film : {static_cast<const Document*>(&doc), &again}) {
    for (const auto& [name, street] : {std::pair<const char*, bool>{"Driver", true}, {"Passer-by", true}, {"Jason", false}, {"Passenger", false}}) {
      const Item* item = Named(*film, name);
      CHECK(item && item->passing && OfTheStreet(film->shot(), *item) == street);
    }
    const Item* person = Find(*film, made.driver);
    const Item* car = Named(*film, "Allander");
    CHECK(person && !OfTheStreet(film->shot(), *person) && car && !OfTheStreet(film->shot(), *car));
  }
}

// A driver known by their model alone (nobody was seen on that seat) is there as before, and not twice when they were seen.
void TheWheelHasOneDriver() {
  for (const bool seen : {false, true}) {
    Document doc(GameFilm());
    Recording recording = ADrive(0, 12, 12);
    recording.others.push_back(ThatCar(2, 9));
    recording.others.back().driver_kit = kStreet;
    recording.others.back().driver_name = "Driver";
    if (seen) {
      OtherTrack driver = Someone(5, kStreet, "Driver", false);
      InSeat(&driver.samples, 2, 9, kThatCar, 0, 104);
      recording.others.push_back(driver);
    }
    const Recorded made = Drive(&doc, recording);
    CHECK(made.others.size() == 2 && People(doc) == 2);
    const Item* driver = Named(doc, "Driver");
    const Item* car = Named(doc, "Allander");
    CHECK(driver && car && driver->rides == car->id && driver->seat == 0 && driver->rides_from == 0);
  }
}

// Those who go with the person are in the film however many of the street are nearer, and so is the vehicle they are in.
void WhoGoesWithThePersonIsAlwaysKept() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < kMostKeptPeople + 5; ++i) {
    tracks.push_back(Someone(i, kStreet, "Passer-by", false));
    OnFoot(&tracks.back().samples, 0, 8, 100, 199);
  }
  for (int i = 0; i < kMostVehiclesAtOnce + 3; ++i) {
    tracks.push_back(ThatCar(0, 8, 150));
    tracks.back().key = 300 + i;
  }
  OtherTrack far_car = ThatCar(0, 8, 190);
  tracks.push_back(far_car);
  OtherTrack jason = Someone(70, kJason, "Jason", true);
  OnFoot(&jason.samples, 0, 2, 185, 199);
  InSeat(&jason.samples, 2, 8, kThatCar, 1, 190);
  tracks.push_back(jason);
  std::vector<BodySample> path;
  for (int i = 0; i < 90; ++i) path.push_back(Body(i / 30.0, 100, 200));
  const std::vector<KeptOther> kept = KeptOthers(tracks, path);
  const auto has = [&](int key) { return std::any_of(kept.begin(), kept.end(), [&](const KeptOther& one) { return one.track->key == key; }); };
  CHECK(has(70) && has(kThatCar));
  int cars = 0;
  for (const KeptOther& one : kept) cars += one.track->vehicle ? 1 : 0;
  CHECK(cars == kMostVehiclesAtOnce);
  for (const KeptOther& one : kept) {
    if (one.track->key == 70) CHECK(one.way.parts.size() == 2);
  }
}

// A vehicle the film has not (the director has no such model): who went with the person waits where they got in and goes on
// where they got out; one of the street is there for each piece on foot, and gone between them.
void InAVehicleTheFilmHasNotTheyWait() {
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  OnFoot(&jason.samples, 0, 3, 100, 200);
  InSeat(&jason.samples, 3, 8, 5, 1, 300);
  OnFoot(&jason.samples, 8, 12, 500, 200);
  const PersonWay way = WayOf(jason, {});
  CHECK(way.lost && way.parts.size() == 1 && way.parts[0].car < 0);
  if (way.parts.size() == 1) {
    const std::vector<BodyKey> keys = KeysOfBody(way.parts[0].samples);
    CHECK(std::fabs(TakeAt(keys, {100, 2, 200}, 0, 7.5).position[0] - 104.5f) < 0.2f);
    CHECK(std::fabs(TakeAt(keys, {100, 2, 200}, 0, 8.1).position[0] - 500) < 1.0f);
  }
  jason.with = false;
  const PersonWay street = WayOf(jason, {});
  CHECK(!street.lost && street.parts.size() == 2 && !street.parts[0].after_gone && street.parts[1].after_gone);
  if (street.parts.size() == 2) CHECK(street.parts[0].samples.back().seconds < 3 && street.parts[1].from() >= 8);
}

// One of the street who dies on their seat stays on it, dead from that frame.
void OneWhoDiesOnASeatStaysOnIt() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(0, 12, 12);
  recording.others.push_back(ThatCar(0, 12));
  OtherTrack driver = Someone(5, kStreet, "Driver", false);
  InSeat(&driver.samples, 0, 9, kThatCar, 0, 104);
  driver.died = 6;
  recording.others.push_back(driver);
  Drive(&doc, recording);
  const Item* they = Named(doc, "Driver");
  CHECK(they && they->dies_at == 6 * fps && they->rides_until == -1 && they->walks.empty());
  CHECK(they && InScene(doc.shot(), *they, 11 * fps, fps, MeasuredGaits()));
}

// A parked car somebody gets into and drives off was standing there before.
void AParkedCarStoodThereBefore() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(0, 12, 12);
  recording.others.push_back(ThatCar(5, 12));
  recording.others.back().stood = true;
  recording.others.back().damage.tyres = {{4, {}}, {7, {0x20, 0}}};
  Drive(&doc, recording);
  const Item* car = Named(doc, "Allander");
  // Its tyre goes at the second of the recording it went, though the drive begins with the film.
  CHECK(car && !TyresAt(car->drives[0].tyres, 6.9f).flat && TyresAt(car->drives[0].tyres, 7.01f).flat == 0x20);
  CHECK(car && car->drives.size() == 1 && car->drives[0].start == 0 && InScene(doc.shot(), *car, fps, fps, MeasuredGaits()));
  if (car && !car->drives.empty()) {
    CHECK(TakeAt(car->drives[0].take, {104, 2, 200}, 0, 4.9).position[2] == 200);
    CHECK(std::fabs(TakeAt(car->drives[0].take, {104, 2, 200}, 0, 7).position[2] - 180) < 0.5f);
  }
}

// The rotors of a parked helicopter somebody gets into and flies off stand until then, also in the film read back and in a cut
// of it. Fails when they turn from the first frame.
void AParkedHelicoptersRotorsStand() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(0, 12, 12);
  OtherTrack flown = ThatCar(5, 12);
  flown.kit = "Vehicles/Helicopters/supervolito/SuperVolito";
  flown.name = "SuperVolito";
  flown.stood = true;
  recording.others.push_back(flown);
  OtherTrack parked = ThatCar(5, 12, 130);
  parked.key = kThatCar + 1;
  parked.stood = true;
  recording.others.push_back(parked);
  Drive(&doc, recording);
  const Item* car = Named(doc, "Allander");
  CHECK(car && car->drives.size() == 1 && car->drives[0].rotors.empty());
  Film film;
  std::string why;
  CHECK(FilmFromText(FilmToText(doc.film()), &film, &why));
  const auto track_of = [&](const Shot& shot) {
    for (const Item& item : shot.items) {
      if (item.name == "SuperVolito") return TrackOf(BakeDrives(shot.items, fps, DriveWorld{}), item.id);
    }
    return std::shared_ptr<const DriveTrack>();
  };
  const std::shared_ptr<const DriveTrack> track = track_of(film.shots.front());
  CHECK(track && track->moves_from == 0 && track->flies);
  if (track) {
    for (const double second : {0.0, 1.0, 3.0, 4.9}) CHECK(track->RotorSpeed(second * fps) == 0);
    for (const double second : {5.0, 6.0, 11.9, 20.0}) CHECK(track->RotorSpeed(second * fps) == 1);
  }
  Shot waits = film.shots.front(), leaves = film.shots.front();
  CHECK(TrimShot(&waits, fps, 4 * fps, fps, MeasuredGaits()) && TrimShot(&leaves, 3 * fps, 10 * fps, fps, MeasuredGaits()));
  const std::shared_ptr<const DriveTrack> still = track_of(waits), off = track_of(leaves);
  CHECK(still && still->RotorSpeed(0) == 0 && still->RotorSpeed(2 * fps) == 0 && still->RotorSpeed(10 * fps) == 0);
  CHECK(off && off->RotorSpeed(fps) == 0 && off->RotorSpeed(2 * fps + 1) == 1 && off->RotorSpeed(6 * fps) == 1);
}

// --- whom the person played ---

// From Jason to Lucia and back: whose moment is whose. Fails when one track goes from the one to the other.
void ASwitchMakesTwoPeople() {
  const std::vector<PlayedSpell> spells = {{50, 0}, {55, 1}, {62, 0}};
  CHECK(PlayedAt(spells, 50) == 0 && PlayedAt(spells, 54.99) == 0 && PlayedAt(spells, 55) == 1 && PlayedAt(spells, 61) == 1 && PlayedAt(spells, 70) == 0);
  CHECK(PlayedAt({}, 3) == 0 && PlayedAt(spells, 10) == 0);
  std::vector<BodySample> body;
  for (int i = 0; i <= 20 * 30; ++i) {
    const double t = 50 + i / 30.0;
    const bool lucia = t >= 55 && t < 62;
    body.push_back(Body(t, lucia ? 400 + static_cast<float>(t - 55) : 100 + static_cast<float>(t - 50), 200));
  }
  const std::vector<BodySample> jason = PlayedBy(body, spells, 0), lucia = PlayedBy(body, spells, 1);
  CHECK(jason.size() + lucia.size() == body.size() && lucia.size() == 7 * 30);
  CHECK(std::all_of(jason.begin(), jason.end(), [](const BodySample& sample) { return sample.place[0] < 130; }));
  CHECK(std::all_of(lucia.begin(), lucia.end(), [](const BodySample& sample) { return sample.place[0] >= 400; }));

  // Who is not played goes on by themselves: seen by the recorder like the others around. Both together are one way.
  std::vector<RecordedSeat> rode;
  for (const BodySample& sample : lucia) {
    if (sample.seconds >= 58) rode.push_back({sample.seconds, 7, 1});
  }
  const std::vector<OtherSample> played = PlayedWay(lucia, rode);
  CHECK(played.size() == lucia.size() && !played.front().seated && played.back().seated && played.back().car == 7 && played.back().seat == 1);
  std::vector<OtherSample> followed;
  InSeat(&followed, 61.9, 70, 7, 1);
  const std::vector<OtherSample> all = JoinedWay(played, followed);
  CHECK(all.front().body.seconds == 55 && all.back().body.seconds > 69.9);
  for (size_t i = 1; i < all.size(); ++i) CHECK(all[i].body.seconds > all[i - 1].body.seconds);
  OtherTrack her = Someone(3, kLucia, "Lucia", true);
  her.samples = all;
  const PersonWay way = WayOf(her, {7});
  CHECK(way.parts.size() == 2 && way.parts[0].car < 0 && way.parts[1].car == 7);
}

// The game had put her away: for a few ticks she is played there, then she is set down where she stands. Fails when her part
// of the film begins under the far corner of the map.
void TheGameSetsALeadDown() {
  const PlayedSpell spell{55, 1};
  const BodySample away = Body(55.1, 4000, -4000), there = Body(55.13, -2350, 5530), after = Body(55.16, -2350.1f, 5530);
  CHECK(SetDownAnew(spell, away, there) && !SetDownAnew(spell, there, after));
  CHECK(!SetDownAnew(spell, Body(54.97, 100, 200), away));             // from the one to the other is no such thing
  CHECK(!SetDownAnew(spell, Body(70, 4000, -4000), Body(70.03, 0, 0)));   // nor is a jump over the map later on
  std::vector<BodySample> body = {Body(54.97, 100, 200), Body(55, 4000, -4000), away};
  ForgetFrom(&body, spell.from);
  CHECK(body.size() == 1 && body.back().place[0] == 100);
  ForgetFrom(&body, 0);
  CHECK(body.empty());
}

// Both in one car, the person goes from the wheel to the one beside: each stays on their seat all along.
void ASwitchInTheCarChangesNoSeat() {
  Document doc(GameFilm());
  Recording recording = ADrive(0, 12, 12);
  // Lucia, played for five seconds, drives on by herself; Jason beside her is played from then on.
  for (const BodySample& sample : recording.car) recording.seats.push_back({sample.seconds, -1, 0});
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  std::vector<OtherSample> followed, played;
  InSeat(&followed, 0, 5, kOwnCar, 1);
  InSeat(&played, 5, 12, kOwnCar, 1);
  jason.samples = JoinedWay(played, followed);
  GunSample held;
  held.seconds = 6;
  held.weapon = 0x1B06D571u;
  jason.gun = {held};
  recording.others = {jason};
  const Recorded made = Drive(&doc, recording);
  const Item* you = Find(doc, made.driver);
  const Item* he = Named(doc, "Jason");
  CHECK(you && you->seat == 0 && you->rides_from == 0 && you->rides_until == -1 && you->later_rides.empty());
  CHECK(he && he->seat == 1 && he->rides == made.item && he->rides_from == 0 && he->rides_until == -1 && he->later_rides.empty());
  CHECK(he && !he->gun.held.empty() && he->gun.held.front().weapon == 0x1B06D571u && you && you->gun.empty());
}

// --- a fight ---

// Moves every sample from `from` on.
void Shift(OtherTrack* track, double from, float x) {
  for (OtherSample& sample : track->samples) {
    if (sample.body.seconds >= from - 1e-9) sample.body.place[0] += x;
  }
}
GunSample AShot(double seconds, int target) {
  GunSample shot;
  shot.seconds = seconds;
  shot.weapon = 0x1B06D571u;
  shot.aiming = shot.shooting = true;
  shot.target = target;
  return shot;
}
Recorded Walked(Document* doc, const Recording& recording) {
  return AddRecordedWalk(doc, 0, kJason, "You", "Jason", recording, MeasuredGaits());
}
Recording OnTheStreet(double seconds) {
  Recording recording;
  recording.seconds = seconds;
  for (int i = 0; i / 30.0 < seconds - 1e-9; ++i) recording.body.push_back(Body(i / 30.0, 100, 200));
  return recording;
}

// Somebody shot who is put three metres on by the game after the fight, and lies there for longer than it took: they are in
// the film from the first sample. Fails when the longest piece alone is kept.
void WhoWasFoughtIsThereFromTheStart() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = OnTheStreet(40);
  OtherTrack guard = Someone(3, kStreet, "Passer-by", false);
  OnFoot(&guard.samples, 0, 10, 110, 210);
  OnFoot(&guard.samples, 10, 40, 125, 210, 0);
  Shift(&guard, 10, 3);
  guard.movement = 2;
  recording.movement = kFile;
  recording.movement_track = 0;
  recording.gun = {AShot(4, 3)};
  recording.others = {guard};
  Walked(&doc, recording);
  const Item* they = Named(doc, "Passer-by");
  CHECK(they && they->walks.size() == 1 && they->walks[0].start == 0 && they->dies_at == -1);
  if (they && they->walks.size() == 1) {
    CHECK(they->walks[0].body.track == 2 && they->walks[0].body.from == 0);
    CHECK(std::fabs(TakeAt(they->walks[0].take, {110, 2, 210}, 0, 9.9).position[0] - 124.85f) < 0.1f);
    CHECK(std::fabs(TakeAt(they->walks[0].take, {110, 2, 210}, 0, 10.1).position[0] - 128) < 0.1f);
    CHECK(InScene(doc.shot(), *they, 39.9 * fps, fps, MeasuredGaits()));
  }
}

// Nobody of the street loses what they did before the game put them elsewhere: they are there, gone for no longer than the
// tick between, and there again. Under a second is no piece of its own.
void APasserByKeepsEachPiece() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = OnTheStreet(40);
  OtherTrack one = Someone(3, kStreet, "Passer-by", false);
  OnFoot(&one.samples, 2, 12, 110, 210);
  OnFoot(&one.samples, 12, 12.5, 500, 210);
  OnFoot(&one.samples, 20, 38, 300, 210);
  one.movement = 2;
  recording.movement = kFile;
  recording.movement_track = 0;
  recording.others = {one};
  Walked(&doc, recording);
  const Item* they = Named(doc, "Passer-by");
  CHECK(they && they->walks.size() == 2);
  if (they && they->walks.size() == 2) {
    CHECK(they->walks[0].start == 2 * fps && they->walks[1].start == 20 * fps);
    CHECK(std::fabs(they->walks[0].body.from - 2) < 1e-4f && std::fabs(they->walks[1].body.from - 20) < 1e-4f);
    CHECK(InScene(doc.shot(), *they, 11 * fps, fps, MeasuredGaits()) && !InScene(doc.shot(), *they, 15 * fps, fps, MeasuredGaits()));
    CHECK(InScene(doc.shot(), *they, 21 * fps, fps, MeasuredGaits()) && !InScene(doc.shot(), *they, 39 * fps, fps, MeasuredGaits()));
  }
}

// The cuts of a scene put somebody elsewhere at 5.0 s and at 5.6 s: they are in the film at each moment between, where they were
// then. Fails when what is between, shorter than a second, is left out. Before the first and after the last long piece nothing
// that short is kept, nor beside a time they were not seen.
void WhoIsMovedTwiceWithinASecondIsThere() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = OnTheStreet(20);
  OtherTrack guest = Someone(3, kStreet, "Passer-by", false);
  OnFoot(&guest.samples, 0, 5, 110, 210, 0);
  OnFoot(&guest.samples, 5, 5.6, 118, 210, 0);
  OnFoot(&guest.samples, 5.6, 20, 104, 216, 0);
  recording.others = {guest};
  Walked(&doc, recording);
  const Item* they = Named(doc, "Passer-by");
  CHECK(they && they->walks.size() == 3);
  if (they) {
    int gone = 0;
    for (int frame = 0; frame < 20 * fps; ++frame) gone += InScene(doc.shot(), *they, frame, fps, MeasuredGaits()) ? 0 : 1;
    CHECK(gone <= 4);   // the ticks between the last look before a jump and the first after it
    for (const double at : {5.1, 5.3, 5.5}) {
      CHECK(InScene(doc.shot(), *they, at * fps, fps, MeasuredGaits()));
      CHECK(std::fabs(StandOf(*they, at * fps, fps, MeasuredGaits()).position[0] - 118) < 0.1f);
    }
  }
  OtherTrack brief = Someone(4, kStreet, "Passer-by", false);
  OnFoot(&brief.samples, 0, 0.5, 110, 210, 0);
  OnFoot(&brief.samples, 0.5, 6, 125, 210, 0);
  OnFoot(&brief.samples, 6, 6.5, 140, 210, 0);
  OnFoot(&brief.samples, 9, 9.5, 155, 210, 0);
  OnFoot(&brief.samples, 9.5, 12, 170, 210, 0);
  const PersonWay way = WayOf(brief, {});
  CHECK(way.parts.size() == 2);
  if (way.parts.size() == 2) CHECK(std::fabs(way.parts[0].from() - 0.5) < 1e-6 && std::fabs(way.parts[1].from() - 9.5) < 1e-6);
}

// Thrown by a car at 14 m/s, falling at 20 m/s, or moved half a metre by the game in a short tick: one piece.
void WhoIsThrownIsNotPutElsewhere() {
  OtherTrack hit = Someone(3, kStreet, "Passer-by", false);
  OnFoot(&hit.samples, 0, 4, 100, 200);
  OnFoot(&hit.samples, 4, 6, 106.3f, 200, 14);
  OnFoot(&hit.samples, 6, 9, 134.2f, 200, 0);
  float down = 0;
  for (OtherSample& sample : hit.samples) {
    if (sample.body.seconds > 5 && sample.body.seconds <= 5.5) down += 20 / 30.0f;
    sample.body.place[1] -= down;
  }
  const PersonWay way = WayOf(hit, {});
  CHECK(way.parts.size() == 1 && way.seconds() > 8.9);
  OtherTrack moved = Someone(3, kStreet, "Passer-by", false);
  for (int i = 0; i < 600; ++i) {
    OtherSample one;
    one.body = Body(i / 200.0, i < 300 ? 100.0f : 100.45f, 200);
    moved.samples.push_back(one);
  }
  CHECK(WayOf(moved, {}).parts.size() == 1 && WayOf(moved, {}).seconds() > 2.9);
  Shift(&moved, 1.8, 9);
  CHECK(WayOf(moved, {}).parts.size() == 2);
}

// However many others came nearer, and however far off: whom the person shot at, who fought them and who died, in the
// vehicle they were in. Whom somebody else's gun is on is not among them.
void WhoFoughtIsAlwaysKept() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < kMostKeptPeople + 5; ++i) {
    tracks.push_back(Someone(i, kStreet, "Passer-by", false));
    OnFoot(&tracks.back().samples, 0, 8, 100, 199);
  }
  for (int i = 0; i < kMostVehiclesAtOnce + 3; ++i) {
    tracks.push_back(ThatCar(0, 8, 101));
    tracks.back().key = 300 + i;
  }
  for (int i = 0; i < kMostKeptPeople + 2; ++i) {
    tracks.push_back(Someone(200 + i, kStreet, "Guard", false));
    OnFoot(&tracks.back().samples, 5, 5.5, 150, 199);   // seen for half a second
    if (i % 2 == 0) tracks.back().fought = true;
  }
  tracks.push_back(ThatCar(0, 8, 190));
  tracks.push_back(Someone(70, kStreet, "Driver", false));
  InSeat(&tracks.back().samples, 0, 8, kThatCar, 0, 190);
  tracks.back().died = 6;
  std::vector<GunSample> gun;
  for (int i = 1; i < kMostKeptPeople + 2; i += 2) gun.push_back(AShot(i, 200 + i));
  std::vector<BodySample> path;
  for (int i = 0; i < 90; ++i) path.push_back(Body(i / 30.0, 100, 200));
  const std::vector<KeptOther> kept = KeptOthers(tracks, path, gun);
  const auto has = [&](int key) { return std::any_of(kept.begin(), kept.end(), [&](const KeptOther& one) { return one.track->key == key; }); };
  for (int i = 0; i < kMostKeptPeople + 2; ++i) CHECK(has(200 + i));
  CHECK(has(70) && has(kThatCar));
  CHECK(std::none_of(kept.begin(), kept.end(), [](const KeptOther& one) { return one.with; }));
}

// First followed in the tick they were shot dead in: they are there to die.
void WhoIsShotDeadAtOnceIsThere() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = OnTheStreet(12);
  OtherTrack guard = Someone(3, kStreet, "Passer-by", false);
  OnFoot(&guard.samples, 6, 12, 110, 210, 0);
  guard.died = 6;
  recording.gun = {AShot(6, 3)};
  recording.others = {guard};
  Walked(&doc, recording);
  const Item* they = Named(doc, "Passer-by");
  CHECK(they && they->dies_at == 6 * fps && they->killed_by != 0 && they->walks.size() == 1);
  CHECK(they && InScene(doc.shot(), *they, 11.9 * fps, fps, MeasuredGaits()) && !InScene(doc.shot(), *they, 5 * fps, fps, MeasuredGaits()));
}

// The farthest the film has the one of `track` from where they were seen, metres, over the ticks on foot they are in the
// scene; and the widest their heading is off, radians.
struct Off {
  double metres = 0;
  double turned = 0;
  int ticks = 0;
};
Off OffTheirWay(const Shot& shot, const Item& they, const OtherTrack& track, int fps) {
  Off off;
  for (const OtherSample& sample : track.samples) {
    // A take begins and ends on a frame, the ticks beside a jump may be between two.
    const double frame = std::lround(sample.body.seconds * fps);
    if (sample.seated || !InScene(shot, they, frame, fps, MeasuredGaits())) continue;
    const Stand stand = StandOf(they, frame, fps, MeasuredGaits());
    double apart = 0;
    for (size_t i = 0; i < 3; ++i) apart += std::pow(stand.position[i] - sample.body.place[i], 2);
    off.metres = std::max(off.metres, std::sqrt(apart));
    off.turned = std::max(off.turned, std::fabs(std::remainder(static_cast<double>(stand.heading) - sample.body.heading, 2 * 3.14159265358979)));
    ++off.ticks;
  }
  return off;
}

// Three ways to be there in more than one piece: a passer-by seen again elsewhere, one the game put elsewhere, and one
// who was fought and in a vehicle the film has not.
std::vector<OtherTrack> InPieces() {
  std::vector<OtherTrack> all;
  OtherTrack again = Someone(3, kStreet, "Passer-by", false);
  OnFoot(&again.samples, 2, 12, 110, 210);
  OnFoot(&again.samples, 20, 38, 300, 250);
  for (OtherSample& sample : again.samples) {
    if (sample.body.seconds < 15) continue;
    sample.body.heading = 1.5f + static_cast<float>(sample.body.seconds) * 0.02f;
    sample.body.place[1] = 9;
  }
  all.push_back(again);
  OtherTrack put = Someone(3, kStreet, "Passer-by", false);
  OnFoot(&put.samples, 0, 12, 110, 210);
  OnFoot(&put.samples, 12, 25, 140, 210);
  OnFoot(&put.samples, 25, 38, 90, 260);
  all.push_back(put);
  OtherTrack drove = Someone(3, kStreet, "Passer-by", false);
  OnFoot(&drove.samples, 0, 10, 110, 210);
  InSeat(&drove.samples, 10, 20, 77, 0);
  OnFoot(&drove.samples, 20, 38, 300, 210);
  drove.fought = true;
  all.push_back(drove);
  return all;
}

// Every piece is played where it was recorded, also when the film is opened again; the whole of it goes with the mark, and
// the pieces left are where they were when the first is taken out or the shot is cut.
void EachPieceIsWhereItWasRecorded() {
  for (const OtherTrack& track : InPieces()) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = OnTheStreet(40);
    recording.others = {track};
    Walked(&doc, recording);
    const Item* they = Named(doc, "Passer-by");
    CHECK(they && they->walks.size() >= 2);
    if (!they || they->walks.size() < 2) continue;
    const Off off = OffTheirWay(doc.shot(), *they, track, fps);
    CHECK(off.metres < 0.06 && off.turned < 0.02 && off.ticks > 25 * 30);
    const Document opened = OpenedAgain(doc);
    const Item* same = Named(opened, "Passer-by");
    CHECK(same && OffTheirWay(opened.shot(), *same, track, fps).metres < 0.06);

    // Moved and turned: all of it as one.
    const float turn = 0.7f;
    Item moved = *they;
    for (int i = 0; i < 3; ++i) moved.position[i] += 5.0f;
    moved.heading += turn * 57.29578f;
    OtherTrack there = track;
    for (OtherSample& sample : there.samples) {
      const float x = sample.body.place[0] - they->position[0], z = sample.body.place[2] - they->position[2];
      sample.body.place = {they->position[0] + 5 + x * std::cos(turn) + z * std::sin(turn), sample.body.place[1] + 5,
                           they->position[2] + 5 - x * std::sin(turn) + z * std::cos(turn)};
      sample.body.heading += turn;
    }
    const Off with = OffTheirWay(doc.shot(), moved, there, fps);
    CHECK(with.metres < 0.06 && with.turned < 0.02);

    // A film saved before the pieces had places of their own plays as it did: each goes on from the one before.
    Item before = *they;
    for (Walk& walk : before.walks) walk.apart = false;
    const std::vector<WalkBlock> blocks = WalkBlocksOf(before, fps, MeasuredGaits());
    for (size_t i = 1; i < blocks.size(); ++i) {
      const OnPath end = TakeAt(before.walks[i - 1].take, blocks[i - 1].from, blocks[i - 1].from_heading, blocks[i - 1].seconds);
      CHECK(blocks[i].from == end.position && blocks[i].from_heading == end.heading);
    }

    Item left = *they;
    left.walks.erase(left.walks.begin());
    CHECK(OffTheirWay(doc.shot(), left, track, fps).metres < 0.06);

    for (const int cut : {6, 15, 24}) {
      Shot shot = doc.shot();
      CHECK(TrimShot(&shot, cut * fps, shot.length - 2, fps, MeasuredGaits()));
      OtherTrack rest = track;
      rest.samples.erase(std::remove_if(rest.samples.begin(), rest.samples.end(), [&](const OtherSample& one) { return one.body.seconds < cut; }),
                         rest.samples.end());
      for (OtherSample& sample : rest.samples) sample.body.seconds -= cut;
      const auto its = std::find_if(shot.items.begin(), shot.items.end(), [&](const Item& item) { return item.id == they->id; });
      CHECK(its != shot.items.end());
      if (its == shot.items.end()) continue;
      const Off trimmed = OffTheirWay(shot, *its, rest, fps);
      CHECK(trimmed.metres < 0.06 && trimmed.turned < 0.02 && trimmed.ticks > 10 * 30);
    }
  }
}

// The recorded movement of the body too: in every piece it is where the track has it.
void EachPieceMovesWhereItWasRecorded() {
  for (const OtherTrack& seen : InPieces()) {
    BodyTrack track;
    track.feet_below = 0.98f;
    BodyWriter writer(&track);
    BodyLayout layout;
    layout.groups = {{1, 1}};
    for (const OtherSample& sample : seen.samples) {
      BodyBone body, bone;
      for (size_t i = 0; i < 3; ++i) body.place[i] = sample.body.place[i];
      body.place[1] += track.feet_below;
      body.turn[1] = std::sin(sample.body.heading / 2);
      body.turn[3] = std::cos(sample.body.heading / 2);
      body.turn_is = body.place_is = sample.seated ? BodyIs::Rest : BodyIs::Value;
      writer.Add(sample.body.seconds, layout, body, &bone, 1);
    }
    writer.Finish();
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = OnTheStreet(40);
    recording.others = {seen};
    recording.others[0].movement = 2;
    recording.movement = kFile;
    recording.movement_track = 0;
    Walked(&doc, recording);
    const Item* they = Named(doc, "Passer-by");
    CHECK(they && they->walks.size() >= 2);
    if (!they) continue;
    const std::vector<WalkBlock> blocks = WalkBlocksOf(*they, fps, MeasuredGaits());
    const std::vector<BodySpan> spans = BodySpansOf(*they, blocks, fps, [&](const BodyUse&) { return &track; });
    BodyReader reader;
    double worst = 0, turned = 0;
    int ticks = 0;
    for (const BodySpan& span : spans) {
      if (span.walk < 0) continue;
      const size_t walk = static_cast<size_t>(span.walk);
      for (double at = span.at; at < span.at + (span.until - span.from) / fps; at += 0.1) {
        BodyPose pose;
        WalkPoint place{};
        float heading = 0;
        if (!reader.At(track, at, &pose) || pose.body.place_is != BodyIs::Value) continue;
        CHECK(BodyPlace(track, &reader, they->walks[walk], blocks[walk], span, pose.body, &place, &heading));
        double apart = std::pow(place[1] + track.feet_below - pose.body.place[1], 2);
        for (const size_t i : {size_t{0}, size_t{2}}) apart += std::pow(place[i] - pose.body.place[i], 2);
        worst = std::max(worst, std::sqrt(apart));
        turned = std::max(turned, std::fabs(std::remainder(heading - 2.0 * std::atan2(pose.body.turn[1], pose.body.turn[3]), 2 * 3.14159265358979)));
        ++ticks;
      }
    }
    CHECK(ticks > 250 && worst < 0.02 && turned < 0.02);
  }
}

// Down for good at 5 s, called dead by the game at 12 s: they fall at 5 s, for whoever shot them then. Up again in between,
// they fall when they went down for the last time.
void WhoIsCalledDeadLaterFallsWhenTheyFell() {
  for (const bool up_again : {false, true}) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = OnTheStreet(20);
    OtherTrack guard = Someone(3, kStreet, "Passer-by", false);
    OnFoot(&guard.samples, 0, 20, 110, 210, 0);
    for (OtherSample& sample : guard.samples) {
      sample.down = sample.body.seconds > 4.99 && !(up_again && sample.body.seconds > 7 && sample.body.seconds < 8.99);
    }
    guard.died = 12;
    recording.gun = {AShot(4.9, 3)};
    recording.others = {guard};
    const Recorded made = Walked(&doc, recording);
    const Item* they = Named(doc, "Passer-by");
    CHECK(they && they->dies_at == (up_again ? 9 : 5) * fps);
    CHECK(they && they->killed_by == (up_again ? 0 : made.item));
    CHECK(they && !they->walks.empty() && TakeSeconds(they->walks.back().take) < (up_again ? 9.1 : 5.1));
    CHECK(they && InScene(doc.shot(), *they, 0, fps, MeasuredGaits()) && InScene(doc.shot(), *they, 19 * fps, fps, MeasuredGaits()));
  }
}

// Passed over by the aim, first followed then or there from the start: no living actor is made of a body.
void WhoWasDeadBeforeDoesNotDieAgain() {
  for (const double from : {6.0, 0.0}) {
    for (const bool down : {false, true}) {
      Document doc(GameFilm());
      Recording recording = OnTheStreet(12);
      OtherTrack body = Someone(3, kStreet, "Passer-by", false);
      OnFoot(&body.samples, from, 12, 110, 210, 0);
      for (OtherSample& sample : body.samples) sample.down = down;
      body.died = from;
      body.fought = true;
      GunSample aim = AShot(6, 3);
      aim.shooting = false;
      recording.gun = {aim};
      recording.others = {body};
      const Recorded made = Walked(&doc, recording);
      CHECK(Named(doc, "Passer-by") == nullptr);
      const Item* you = Find(doc, made.item);
      CHECK(you && you->gun.shots.empty() && you->gun.aims.size() == 1 && you->gun.aims[0].target == 0);
    }
  }
}

// Down already when they were first seen: shot at then they are left out when they lay there, and who the game calls dead
// only later lived until then.
void WhoLayThereIsNotShotDead() {
  for (const bool lay : {false, true}) {
    for (const double died : {6.0, 9.0}) {
      Document doc(GameFilm());
      const int fps = doc.film().fps;
      Recording recording = OnTheStreet(12);
      OtherTrack one = Someone(3, kStreet, "Passer-by", false);
      OnFoot(&one.samples, 6, 12, 110, 210, 0);
      for (OtherSample& sample : one.samples) sample.down = true;
      one.lay = lay;
      one.died = died;
      recording.gun = {AShot(6, 3)};
      recording.others = {one};
      Walked(&doc, recording);
      const Item* they = Named(doc, "Passer-by");
      CHECK((they != nullptr) == (died > 6 || !lay));
      CHECK(!they || they->dies_at == 6 * fps);
    }
  }
}

// The fall of one who died: from when they were down without a break; none before it, the moment they died.
void WhoDiedFellBefore() {
  std::vector<OtherSample> samples;
  OnFoot(&samples, 0, 12, 100, 200, 0);
  CHECK(FellAt(samples, {}, 6) == 6 && FellAt({}, {}, 6) == 6);
  for (OtherSample& sample : samples) sample.down = sample.body.seconds > 7.99;
  CHECK(FellAt(samples, {}, 6) == 6 && std::fabs(FellAt(samples, {}, 10) - 8) < 1e-6 && std::fabs(FellAt(samples, {}, 8.1) - 8) < 1e-6);
  for (OtherSample& sample : samples) sample.down = true;
  CHECK(FellAt(samples, {}, 10) == 0);
}

// Down, but still firing, or making their way: that fall was not their death. A shot that goes as they fall and the way they
// are thrown or slide in it say nothing.
void WhoFightsOnAfterAFallDidNotDieOfIt() {
  std::vector<OtherSample> samples;
  OnFoot(&samples, 0, 20, 100, 200, 0);
  for (OtherSample& sample : samples) sample.down = sample.body.seconds > 7.99;
  const auto fell_at = [&](const std::vector<OtherSample>& way, const std::vector<GunSample>& gun) {
    const double fell = FellAt(way, gun, 15), down = DownSince(way, gun);
    CHECK(fell == 15 || std::fabs(fell - 8) < 1e-6);
    CHECK((down < 0) == (fell == 15) && (down < 0 || std::fabs(down - 8) < 1e-6));
    return fell;
  };
  CHECK(fell_at(samples, {}) < 9);
  CHECK(fell_at(samples, {AShot(5, 3), AShot(8.3, 3)}) < 9);
  CHECK(fell_at(samples, {AShot(5, 3), AShot(11, 3)}) == 15);
  GunSample aims = AShot(11, 3);
  aims.shooting = false;
  CHECK(fell_at(samples, {aims}) < 9);
  CHECK(FellAt(samples, {AShot(17, 3)}, 15) < 9);   // the game called them dead before
  std::vector<OtherSample> thrown = samples, crawls = samples;
  for (OtherSample& sample : thrown) sample.body.place[0] += 4 * static_cast<float>(std::clamp(sample.body.seconds - 8, 0.0, 1.5));
  for (OtherSample& sample : crawls) sample.body.place[2] += 0.4f * static_cast<float>(std::max(0.0, sample.body.seconds - 9));
  CHECK(fell_at(thrown, {}) < 9);
  CHECK(fell_at(crawls, {}) == 15);

  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = OnTheStreet(20);
  OtherTrack guard = Someone(3, kStreet, "Passer-by", false);
  guard.samples = samples;
  guard.died = 15;
  guard.gun = {AShot(11, -1)};
  recording.gun = {AShot(7.9, 3)};
  recording.others = {guard};
  Walked(&doc, recording);
  const Item* they = Named(doc, "Passer-by");
  CHECK(they && they->dies_at == 15 * fps && !they->walks.empty() && TakeSeconds(they->walks.back().take) > 14.9);
}

// Somebody aimed at who dies of something else, or long after they were shot at: whoever aimed did not kill them, so the
// film adds no shot of theirs (KeepGuns).
void AnAimFiresNoShot() {
  for (const bool shot_before : {false, true}) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = OnTheStreet(12);
    OtherTrack one = Someone(3, kStreet, "Passer-by", false);
    OnFoot(&one.samples, 0, 12, 110, 210, 0);
    one.died = 8;
    for (int i = 0; i < 8 * 30; ++i) {
      GunSample tick = AShot(i / 30.0, 3);
      tick.shooting = shot_before && i == 60;
      recording.gun.push_back(tick);
    }
    recording.others = {one};
    const Recorded made = Walked(&doc, recording);
    const Item* they = Named(doc, "Passer-by");
    const Item* you = Find(doc, made.item);
    CHECK(they && they->dies_at == 8 * fps && they->killed_by == 0);
    CHECK(you && you->gun.shots.size() == (shot_before ? 1u : 0u) && !you->gun.aims.empty());
  }
}

// Vehicles full of people who were fought beside others that only came by: whoever has the wheel of one that is kept is
// kept, as without the fight.
void FightersLeaveTheDriversTheirSeats() {
  for (const bool fight : {false, true}) {
    std::vector<OtherTrack> tracks;
    const auto car = [&](int key, float x) {
      tracks.push_back(ThatCar(0, 8, x));
      tracks.back().key = key;
    };
    const auto on = [&](int key, int in, int seat) {
      tracks.push_back(Someone(key, kStreet, "Rider", false));
      InSeat(&tracks.back().samples, 0, 8, in, seat);
    };
    for (int c = 0; c < 5; ++c) {
      car(50 + c, 130.0f + c * 4);
      for (int seat = 0; seat < 4; ++seat) {
        on(100 + c * 4 + seat, 50 + c, seat);
        tracks.back().fought = fight;
      }
    }
    for (int c = 0; c < 3; ++c) {
      car(60 + c, 104.0f + c * 3);
      on(200 + c, 60 + c, 0);
      on(210 + c, 60 + c, 1);
    }
    const KeptRoom room{8, 10, 16};
    const std::vector<KeptOther> kept = KeptOthers(tracks, OnTheStreet(8).body, {}, {}, room);
    int cars = 0, wheels = 0, riders = 0;
    for (const KeptOther& one : kept) {
      cars += one.track->vehicle;
      riders += !one.track->vehicle;
      wheels += !one.track->vehicle && one.way.parts.front().seat == 0;
    }
    CHECK(cars == room.vehicles && wheels == cars);
    CHECK(riders == (fight ? 5 * 4 + 3 : room.riders));
  }
}

// Knocked over and up again is not down; down until the end is, from when they last went down.
void WhoNeverGetsUpIsDown() {
  std::vector<OtherSample> samples;
  OnFoot(&samples, 0, 12, 100, 200, 0);
  CHECK(DownSince(samples, {}) < 0 && DownSince({}, {}) < 0);
  for (OtherSample& sample : samples) sample.down = sample.body.seconds > 2 && sample.body.seconds < 4;
  CHECK(DownSince(samples, {}) < 0);
  for (OtherSample& sample : samples) sample.down = sample.down || sample.body.seconds > 7.99;
  CHECK(std::fabs(DownSince(samples, {}) - 8) < 1e-6);
  for (OtherSample& sample : samples) sample.down = sample.body.seconds > 11.5;
  CHECK(DownSince(samples, {}) < 0);
}

// The one played first is far away for a while and back: they are put there, they do not run a kilometre.
void WhoWasFarAwayMeanwhileIsPutThere() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording;
  recording.seconds = 20;
  for (int i = 0; i <= 20 * 30; ++i) {
    const double t = i / 30.0;
    if (t > 5 && t < 15) continue;
    recording.body.push_back(Body(50 + t, (t <= 5 ? 100 : 900) + static_cast<float>(t), 200));
  }
  const Recorded made = AddRecordedWalk(&doc, 0, kJason, "Jason", "", recording, MeasuredGaits());
  const Item* you = Find(doc, made.item);
  CHECK(you && std::fabs(StandOf(*you, 14 * fps, fps, MeasuredGaits()).position[0] - 105) < 0.2f);
  CHECK(you && std::fabs(StandOf(*you, 16 * fps, fps, MeasuredGaits()).position[0] - 916) < 0.2f);
  // Near enough to have walked there, they did.
  for (BodySample& sample : recording.body) {
    if (sample.seconds >= 65) sample.place[0] -= 790;
  }
  Document walked(GameFilm());
  const Recorded near_by = AddRecordedWalk(&walked, 0, kJason, "Jason", "", recording, MeasuredGaits());
  you = Find(walked, near_by.item);
  CHECK(you && StandOf(*you, 10 * fps, fps, MeasuredGaits()).position[0] > 107 && StandOf(*you, 10 * fps, fps, MeasuredGaits()).position[0] < 123);
}

// An actor of the person's character shot at by the other one: the target is the actor, not a stranger.
void WhomTheOtherOneAimedAtIsTheActor() {
  Document doc(GameFilm());
  Recording recording;
  recording.seconds = 8;
  recording.body_key = 4;
  for (int i = 0; i <= 8 * 30; ++i) recording.body.push_back(Body(50 + i / 30.0, 100, 200));
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  OnFoot(&jason.samples, 0, 8, 110, 200, 0);
  for (int i = 0; i < 60; ++i) {
    GunSample aim;
    aim.seconds = 2 + i / 30.0;
    aim.weapon = 0x1B06D571u;
    aim.aiming = true;
    aim.target = 4;
    jason.gun.push_back(aim);
  }
  recording.others = {jason};
  const Recorded made = AddRecordedWalk(&doc, 0, kLucia, "Lucia", "", recording, MeasuredGaits());
  const Item* he = Named(doc, "Jason");
  CHECK(he && he->gun.aims.size() == 1 && he->gun.aims[0].target == made.item);
}

// --- what a recording does to one before it, and to the vehicles in it ---

Recorded DriveAgain(Document* doc, const Recording& recording, const Recorded& before) {
  RecordedDriver driver;
  driver.item = before.driver;
  driver.kit = kLucia;
  return AddRecordedDrive(doc, before.item, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits(), &driver);
}

// Each lead in a car of their own, one close behind the other: neither holds the other up. Fails when the one that is no
// passer-by stands from the first frame the two are close.
void TwoCarsOfOneRecordingDriveBumperToBumper() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(0, 10, 10);
  OtherTrack behind = ThatCar(0, 10);
  for (OtherSample& sample : behind.samples) sample.body.place = {100, 2, 204.6f - static_cast<float>(sample.body.seconds) * 8};
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  InSeat(&jason.samples, 0, 10, kThatCar, 0);
  recording.others = {behind, jason};
  const Recorded made = Drive(&doc, recording);
  const Item* his = Find(doc, made.Of(kThatCar));
  CHECK(his && !his->passing);
  const DriveTracks tracks = BakeDrives(doc.shot().items, fps, DriveWorld{});
  CHECK(tracks.clashes.empty());
  if (!his) return;
  for (const int id : {made.item, his->id}) {
    const std::shared_ptr<const DriveTrack> track = TrackOf(tracks, id);
    CHECK(track && std::fabs(TrackAt(*track, 9 * fps).position[2] - (id == made.item ? 128.0f : 132.6f)) < 0.5f);
  }
}

// The same car recorded again: who sat beside the person the first time makes room, or is the same one again. Fails when
// the new one has no seat, or when the lead is there twice.
void TheSameCarRecordedAgainSeatsWhoIsInItNow() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording first = ADrive(0, 10, 10);
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  InSeat(&jason.samples, 0, 10, kOwnCar, 1);
  OtherTrack behind = Someone(1, kStreet, "Passenger", true);
  InSeat(&behind.samples, 0, 10, kOwnCar, 2);
  first.others = {jason, behind};
  const Recorded before = Drive(&doc, first);
  const int by_hand = doc.AddItem(ItemKind::Actor, "By hand");
  if (Item* edit = doc.EditItem(by_hand, "test")) edit->kit = kStreet;
  CHECK(SeatActor(&doc, by_hand, before.item, 3));

  // Now he walks to it and gets in after three seconds, and somebody else is on the seat behind.
  Recording second = ADrive(0, 10, 10);
  jason = Someone(0, kJason, "Jason 2", true);
  OnFoot(&jason.samples, 0, 3, 95, 200);
  InSeat(&jason.samples, 3, 10, kOwnCar, 1);
  behind = Someone(1, "a_m_m_another_00", "Passenger 2", true);
  InSeat(&behind.samples, 0, 10, kOwnCar, 2);
  second.others = {jason, behind};
  const Recorded again = DriveAgain(&doc, second, before);
  CHECK(again.item == before.item && again.driver == before.driver);
  const Item* he = Named(doc, "Jason");
  CHECK(he && !Named(doc, "Jason 2") && he->rides == again.item && he->seat == 1 && he->rides_from == 3 * fps && he->rides_until == -1);
  CHECK(he && he->walks.size() == 1 && again.Of(0) == he->id);
  if (he) {
    for (int frame = 0; frame <= 10 * fps; frame += 7) CHECK(InScene(doc.shot(), *he, frame, fps, MeasuredGaits()));
  }
  const Item* back = Named(doc, "Passenger 2");
  CHECK(back && back->rides == again.item && back->seat == 2 && back->rides_from == 0 && !Named(doc, "Passenger"));
  const Item* hand = Find(doc, by_hand);
  CHECK(hand && hand->rides == again.item && hand->seat == 3);
  CHECK(People(doc) == 4);
  CHECK(doc.Undo() && Named(doc, "Passenger") && !Named(doc, "Passenger 2") && Named(doc, "Jason")->rides_from == 0);
}

// Who goes with the person comes in the look they were seen in, and in the new one when the same one is recorded again; so does
// one the film had chosen a look for. One that was chosen by hand stays, in the film as it is saved too.
void WhoGoesAlongIsInTheLookTheyWere() {
  Document doc(GameFilm());
  Recording recording = ADrive(0, 10, 10);
  OtherTrack friend_of_theirs = Someone(0, kStreet, "Passenger", true);
  InSeat(&friend_of_theirs.samples, 0, 10, kOwnCar, 1);
  friend_of_theirs.outfit = 4;
  recording.others = {friend_of_theirs};
  const auto take = [&recording](Document* film, const Recorded& before, int outfit) {
    recording.others.front().outfit = outfit;
    const Recorded made = DriveAgain(film, recording, before);
    CHECK(made.Of(0) == before.Of(0));
    const Item* they = Find(*film, made.Of(0));
    return they ? they->outfit : -1;
  };
  const Recorded made = Drive(&doc, recording);
  const Item* they = Find(doc, made.Of(0));
  CHECK(they && they->outfit == 4);
  CHECK(take(&doc, made, 8) == 8);
  CHECK(take(&doc, made, 0) == 8);   // not read this time
  // One the film chose, as nothing was read; and it is known when the film is opened again.
  doc.AmendItem(made.Of(0), [](Item* one) { GiveLook(one, 25); });
  Film saved;
  std::string why;
  CHECK(FilmFromText(FilmToText(doc.film()), &saved, &why));
  Document opened(saved);
  CHECK(take(&opened, made, 8) == 8);
  CHECK(take(&doc, made, 8) == 8);
  // By hand.
  if (Item* edit = doc.EditItem(made.Of(0), "test")) edit->outfit = 3;
  CHECK(take(&doc, made, 6) == 3);
  CHECK(FilmFromText(FilmToText(doc.film()), &saved, &why));
  Document by_hand(saved);
  CHECK(take(&by_hand, made, 6) == 3);
  // A film of 0.2.9 does not say who chose: of a recording's people it was the film, but for a few.
  std::string old = FilmToText(doc.film());
  const std::string now = "\"features\": 9";
  CHECK(old.find(now) != std::string::npos);
  old.replace(old.find(now), now.size(), "\"features\": 8");
  CHECK(FilmFromText(old, &saved, &why));
  Document of_before(saved);
  CHECK(take(&of_before, made, 6) == 6);
}

// Recorded again the other way round: the one who had the wheel sits beside the person, who has it now.
void TheyChangedSeatsForTheSecondRecording() {
  Document doc(GameFilm());
  Recording first = ADrive(0, 10, 10);
  for (const BodySample& sample : first.car) first.seats.push_back({sample.seconds, -1, 1});
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  InSeat(&jason.samples, 0, 10, kOwnCar, 0);
  first.others = {jason};
  const Recorded before = Drive(&doc, first);
  Recording second = ADrive(0, 10, 10);
  jason = Someone(0, kJason, "Jason 2", true);
  InSeat(&jason.samples, 0, 10, kOwnCar, 1);
  second.others = {jason};
  const Recorded again = DriveAgain(&doc, second, before);
  const Item* you = Find(doc, again.driver);
  const Item* he = Named(doc, "Jason");
  CHECK(People(doc) == 2 && you && you->seat == 0 && you->rides == again.item && he && he->seat == 1 && he->rides == again.item);
}

// A lead of a recording that stays in the film is not taken for another one's.
void AnotherActorsRecordingBringsItsOwnCompany() {
  Document doc(GameFilm());
  Recording first = ADrive(0, 10, 10);
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  InSeat(&jason.samples, 0, 10, kOwnCar, 1);
  first.others = {jason};
  const Recorded before = Drive(&doc, first);
  Recording second = ADrive(0, 6, 6);
  jason = Someone(0, kJason, "Jason 2", true);
  InSeat(&jason.samples, 0, 6, kOwnCar, 1);
  second.others = {jason};
  const Recorded made = Drive(&doc, second);
  CHECK(made.item != before.item && Named(doc, "Jason") && Named(doc, "Jason 2"));
  CHECK(Named(doc, "Jason") && Named(doc, "Jason")->rides == before.item);
}

// The film was opened again, so nobody knows any more who played the person: they are the one the recording made for that,
// and nobody is left standing in the road.
void WhoPlayedThePersonIsKnownFromTheFilm() {
  for (const bool other_lead : {false, true}) {
    Document doc(GameFilm());
    Recording first = ADrive(0, 10, 10);
    OtherTrack jason = Someone(0, kJason, "Jason", true);
    InSeat(&jason.samples, 0, 10, kOwnCar, 1);
    first.others = {jason};
    const Recorded before = Drive(&doc, first);
    doc = OpenedAgain(doc);
    // The same car once more: as Lucia again, or as Jason with her beside him.
    Recording second = ADrive(0, 6, 6);
    OtherTrack beside = Someone(0, other_lead ? kLucia : kJason, other_lead ? "Lucia 2" : "Jason 2", true);
    InSeat(&beside.samples, 0, 6, kOwnCar, 1);
    second.others = {beside};
    RecordedDriver driver;
    driver.kit = other_lead ? kJason : kLucia;
    driver.name = other_lead ? "Jason 2" : "Lucia 2";
    const Recorded made = AddRecordedDrive(&doc, before.item, "Vehicles/Sports/banshee/Banshee", "Banshee", "", second, MeasuredGaits(), &driver);
    CHECK(made.item == before.item && People(doc) == 2);
    const Item* lucia = Named(doc, "Lucia");
    const Item* he = Named(doc, "Jason");
    CHECK(lucia && he && lucia->rides == made.item && he->rides == made.item);
    CHECK(lucia && he && lucia->seat == (other_lead ? 1 : 0) && he->seat == (other_lead ? 0 : 1));
    CHECK(made.driver == (other_lead ? (he ? he->id : -1) : (lucia ? lucia->id : -1)));
    // There all along whoever plays the person, and in the scene with them who goes along.
    const Item* you = Find(doc, made.driver);
    CHECK(you && !you->passing && InScene(doc.shot(), *you, 0, doc.film().fps, MeasuredGaits()));
  }
  // One the person seated by hand is theirs: she stays, on foot.
  Document doc(GameFilm());
  const Recorded before = Drive(&doc, ADrive(0, 10, 10));
  const int by_hand = doc.AddItem(ItemKind::Actor, "Lucia by hand");
  if (Item* edit = doc.EditItem(by_hand, "Kind")) {
    edit->kit = kLucia;
    edit->marked = true;
  }
  SeatActor(&doc, by_hand, before.item, 0);
  RecordedDriver driver;
  driver.kit = kLucia;
  driver.name = "Lucia 2";
  AddRecordedDrive(&doc, before.item, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(0, 6, 6), MeasuredGaits(), &driver);
  const Item* hers = Find(doc, by_hand);
  CHECK(hers && hers->rides == 0 && hers->marked);
}

// A car of the street that only came by in an earlier recording is driven off in: that recording stays whole.
void ACarThatCameByIsNotTheRecording() {
  Document doc(GameFilm());
  Recording first;
  first.seconds = 10;
  first.body_key = 4;
  for (int i = 0; i <= 10 * 30; ++i) first.body.push_back(Body(50 + i / 30.0, 100 + static_cast<float>(i) / 30, 200));
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  OnFoot(&jason.samples, 0, 10, 101, 201, 1);
  OtherTrack street = ThatCar(2, 8);
  street.driver_kit = kStreet;
  street.driver_name = "Driver";
  first.others = {jason, street};
  const Recorded before = AddRecordedWalk(&doc, 0, kLucia, "Lucia", "", first, MeasuredGaits());
  const int car = before.Of(kThatCar);
  const Item* passes = Find(doc, car);
  CHECK(passes && passes->passing);
  Recording second = ADrive(0, 6, 6);
  jason = Someone(0, kJason, "Jason 2", true);
  InSeat(&jason.samples, 0, 6, kOwnCar, 1);
  second.others = {jason};
  RecordedDriver driver;
  driver.kit = kLucia;
  driver.name = "Lucia 2";
  AddRecordedDrive(&doc, car, "Vehicles/Sedans/allander/Allander", "Allander", "", second, MeasuredGaits(), &driver);
  const Item* he = Named(doc, "Jason");
  const Item* she = Named(doc, "Lucia");
  CHECK(he && he->walks.size() == 1 && he->walks[0].name == before.name && he->rides == 0);
  CHECK(she && she->walks.size() == 1 && she->walks[0].name == before.name);
  CHECK(Named(doc, "Jason 2") && Named(doc, "Lucia 2"));
}

// Getting out as the recording begins, or trying a door on the way: on foot is what they are, and all of it is kept.
void OutOfTheCarAtOnce() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Recorded made = Drive(&doc, ADrive(0, 0.2, 60));
  const Item* you = Find(doc, made.driver);
  CHECK(you && RidesOf(*you).empty() && you->walks.size() == 1);
  CHECK(you && !you->walks.empty() && you->walks[0].start <= 0.25 * fps && you->walks[0].take.back().seconds > 59);

  // Two ticks in it, in the middle of a film with few frames, then on foot, and later in it for good.
  Film film = GameFilm();
  film.fps = 12;
  Document slow(film);
  Recording recording = ADrive(149 / 30.0, 151 / 30.0, 20);
  for (int i = 0; i < 5 * 30; ++i) recording.car.push_back(Body(60 + i / 30.0, 80, 200 - static_cast<float>(i)));
  recording.body.erase(std::remove_if(recording.body.begin(), recording.body.end(),
                                      [](const BodySample& sample) { return sample.seconds >= 60 - 1e-6 && sample.seconds < 65; }),
                       recording.body.end());
  for (const BodySample& sample : recording.car) recording.seats.push_back({sample.seconds, -1, 0});
  const Recorded again = Drive(&slow, recording);
  you = Find(slow, again.driver);
  CHECK(you && !RidesOf(*you).empty() && RidesOf(*you).back().from == 120 && RidesOf(*you).back().until == 180);
  CHECK(you && !you->walks.empty() && you->walks.back().start == 180);
}

// The second lead drives a vehicle the film has: it is that one, with the new drive, and no other stands in it.
void TheFilmsOwnVehicleStaysTheSame() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Recorded before = Drive(&doc, ADrive(0, 10, 10));
  Recording recording;
  recording.seconds = 8;
  recording.body_key = 4;
  for (int i = 0; i <= 8 * 30; ++i) recording.body.push_back(Body(50 + i / 30.0, 60, 200));
  OtherTrack car = ThatCar(0, 8);
  car.item = before.item;
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  InSeat(&jason.samples, 0, 8, kThatCar, 0);
  recording.others = {jason, car};
  const Recorded made = AddRecordedWalk(&doc, 0, kLucia, "Lucia 2", "", recording, MeasuredGaits());
  int vehicles = 0;
  for (const Item& item : doc.shot().items) vehicles += item.kind == ItemKind::Vehicle ? 1 : 0;
  CHECK(vehicles == 1 && made.Of(kThatCar) == before.item);
  CHECK(std::find(made.others.begin(), made.others.end(), before.item) == made.others.end());
  const Item* same = Find(doc, before.item);
  CHECK(same && !same->passing && same->name == "Banshee" && same->drives.size() == 1 && same->drives[0].name == made.name && same->position[0] == 104);
  const Item* he = Named(doc, "Jason");
  CHECK(he && he->rides == before.item && he->seat == 0 && RiderOn(doc.shot(), before.item, 0) != 0);
  const DriveTracks tracks = BakeDrives(doc.shot().items, fps, DriveWorld{});
  CHECK(tracks.clashes.empty());
}

// The person's own vehicle that was not seen for a while stands meanwhile: it does not glide there.
void AVehicleNotSeenForAWhileStands() {
  Document doc(GameFilm());
  Recording recording = ADrive(0, 12, 12);
  for (const BodySample& sample : recording.car) recording.seats.push_back({sample.seconds, -1, 0});
  recording.car.erase(std::remove_if(recording.car.begin(), recording.car.end(),
                                     [](const BodySample& sample) { return sample.seconds > 53 && sample.seconds < 58; }),
                      recording.car.end());
  const Recorded made = Drive(&doc, recording);
  const Item* car = Find(doc, made.item);
  CHECK(car && car->drives.size() == 1);
  if (!car || car->drives.empty()) return;
  const std::vector<BodyKey>& take = car->drives[0].take;
  CHECK(std::fabs(TakeAt(take, {100, 2, 200}, 0, 7).position[2] - 176) < 0.2f);
  CHECK(std::fabs(TakeAt(take, {100, 2, 200}, 0, 9).position[2] - 128) < 0.2f);
}

// One takes the seat while the one before is still on it: they are there in the moment between.
void WhoWaitsForASeatIsInTheScene() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(0, 16, 16);
  recording.others.push_back(ThatCar(0, 16));
  OtherTrack driver = Someone(5, kStreet, "Driver", false);
  InSeat(&driver.samples, 0, 12, kThatCar, 0, 104);
  OnFoot(&driver.samples, 12, 16, 106, 200);
  OtherTrack next = Someone(6, kStreet, "Next", false);
  OnFoot(&next.samples, 0, 11, 115.5f, 200, -1);
  InSeat(&next.samples, 11, 16, kThatCar, 0, 104);
  recording.others.push_back(driver);
  recording.others.push_back(next);
  Drive(&doc, recording);
  const Item* he = Named(doc, "Next");
  const Item* had = Named(doc, "Driver");
  CHECK(he && had && he->seat == 0 && had->seat == 0 && he->rides != 0 && he->rides == had->rides);
  CHECK(he && had && had->rides_until > 0 && he->rides_from >= had->rides_until && he->rides_until == -1);
  if (!he) return;
  for (int frame = 0; frame < 16 * fps - 4; ++frame) CHECK(InScene(doc.shot(), *he, frame, fps, MeasuredGaits()));   // the car leaves then
}

// Gone in a vehicle the film has not, to the end or all along: they stand where they got in.
void WhoNeverComesBackWaitsToTheEnd() {
  for (const double in : {3.0, 0.0}) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = ADrive(0, 9, 9);
    OtherTrack jason = Someone(0, kJason, "Jason", true);
    OnFoot(&jason.samples, 0, in, 100, 220);
    InSeat(&jason.samples, in, 9, 5, 1, in > 0 ? 300.0f : 100.0f, 220);
    recording.others = {jason};
    recording.movement = kFile;
    recording.others[0].movement = 2;
    Drive(&doc, recording);
    const Item* he = Named(doc, "Jason");
    CHECK(he && he->rides == 0 && he->walks.size() == 1 && !he->walks[0].body.has());
    if (!he || he->walks.empty()) continue;
    for (int frame = 0; frame <= 8 * fps; frame += 9) CHECK(InScene(doc.shot(), *he, frame, fps, MeasuredGaits()));
    CHECK(std::fabs(TakeAt(he->walks[0].take, {100, 2, 220}, 0, 8).position[0] - (in > 0 ? 104.5f : 100.0f)) < 0.2f);
  }
}

// On another seat for the first moment: they sit where they sat from then on, and what comes after is kept.
void ASeatChangedAtTheStartIsTheSeatTheyHave() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(0, 8, 12);
  for (const BodySample& sample : recording.car) recording.seats.push_back({sample.seconds, -1, sample.seconds < 50.15 ? 1 : 0});
  const Recorded made = Drive(&doc, recording);
  const Item* you = Find(doc, made.driver);
  CHECK(you && you->rides == made.item && you->seat == 0 && you->rides_from == 0 && you->rides_until == 8 * fps && you->later_rides.empty());
  CHECK(you && you->walks.size() == 1 && you->walks[0].start == 8 * fps);
}

// The person's character in and out of their vehicle, which stands there all along: each spell up to its second, on a seat, on
// foot, or in the vehicle on no seat yet (getting in, or only at a door).
constexpr int kNotIn = -2;
constexpr int kGettingIn = -1;
struct Spell {
  double until = 0;
  int seat = kNotIn;
};
Recording InAndOut(const std::vector<Spell>& spells) {
  Recording recording;
  recording.seconds = spells.back().until;
  recording.car_key = kOwnCar;
  size_t spell = 0;
  for (int i = 0; i / 30.0 < recording.seconds - 1e-9; ++i) {
    const double t = i / 30.0;
    while (t >= spells[spell].until - 1e-9) ++spell;
    recording.car.push_back(Body(50 + t, 100, 200));
    if (spells[spell].seat == kNotIn) recording.body.push_back(Body(50 + t, 97, 200));
    else recording.seats.push_back({50 + t, -1, spells[spell].seat});
  }
  return recording;
}
// Whether two of the film's people are on one seat at a frame of it.
bool TwoOnASeat(const Document& doc) {
  for (int frame = 0; frame < doc.shot().length; ++frame) {
    std::vector<int> taken;
    for (const Item& item : doc.shot().items) {
      Riding riding;
      if (item.kind != ItemKind::Actor || !RidesAt(doc.shot(), item, frame, &riding)) continue;
      const int seat = riding.vehicle * kMostSeats + riding.seat;
      if (std::find(taken.begin(), taken.end(), seat) != taken.end()) return true;
      taken.push_back(seat);
    }
  }
  return false;
}

// Both get out and change seats: getting in belongs to the seat they get to. Fails when it is on the one they had before,
// which somebody else has by then.
void GettingInIsOnTheSeatTheyGetTo() {
  const Recording recording = InAndOut({{4, 1}, {8, kNotIn}, {9.5, kGettingIn}, {14, 0}});
  const std::vector<RecordedRide> spans = RecordedRides(recording);
  CHECK(spans.size() == 2 && spans[0].seat == 1 && spans[0].last < 54);
  CHECK(spans.size() == 2 && spans[1].seat == 0 && std::fabs(spans[1].first - 58) < 1e-6);

  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording both = recording;
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  InSeat(&jason.samples, 0, 4, kOwnCar, 0);
  OnFoot(&jason.samples, 4, 7.5, 103, 200, 0);
  InSeat(&jason.samples, 7.5, 9, kOwnCar, -1);
  InSeat(&jason.samples, 9, 14, kOwnCar, 1);
  both.others = {jason};
  const Recorded made = Drive(&doc, both);
  const Item* you = Find(doc, made.driver);
  const Item* he = Named(doc, "Jason");
  const std::vector<Ride> yours = you ? RidesOf(*you) : std::vector<Ride>();
  const std::vector<Ride> his = he ? RidesOf(*he) : std::vector<Ride>();
  CHECK(yours.size() == 2 && yours[0].seat == 1 && yours[0].until == 4 * fps && yours[1].seat == 0 && yours[1].from == 8 * fps && yours[1].until == -1);
  CHECK(his.size() == 2 && his[0].seat == 0 && his[0].until == 4 * fps && his[1].seat == 1 && his[1].from == static_cast<int>(7.5 * fps) &&
        his[1].until == -1);
  CHECK(!TwoOnASeat(doc) && SameRides(doc, OpenedAgain(doc)));

  // Over to another seat without getting out: on the one they had until they are on the next.
  const std::vector<RecordedRide> slid = RecordedRides(InAndOut({{4, 1}, {5, kGettingIn}, {8, 0}}));
  CHECK(slid.size() == 2 && slid[0].seat == 1 && std::fabs(slid[0].last - 55) < 0.05 && slid[1].seat == 0);
}

// At a door and never on a seat: they were on foot, and whoever has the wheel keeps it. Fails when they are at the wheel.
void WhoOnlyTriedADoorIsOnFoot() {
  Document doc(GameFilm());
  Recording recording = InAndOut({{5, kNotIn}, {6.5, kGettingIn}, {12, kNotIn}});
  OtherTrack jason = Someone(0, kJason, "Jason", true);
  InSeat(&jason.samples, 0, 12, kOwnCar, 0);
  recording.others = {jason};
  CHECK(RecordedRides(recording).empty());
  const Recorded made = Drive(&doc, recording);
  const Item* you = Find(doc, made.driver);
  const Item* he = Named(doc, "Jason");
  CHECK(you && RidesOf(*you).empty() && you->marked && you->position[0] == 97);
  CHECK(he && he->rides == made.item && he->seat == 0 && he->rides_from == 0 && he->rides_until == -1);
  // At the door as the recording begins: their walk has the time it was recorded at. Fails when it starts with the film.
  Recording at_a_door = InAndOut({{1.5, kGettingIn}, {8, kNotIn}});
  for (BodySample& sample : at_a_door.body) sample.place[0] += static_cast<float>((sample.seconds - 51.5) * 1.5);
  Document late(GameFilm());
  const Item* walker = Find(late, Drive(&late, at_a_door).driver);
  CHECK(walker && RidesOf(*walker).empty() && walker->walks.size() == 1 && walker->walks[0].start == late.film().fps * 3 / 2);
  // Out of a seat, and then at a door in vain: only the seat is one.
  const std::vector<RecordedRide> once = RecordedRides(InAndOut({{4, 1}, {6, kNotIn}, {7, kGettingIn}, {9, kNotIn}}));
  CHECK(once.size() == 1 && once[0].seat == 1 && once[0].last < 54);
  // A recording that knows of no seats at all has the person at the wheel.
  recording = ADrive(2, 8, 10);
  const std::vector<RecordedRide> wheel = RecordedRides(recording);
  CHECK(recording.seats.empty() && wheel.size() == 1 && wheel[0].seat == 0 && std::fabs(wheel[0].first - 52) < 1e-6);
  // One that knows they were on none has them on foot, all their time at the door too (OutAtTheSeat).
  Recording never = InAndOut({{12, kNotIn}});
  never.seats_known = true;
  Document walked(GameFilm());
  CHECK(!never.car.empty() && RecordedRides(never).empty());
  const Item* walks = Find(walked, Drive(&walked, never).driver);
  CHECK(walks && RidesOf(*walks).empty() && walks->marked && walks->position[0] == 97);
}

// Who died as company in the last recording and is the person played in this one lives. Fails when they fall at the moment
// of the last one.
void WhoPlaysThePersonNowDoesNotDieOfTheLastRecording() {
  for (const bool drives : {true, false}) {
    Document doc(GameFilm());
    Recording first = ADrive(0, 10, 10);
    OtherTrack jason = Someone(0, kJason, "Jason", true);
    InSeat(&jason.samples, 0, 10, kOwnCar, 1);
    jason.died = 5;
    first.others = {jason};
    const Recorded before = Drive(&doc, first);
    const int his = before.Of(0);
    CHECK(Find(doc, his) && Find(doc, his)->dies_at == 5 * doc.film().fps);
    if (Item* edit = doc.EditItem(his, "Killed")) edit->killed_by = before.driver;
    Recorded made;
    if (drives) {
      RecordedDriver driver;
      driver.kit = kJason;
      driver.name = "Jason 2";
      made = AddRecordedDrive(&doc, before.item, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(0, 8, 8), MeasuredGaits(), &driver);
      CHECK(made.driver == his);
    } else {
      made = AddRecordedWalk(&doc, his, kJason, "Jason 2", "", ADrive(8, 8, 8), MeasuredGaits());
      CHECK(made.item == his);
    }
    const Item* he = Find(doc, his);
    CHECK(he && he->dies_at == -1 && he->killed_by == 0 && he->later_rides.empty());
    CHECK(doc.Undo() && doc.Undo() && Find(doc, his) && Find(doc, his)->dies_at == 5 * doc.film().fps);
  }
}

// Who was in a seat all along has no take to say that their movement was not taken: it is told by the seat, with the
// recording's name. Not of one whose movement was taken, who has a take, or whom somebody seated by hand.
void WhoOnlySatWithoutMovementIsKnown() {
  for (const bool taken : {false, true}) {
    Document doc(GameFilm());
    Recording recording = ADrive(0, 10, 10);
    OtherTrack jason = Someone(0, kJason, "Jason", true);
    InSeat(&jason.samples, 0, 10, kOwnCar, 1);
    OtherTrack walker = Someone(1, kStreet, "Walker", true);
    OnFoot(&walker.samples, 0, 4, 96, 200);
    InSeat(&walker.samples, 4, 10, kOwnCar, 3);
    recording.others = {jason, walker};
    if (taken) {
      recording.movement = kFile;
      recording.movement_track = 0;
      recording.movement_from = 50;
      recording.others[0].movement = 1;
      recording.others[1].movement = 2;
    }
    const Recorded made = Drive(&doc, recording);
    const Document again = OpenedAgain(doc);
    for (const Document* film : {static_cast<const Document*>(&doc), &again}) {
      const auto only_sat = [&](int id, std::string* take) {
        const Item* item = Find(*film, id);
        CHECK(item != nullptr);
        return item && OnlySatInARecording(film->shot(), *item, take);
      };
      std::string take;
      CHECK(only_sat(made.Of(0), &take) == !taken && (taken || take == made.name));
      CHECK(only_sat(made.driver, &take) == !taken && (taken || take == made.name));
      CHECK(!only_sat(made.Of(1), &take) && !only_sat(made.item, &take));
    }
    const int extra = doc.AddItem(ItemKind::Actor, "Extra", "extra", false);
    CHECK(SeatActor(&doc, extra, made.item, 2, nullptr));
    std::string take;
    CHECK(Find(doc, extra) && Find(doc, extra)->rides == made.item && !OnlySatInARecording(doc.shot(), *Find(doc, extra), &take));
  }
}

// --- guns ---

GunSample AGun(double seconds, int target, bool shoots) {
  GunSample gun;
  gun.seconds = seconds;
  gun.weapon = 0x1B06D571u;
  gun.aiming = target >= 0;
  gun.shooting = shoots;
  gun.target = target;
  return gun;
}

// Aimed at a car: the weapon is raised at the place, for the film aims at people only.
void ACarAimedAtIsAPlace() {
  Document doc(GameFilm());
  Recording recording = ADrive(0, 0, 8);
  recording.car.clear();
  recording.others = {ThatCar(0, 8)};
  for (int i = 0; i < 8 * 30; ++i) {
    recording.gun.push_back(AGun(i / 30.0, i >= 60 && i < 120 ? kThatCar : -1, i == 90));
    recording.gun.back().has_at = recording.gun.back().aiming;
    recording.gun.back().at[0] = 104;
  }
  const Recorded made = AddRecordedWalk(&doc, 0, kLucia, "Lucia", "", recording, MeasuredGaits());
  const Item* you = Find(doc, made.item);
  CHECK(made.Of(kThatCar) != 0 && you && you->gun.aims.size() == 1 && you->gun.aims[0].target == 0);
  CHECK(you && !you->gun.shots.empty() && you->gun.shots[0].target == 0);
}

// Both leads aimed at the one who died: the one whose shot it was killed them.
void WhoShotThemKilledThem() {
  for (const bool the_person : {true, false}) {
    Document doc(GameFilm());
    Recording recording = ADrive(0, 0, 8);
    recording.car.clear();
    OtherTrack jason = Someone(0, kJason, "Jason", true);
    OnFoot(&jason.samples, 0, 8, 110, 200, 0);
    OtherTrack victim = Someone(5, kStreet, "Passer-by", false);
    OnFoot(&victim.samples, 0, 8, 100, 190, 0);
    victim.died = 4;
    for (int i = 0; i < 6 * 30; ++i) {
      recording.gun.push_back(AGun(i / 30.0, i >= 60 ? 5 : -1, the_person && i == 120));
      jason.gun.push_back(AGun(i / 30.0, i >= 60 ? 5 : -1, !the_person && i == 120));
    }
    recording.others = {jason, victim};
    const Recorded made = AddRecordedWalk(&doc, 0, kLucia, "Lucia", "", recording, MeasuredGaits());
    const Item* dead = Named(doc, "Passer-by");
    CHECK(dead && dead->dies_at > 0 && dead->killed_by == (the_person ? made.item : made.Of(0)));
  }
}

// --- small things the recorder goes by ---

void TheTwoLeadsHaveNames() {
  CHECK(LeadName(ModelKey(kLucia)) == "Lucia" && LeadName(ModelKey(kJason)) == "Jason");
  CHECK(LeadName(ModelKey(kStreet)).empty() && LeadName(0).empty());
}

// One height of the feet for each person from the recording's start to its end, whoever plays them when.
// Parked by the game after a switch: not where they are.
void TheLeadNobodyPlaysIsPutAway() {
  CHECK(LeadIsPutAway(true, false, true, false, 0.0f));
  CHECK(LeadIsPutAway(true, false, false, false, 6200.0f));   // moved a tick before it is frozen
  CHECK(!LeadIsPutAway(true, true, true, false, 0.0f));       // frozen in sight
  CHECK(!LeadIsPutAway(true, false, false, false, 0.1f));     // the director hides whom it plays, and they walk
  CHECK(!LeadIsPutAway(true, false, true, true, 0.0f));       // in a vehicle they go with it
  CHECK(!LeadIsPutAway(false, false, true, false, 6200.0f));  // anybody else
}

// After an actor's take the one who was moved for it goes back, not whoever is played by then.
void WhoWasMovedForATakeGoesBack() {
  const uint64_t jason = ModelKey(kJason), lucia = ModelKey(kLucia);
  CHECK(WhoGoesBack(jason, jason, true) == GoesBack::Player);
  CHECK(WhoGoesBack(jason, jason, false) == GoesBack::Player);    // made anew after a death
  CHECK(WhoGoesBack(jason, lucia, true) == GoesBack::Moved);      // the person went over to the other
  CHECK(WhoGoesBack(jason, lucia, false) == GoesBack::Nobody);
  CHECK(WhoGoesBack(0, 0, true) == GoesBack::Moved);              // neither could be read
  CHECK(WhoGoesBack(0, 0, false) == GoesBack::Nobody);
}

void EachHasOneHeightOverTheirFeet() {
  FeetHeights heights(1.0f);
  int asked = 0;
  float shows = 0.96f;
  const auto measure = [&] { ++asked; return shows; };
  // On a seat they are not measured, and the standard holds.
  CHECK(heights.Of(1, 2, false, true, measure) == 1.0f && asked == 0);
  for (int i = 0; i < 10; ++i) CHECK(std::fabs(heights.Of(1, 2, true, true, measure) - 0.96f) < 1e-6f);
  // Another one is played now: they are somebody else, and do not begin with the first one's.
  CHECK(heights.Of(3, 4, false, true, measure) == 1.0f);
  shows = 1.05f;
  CHECK(std::fabs(heights.Of(3, 4, true, true, measure) - 1.05f) < 1e-6f);
  // The first goes on by themselves, with the height they had.
  CHECK(std::fabs(heights.Of(1, 2, true, false, measure) - 0.96f) < 1e-6f && asked == 11);
  // Followed before they were played: the height stays that too.
  CHECK(std::fabs(heights.Of(5, 6, true, false, measure) - 1.05f) < 1e-6f && asked == 12);
  shows = 0.9f;
  CHECK(std::fabs(heights.Of(5, 6, true, true, measure) - 1.05f) < 1e-6f && asked == 12);
  // It does not show in the first tick, on a step: asked again.
  shows = 0;
  CHECK(heights.Of(7, 8, true, false, measure) == 1.0f);
  shows = 0.98f;
  CHECK(std::fabs(heights.Of(7, 8, true, false, measure) - 0.98f) < 1e-6f && asked == 14);
  // On a bench it never does: the asking has an end.
  shows = 0;
  for (int i = 0; i < 100; ++i) CHECK(heights.Of(9, 9, true, false, measure) == 1.0f);
  CHECK(asked == 14 + FeetHeights::kMisses);
  // Nobody could look for a while: that settles nothing, and they are measured after it.
  shows = -1;
  for (int i = 0; i < 100; ++i) CHECK(heights.Of(10, 10, true, false, measure) == 1.0f);
  shows = 1.1f;
  CHECK(std::fabs(heights.Of(10, 10, true, false, measure) - 1.1f) < 1e-6f);
  heights.Clear();
  CHECK(heights.Of(1, 2, false, false, measure) == 1.0f);
}

// A lead the game made anew has two tracks of movement: the longer one is theirs.
void TheLongerMovementOfALeadIsTheirs() {
  const uint64_t jason = ModelKey(kJason), lucia = ModelKey(kLucia);
  std::vector<BodyTrack> tracks(4);
  tracks[0].model = lucia;
  tracks[0].seen = {{0, 60}};
  tracks[1].model = jason;
  tracks[1].seen = {{0, 10}, {12, 30}};
  tracks[2].model = jason;
  tracks[2].seen = {{40, 45}};
  CHECK(LongestTrackOf(tracks, jason) == 1 && LongestTrackOf(tracks, lucia) == 0 && LongestTrackOf(tracks, ModelKey(kStreet)) == -1);
}

// Whoever goes with the person keeps their place in the movement's capture while they sit; one of the street gives it up.
void WhoGoesWithThePersonIsFollowedOnTheirSeat() {
  CHECK(DistanceToFollow(false, false, 12) == 12 && DistanceToFollow(true, false, 12) < 0);
  CHECK(DistanceToFollow(true, true, 1.2f) == 0 && DistanceToFollow(false, true, 30) == 0);
  std::vector<float> distance;
  for (int i = 0; i < 14; ++i) distance.push_back(DistanceToFollow(false, false, 3));
  distance.push_back(DistanceToFollow(true, true, 40));
  const std::vector<int> places = PlacesOfTheNearest(distance, std::vector<int>(distance.size(), -1), 12);
  CHECK(places.back() >= 0);
}

// A vehicle's own axes: whoever sits in it stays where they are in them, however it stands and wherever it goes.
void ASeatIsInTheVehiclesOwnAxes() {
  const float car[3] = {10, 2, -30}, level[3] = {};
  const float left_of_it[3] = {9.5f, 2.4f, -30.2f};
  std::array<float, 3> at = WithinVehicle(car, level, left_of_it);
  CHECK(std::fabs(at[0] + 0.5f) < 1e-4f && std::fabs(at[1] - 0.2f) < 1e-4f && std::fabs(at[2] - 0.4f) < 1e-4f);
  // Turned a quarter to the left it points along -x: what was ahead of it by a metre is at -x now.
  const float left[3] = {0, 0, 1.5707963f}, ahead[3] = {9, 2, -30};
  at = WithinVehicle(car, left, ahead);
  CHECK(std::fabs(at[0]) < 1e-4f && std::fabs(at[1] - 1) < 1e-4f && std::fabs(at[2]) < 1e-4f);
  // Its nose up by a quarter: a metre over it is ahead of it. Leaning to its right by one: on its left.
  const float up[3] = {1.5707963f, 0, 0}, right[3] = {0, 1.5707963f, 0}, over[3] = {10, 3, -30};
  at = WithinVehicle(car, up, over);
  CHECK(std::fabs(at[1] - 1) < 1e-4f && std::fabs(at[2]) < 1e-4f);
  at = WithinVehicle(car, right, over);
  CHECK(std::fabs(at[0] + 1) < 1e-4f && std::fabs(at[2]) < 1e-4f);
}

// When somebody is off their seat, the game having them in the vehicle all the while.
void WhoLeavesTheSeatIsOffIt() {
  constexpr double kTick = 1 / 60.0;
  SeatWatch watch;
  double now = 100;
  const auto stay = [&](double seconds, int seat, std::array<float, 3> at, float heading) {
    int off = 0, ticks = 0;
    for (double until = now + seconds; now < until - 1e-9; now += kTick, ++ticks) off += watch.Off(now, seat, at, heading) ? 1 : 0;
    return static_cast<double>(off) / std::max(1, ticks);
  };
  const std::array<float, 3> sits = {-0.4f, 0.1f, 0.3f}, beside = {-1.4f, 0.0f, 0.4f};
  // Getting in on no seat yet, then sitting and swaying a little.
  CHECK(stay(1.5, -1, beside, 1) == 1);
  CHECK(stay(5, 0, sits, 0) == 0 && stay(5, 0, {-0.35f, 0.15f, 0.3f}, 0.1f) == 0);
  // Out: off it at the first tick away, and still so at the door, as the last step ends.
  CHECK(stay(0.5, 0, {-0.7f, 0.1f, 0.35f}, 0.1f) == 1 && stay(1.2, 0, beside, 2) == 1);
  // Only turned on the seat towards the door.
  SeatWatch turned;
  for (int i = 0; i < 60; ++i) turned.Off(i * kTick, 0, sits, 0);
  CHECK(turned.Off(1.1, 0, sits, 0.2f) == false && turned.Off(1.2, 0, sits, -0.4f) == true && turned.Off(1.3, 0, sits, 6.2831853f) == false);
  // Back on it: they sit. On no seat they never do.
  CHECK(stay(1, 0, sits, 0) == 0 && stay(1, -1, sits, 0) == 1);
  // Over to the next seat: there, once they are on it.
  CHECK(stay(0.2, 0, {0, 0.1f, 0.3f}, 0) == 1 && stay(3, 1, {0.4f, 0.1f, 0.3f}, 0) == 0);
  // Out by the door, and in again there after a while: that place was not where they sat all along.
  SeatWatch again;
  for (int i = 0; i < 60; ++i) again.Off(i * kTick, 0, sits, 0);
  for (int i = 60; i < 70; ++i) again.Off(i * kTick, 0, beside, 1);
  CHECK(again.Off(8, 0, beside, 1) && !again.Off(8.5, 0, sits, 0));
  // Taken for sitting while they stood at the door for a moment: put right as they sit on.
  SeatWatch wrong;
  for (int i = 0; i < 30; ++i) wrong.Off(i * kTick, 0, beside, 1);
  bool off = true;
  for (int i = 30; i < 60 * 5; ++i) off = wrong.Off(i * kTick, 0, sits, 0);
  CHECK(!off);
}

// The game has them in the vehicle until the move out is over; in the film they are on foot as they leave the seat, and their
// recorded body plays the move where it was. Fails when they are held on the seat for it and then jump.
void OutOfTheSeatIsOnFoot() {
  // In the seat up to 6, the move out up to 7.2, then on foot.
  const auto a_way = [](double first, bool off, double ends) {
    std::vector<OtherSample> way;
    for (int i = 0; i / 30.0 < ends - 1e-9; ++i) {
      const double t = i / 30.0;
      OtherSample one;
      const float out = static_cast<float>(std::clamp((t - 6) / 1.2, 0.0, 1.0));
      one.body = Body(first + t, 100 - 1.3f * out - static_cast<float>(std::max(0.0, t - 7.2)) * 1.5f, 200);
      one.seated = t < 7.2 - 1e-9;
      one.car = one.seated ? kOwnCar : -1;
      one.seat = one.seated ? 0 : -1;
      one.off = off && one.seated && t > 6 + 1e-9;
      way.push_back(one);
    }
    return way;
  };
  const auto film_of = [&](std::vector<OtherSample> way, std::vector<OtherSample> theirs, double ends) {
    OutAtTheSeat(&way);
    OutAtTheSeat(&theirs);
    Recording recording;
    recording.seconds = ends;
    recording.car_key = kOwnCar;
    recording.movement = kFile;
    recording.movement_track = 0;
    recording.movement_from = 50;
    for (int i = 0; i / 30.0 < ends - 1e-9; ++i) recording.car.push_back(Body(50 + i / 30.0, 100, 200));
    for (const OtherSample& sample : way) {
      if (sample.seated) recording.seats.push_back({sample.body.seconds, -1, sample.seat});
      else recording.body.push_back(sample.body);
    }
    OtherTrack jason = Someone(0, kJason, "Jason", true);
    jason.movement = 1;
    jason.samples = std::move(theirs);
    for (OtherSample& sample : jason.samples) {
      if (sample.seated) sample.seat = 1;
    }
    recording.others = {jason};
    return recording;
  };
  for (const double ends : {10.0, 6.8}) {   // and a recording that is over in the middle of it
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    const Recorded made = Drive(&doc, film_of(a_way(50, true, ends), a_way(0, true, ends), ends));
    const Item* they[] = {Find(doc, made.driver), Named(doc, "Jason")};
    for (const Item* one : they) {
      CHECK(one && one->rides == made.item && std::abs(one->rides_until - 6 * fps) <= 2 && one->later_rides.empty() && one->walks.size() == 1);
      if (!one || one->walks.empty()) continue;
      const Walk& walk = one->walks[0];
      CHECK(walk.start == one->rides_until && std::fabs(walk.take.front().place[0] - 100) < 0.06f);
      CHECK(walk.body.has() && std::fabs(walk.body.from - 6.03f) < 0.05f);
      CHECK(std::fabs(TakeAt(walk.take, walk.take.front().place, walk.take.front().heading, 0.6).position[0] - 99.35f) < 0.06f);
    }
  }
  // One whose way does not say (a recording's of before): out when the game has them out.
  {
    Document doc(GameFilm());
    const Recorded made = Drive(&doc, film_of(a_way(50, false, 10), a_way(0, false, 10), 10));
    const Item* you = Find(doc, made.driver);
    CHECK(you && std::abs(you->rides_until - static_cast<int>(7.2 * doc.film().fps)) <= 1);
  }
  // Off the seat for a moment and back on it: no getting out.
  std::vector<OtherSample> way = a_way(0, false, 5);
  for (size_t i = 60; i < 90; ++i) way[i].off = true;
  OutAtTheSeat(&way);
  CHECK(std::all_of(way.begin(), way.end(), [](const OtherSample& sample) { return sample.seated; }));
  // Getting in stays on foot while off the seat (door open / climb-in) and sits once actually seated.
  // At a vehicle and never on a seat of it, they are on foot; on one seat of it that was never known as sat on, they stay seated.
  way = a_way(0, false, 5);
  for (size_t i = 0; i < 30; ++i) way[i].off = true, way[i].seat = -1;
  OutAtTheSeat(&way);
  CHECK(!way.front().seated && !way[29].seated && way[30].seated && way.back().seated);
  for (OtherSample& sample : way) sample.off = true, sample.seat = -1;
  OutAtTheSeat(&way);
  CHECK(!way.front().seated && !way.back().seated && way.back().car == -1);
  way = a_way(0, false, 5);
  for (OtherSample& sample : way) sample.off = true;
  OutAtTheSeat(&way);
  CHECK(way.front().seated && way.back().seated);
  // Whose body was not recorded meanwhile stays in the vehicle until the game has them out.
  way = a_way(50, true, 10);
  CHECK(OutAtTheSeat(&way, [](double from, double until) { return !(std::fabs(from - 56.03) < 0.02 && std::fabs(until - 57.17) < 0.02); }).empty());
  CHECK(way[200].seated && !way[220].seated);
  const std::vector<size_t> out = OutAtTheSeat(&way, [](double, double) { return true; });
  CHECK(out.size() == 35 && out.front() == 181 && out.back() == 215 && !way[200].seated && way[180].seated);
  // Straight into the next vehicle: out of the first on foot, climbing into the second on foot, seated once in.
  way = a_way(0, true, 7.2);
  for (OtherSample sample : a_way(7.2, false, 3)) {
    sample.car = kThatCar;
    sample.off = sample.body.seconds < 8;
    if (sample.off) sample.seat = -1;
    way.push_back(sample);
  }
  OutAtTheSeat(&way);
  for (const OtherSample& sample : way) CHECK(sample.seated == (sample.body.seconds < 6.01 || sample.body.seconds >= 8.0 - 1e-9));
}

// Whoever the recorder came round to a moment into the recording walks where they walked, at that moment, from the film's first
// picture on, and moves as they did then. Fails if they are ahead by as much as they were
// seen late.
void WhoWasSeenALittleLateWalksInTime() {
  for (const double from : {0.1, 0.2}) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = ADrive(0, 6, 6);
    recording.movement = kFile;
    recording.others = {Someone(1, kStreet, "Walker", false), Someone(2, kStreet, "Gets out", true), Someone(3, kStreet, "Gets in", true), Someone(4, kStreet, "Put elsewhere", true)};
    OtherTrack& walker = recording.others[0];
    OnFoot(&walker.samples, from, 6, 100, 206, 3);
    walker.samples[60].body.jumping = true;
    walker.movement = 4;
    walker.movement_from = 0.5;
    // In the person's vehicle until then, and on foot after it; and the other way round, both within the first quarter of a second.
    InSeat(&recording.others[1].samples, 0, from, kOwnCar, 1);
    OnFoot(&recording.others[1].samples, from, 6, 110, 206);
    OnFoot(&recording.others[2].samples, 0, from, 98, 200);
    InSeat(&recording.others[2].samples, from, 6, kOwnCar, 2);
    // The game puts them elsewhere then, and once more at three seconds.
    OnFoot(&recording.others[3].samples, 0, from, 100, 215);
    OnFoot(&recording.others[3].samples, from, 3, 160, 215);
    OnFoot(&recording.others[3].samples, 3, 6, 220, 215);
    const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
    Document again = OpenedAgain(doc);
    for (const Document* film : {&doc, &again}) {
      const Item* one = Find(*film, made.Of(1));
      CHECK(one && one->walks.size() == 1 && one->walks[0].start == 0);
      if (!one || one->walks.empty()) continue;
      for (const double second : {0.0, 0.1, 0.2, 1.0, 3.35, 5.5}) {
        CHECK(std::fabs(StandOf(*one, second * fps, fps, MeasuredGaits()).position[0] - (100 + 3 * (second - from))) < 0.03);
        CHECK(InScene(film->shot(), *one, second * fps, fps, MeasuredGaits()));
      }
      CHECK(one->walks[0].jumps.size() == 1 && std::fabs(one->walks[0].jumps[0] - (from + 2)) < 1e-3);
      const BodyUse& body = one->walks[0].body;
      CHECK(body.has() && std::fabs(body.from - 0.5f) < 1e-4f);
      const Item* out = Find(*film, made.Of(2));
      CHECK(out && !out->walks.empty());
      if (!out || out->walks.empty()) continue;
      for (const double second : {0.5, 1.0, 5.5}) {
        CHECK(std::fabs(StandOf(*out, second * fps, fps, MeasuredGaits()).position[0] - (110 + 1.5 * (second - from))) < 0.03);
      }
      const Item* put = Find(*film, made.Of(4));
      CHECK(put != nullptr);
      for (const double second : {0.0, 0.3, 1.0, 2.9, 3.1, 5.5}) {
        const double x = second < from ? 100 + 1.5 * second : second < 3 ? 160 + 1.5 * (second - from) : 220 + 1.5 * (second - 3);
        if (put) CHECK(std::fabs(StandOf(*put, second * fps, fps, MeasuredGaits()).position[0] - x) < 0.03 && InScene(film->shot(), *put, second * fps, fps, MeasuredGaits()));
      }
      const Item* in = Find(*film, made.Of(3));
      const std::vector<Ride> rides = in ? RidesOf(*in) : std::vector<Ride>();
      CHECK(rides.size() == 1 && rides[0].vehicle == made.item && rides[0].from <= std::lround(from * fps) && rides[0].until < 0);
      CHECK(in && InScene(film->shot(), *in, 0, fps, MeasuredGaits()));
    }
  }
}

}  // namespace

int main() {
  WhoWasSeenALittleLateWalksInTime();
  ASeatIsInTheVehiclesOwnAxes();
  WhoLeavesTheSeatIsOffIt();
  OutOfTheSeatIsOnFoot();
  WhoSitsBesideThePersonComesToo();
  ACompanionIsThereFromStartToEnd();
  ACompanionSeenLateClimbsWhenTheyDid();
  WhoOnlyStandsBetweenRidesIsThere();
  ATickOnFootIsNoGettingOut();
  ThePersonSitsWhereTheySat();
  ACarIsTakenFromItsDriver();
  ChangedSeatsStayWhenTheFilmIsOpenedAgain();
  EverybodyInAPassingCarComesWithIt();
  TheStreetIsNotWhoGoesWithThePerson();
  TheWheelHasOneDriver();
  WhoGoesWithThePersonIsAlwaysKept();
  InAVehicleTheFilmHasNotTheyWait();
  OneWhoDiesOnASeatStaysOnIt();
  AParkedCarStoodThereBefore();
  AParkedHelicoptersRotorsStand();
  WhoWasFoughtIsThereFromTheStart();
  APasserByKeepsEachPiece();
  WhoIsMovedTwiceWithinASecondIsThere();
  WhoIsThrownIsNotPutElsewhere();
  WhoFoughtIsAlwaysKept();
  WhoIsShotDeadAtOnceIsThere();
  EachPieceIsWhereItWasRecorded();
  EachPieceMovesWhereItWasRecorded();
  WhoIsCalledDeadLaterFallsWhenTheyFell();
  WhoWasDeadBeforeDoesNotDieAgain();
  WhoLayThereIsNotShotDead();
  WhoDiedFellBefore();
  WhoFightsOnAfterAFallDidNotDieOfIt();
  AnAimFiresNoShot();
  FightersLeaveTheDriversTheirSeats();
  WhoNeverGetsUpIsDown();
  ASwitchMakesTwoPeople();
  TheGameSetsALeadDown();
  ASwitchInTheCarChangesNoSeat();
  WhoWasFarAwayMeanwhileIsPutThere();
  WhomTheOtherOneAimedAtIsTheActor();
  TwoCarsOfOneRecordingDriveBumperToBumper();
  TheSameCarRecordedAgainSeatsWhoIsInItNow();
  WhoGoesAlongIsInTheLookTheyWere();
  TheyChangedSeatsForTheSecondRecording();
  AnotherActorsRecordingBringsItsOwnCompany();
  WhoPlayedThePersonIsKnownFromTheFilm();
  ACarThatCameByIsNotTheRecording();
  OutOfTheCarAtOnce();
  TheFilmsOwnVehicleStaysTheSame();
  AVehicleNotSeenForAWhileStands();
  WhoWaitsForASeatIsInTheScene();
  WhoNeverComesBackWaitsToTheEnd();
  ASeatChangedAtTheStartIsTheSeatTheyHave();
  GettingInIsOnTheSeatTheyGetTo();
  WhoOnlyTriedADoorIsOnFoot();
  WhoPlaysThePersonNowDoesNotDieOfTheLastRecording();
  WhoOnlySatWithoutMovementIsKnown();
  ACarAimedAtIsAPlace();
  WhoShotThemKilledThem();
  TheTwoLeadsHaveNames();
  TheLeadNobodyPlaysIsPutAway();
  EachHasOneHeightOverTheirFeet();
  TheLongerMovementOfALeadIsTheirs();
  WhoWasMovedForATakeGoesBack();
  WhoGoesWithThePersonIsFollowedOnTheirSeat();
  return test::Finish("recorded_people_tests");
}
