// A car with somebody at the wheel in the recording has them there in the film for as long, whatever the game does with their
// ped meanwhile: takes it away where nobody looks, makes it again, or puts it on the seat from somewhere else.

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/ride.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr char kStreet[] = "a_f_y_aa_hiphop_casual_mixed_mid_00";
constexpr char kOther[] = "s_m_x_aa_taxidriver_00";
constexpr char kLucia[] = "player_story000_00";
constexpr char kSedan[] = "Vehicles/Sedans/allander/Allander";
constexpr int kThatCar = 91;
constexpr double kTick = 1 / 30.0;

int TickOf(double seconds) { return static_cast<int>(std::lround(seconds * 30)); }

BodySample Body(double seconds, float x, float z) {
  BodySample sample;
  sample.seconds = seconds;
  sample.place = {x, 2, z};
  return sample;
}

// The car stands until the second `moves` and does 10 m/s from then on, until it `stops`.
float CarZ(double seconds, double moves, double stops = 1000) {
  return 200 - static_cast<float>(std::max(0.0, std::min(seconds, stops) - moves)) * 10;
}

OtherTrack Car(double from, double until, double moves) {
  OtherTrack track;
  track.vehicle = true;
  track.key = kThatCar;
  track.kit = kSedan;
  track.name = "Allander";
  for (int i = TickOf(from); i < TickOf(until); ++i) {
    OtherSample one;
    one.body = Body(i / 30.0, 104, CarZ(i / 30.0, moves));
    track.samples.push_back(one);
  }
  return track;
}

OtherTrack Someone(int key, const std::string& kit, const std::string& name) {
  OtherTrack track;
  track.key = key;
  track.kit = kit;
  track.name = name;
  return track;
}
void InSeat(OtherTrack* who, double from, double until, double moves, int seat = 0) {
  for (int i = TickOf(from); i < TickOf(until); ++i) {
    OtherSample one;
    one.body = Body(i / 30.0, 104.4f, CarZ(i / 30.0, moves));
    one.seated = true;
    one.car = kThatCar;
    one.seat = seat;
    who->samples.push_back(one);
  }
}
void OnFoot(OtherTrack* who, double from, double until, float x, float z, float speed = 0) {
  for (int i = TickOf(from); i < TickOf(until); ++i) {
    OtherSample one;
    one.body = Body(i / 30.0, x + static_cast<float>(i - TickOf(from)) / 30.0f * speed, z);
    who->samples.push_back(one);
  }
}

// The person stands in the street all along.
Recording Street(double seconds) {
  Recording recording;
  recording.seconds = seconds;
  for (int i = 0; i <= TickOf(seconds); ++i) recording.body.push_back(Body(i / 30.0, 100, 190));
  return recording;
}
Recorded Put(Document* doc, const Recording& recording) {
  return AddRecordedWalk(doc, 0, kLucia, "You", "Lucia", recording, MeasuredGaits());
}

// The person is at the wheel of that car from `in` to `out`, and the car is seen all along.
Recording Drives(double seconds, double in, double out, double moves) {
  Recording recording;
  recording.seconds = seconds;
  recording.car_key = kThatCar;
  recording.seats_known = true;
  for (int i = 0; i < TickOf(seconds); ++i) {
    const double t = i / 30.0;
    recording.car.push_back(Body(t, 104, CarZ(t, moves)));
    if (t >= in - 1e-9 && t < out - 1e-9) recording.seats.push_back({t, -1, 0});
    else recording.body.push_back(Body(t, 107, CarZ(t < in ? in : out, moves)));
  }
  return recording;
}
Recorded PutDrive(Document* doc, const Recording& recording) {
  RecordedDriver driver;
  driver.kit = kLucia;
  driver.name = "You";
  return AddRecordedDrive(doc, 0, kSedan, "Allander", "", recording, MeasuredGaits(), &driver, {});
}

const Item* Named(const Document& doc, const std::string& name) {
  for (const Item& item : doc.shot().items) {
    if (item.name == name) return &item;
  }
  return nullptr;
}
std::vector<Ride> RidesOfOne(const Document& doc, const std::string& name) {
  const Item* item = Named(doc, name);
  return item ? RidesOf(*item) : std::vector<Ride>();
}
bool Rides(const Document& doc, const std::string& name, int from, int until) {
  const std::vector<Ride> rides = RidesOfOne(doc, name);
  return rides.size() == 1 && rides[0].from == from && rides[0].until == until;
}
// How many frames between two seconds the car has nobody at its wheel, or somebody who is not in the scene.
int WithNobody(const Document& doc, double from, double until) {
  const Item* car = Named(doc, "Allander");
  const int fps = doc.film().fps;
  int frames = 0;
  for (int frame = static_cast<int>(from * fps) + 2; car && frame < static_cast<int>(until * fps) - 2; ++frame) {
    frames += std::none_of(doc.shot().items.begin(), doc.shot().items.end(), [&](const Item& item) {
      Riding riding;
      return item.kind == ItemKind::Actor && RidesAt(doc.shot(), item, frame, &riding) && riding.vehicle == car->id && riding.seat == 0 &&
             InScene(doc.shot(), item, frame, fps, MeasuredGaits());
    });
  }
  return car ? frames : 1000000;
}
int Nowhere(const Document& doc) { return static_cast<int>(std::count_if(doc.shot().items.begin(), doc.shot().items.end(), IsNowhere)); }
int Passing(const Document& doc) {
  return static_cast<int>(std::count_if(doc.shot().items.begin(), doc.shot().items.end(),
                                        [](const Item& item) { return item.kind == ItemKind::Actor && item.passing; }));
}

// Out of the car for up to three ticks and then never seen again: the game took them away, out of the person's sight.
void TheGameTakesADriverAway() {
  for (const int ticks : {1, 2, 3}) {
    Document doc(GameFilm());
    Recording recording = Street(20);
    OtherTrack driver = Someone(1, kStreet, "Driver"), beside = Someone(2, kStreet, "Passenger");
    for (OtherTrack* one : {&driver, &beside}) {
      InSeat(one, 0, 5, 1, one == &driver ? 0 : 1);
      OnFoot(one, 5, 5 + ticks * kTick, 104.4f, CarZ(5, 1));
    }
    recording.others = {Car(0, 20, 1), driver, beside};
    Put(&doc, recording);
    CHECK(WithNobody(doc, 0, 20) == 0 && Rides(doc, "Driver", 0, -1) && Rides(doc, "Passenger", 0, -1));
  }
}

// ... and only for a while: seen in the same car again they were in it all along, on foot anywhere else they were not.
void WhoIsSeenInItAgainStayedInIt() {
  for (const bool again : {true, false}) {
    Document doc(GameFilm());
    Recording recording = Street(20);
    OtherTrack driver = Someone(1, kStreet, "Driver");
    InSeat(&driver, 0, 5, 1);
    OnFoot(&driver, 5, 5 + kTick, 104.4f, CarZ(5, 1));
    if (again) InSeat(&driver, 9, 20, 1);
    else OnFoot(&driver, 9, 20, 90, 150, 1);
    recording.others = {Car(0, 20, 1), driver};
    Put(&doc, recording);
    CHECK(Rides(doc, "Driver", 0, again ? -1 : 5 * doc.film().fps));
    if (again) CHECK(WithNobody(doc, 0, 20) == 0);
  }
}

// Who gets out is out, and their car is left alone.
void WhoGetsOutIsOut() {
  Document doc(GameFilm());
  Recording recording = Street(20);
  OtherTrack driver = Someone(1, kStreet, "Driver");
  InSeat(&driver, 0, 5, 1);
  OnFoot(&driver, 5, 5.2, 106, CarZ(5, 1), 1);
  recording.others = {Car(0, 20, 1), driver};
  Put(&doc, recording);
  CHECK(Rides(doc, "Driver", 0, 5 * doc.film().fps));
}

// Thrown out of it in the tick they fell and dead later: not back on the seat.
void WhoDiesOnTheWayOutIsNotPutBack() {
  for (const double seen : {4.0, 2 * kTick}) {
    Document doc(GameFilm());
    Recording recording = Street(20);
    OtherTrack driver = Someone(1, kStreet, "Driver");
    InSeat(&driver, 0, 5, 1);
    OnFoot(&driver, 5, 5 + seen, 106, CarZ(5, 1));
    for (OtherSample& sample : driver.samples) sample.down = sample.body.seconds >= 5 - 1e-9;
    driver.died = 5 + seen / 2;
    recording.others = {Car(0, 20, 1), driver};
    Put(&doc, recording);
    CHECK(Rides(doc, "Driver", 0, 5 * doc.film().fps));
  }
}

// Everything of it moved as if the car went on at 10 m/s from the second `from` to `until`, before it goes where it does.
void RollsOn(Recording* recording, double from, double until) {
  const auto on = [&](BodySample* sample) {
    sample->place[2] -= static_cast<float>(std::clamp(sample->seconds, from, until) - from) * 10;
  };
  for (BodySample& sample : recording->car) on(&sample);
  for (BodySample& sample : recording->body) sample.place[2] -= static_cast<float>(until - from) * 10;
  for (OtherTrack& track : recording->others) {
    for (OtherSample& sample : track.samples) on(&sample.body);
  }
}

// Taken out of a car the person has later: neither has their seat then, nor sits beside the person. They are in it for as long
// as it drives on, and one that stood from then on is as empty as it was, also while the person walks up to it.
void NobodyIsBesideThePersonWhoTakesIt() {
  struct Case {
    double rolls = 0, moves = 0;   // on until that second; and from that one on
    int until = 0;                 // the second
  };
  for (const Case& car : {Case{5, 12, 5}, Case{8, 12, 8}, Case{5, 1, 10}}) {
    for (const int seat : {0, 1}) {
      Document doc(GameFilm());
      const int fps = doc.film().fps;
      Recording recording = Drives(30, 10, 30, car.moves);
      for (RecordedSeat& one : recording.seats) one.seat = seat;
      OtherTrack driver = Someone(1, kStreet, "Driver"), beside = Someone(2, kStreet, "Passenger");
      for (OtherTrack* one : {&driver, &beside}) {
        InSeat(one, 0, 5, car.moves, one == &driver ? 0 : 1);
        OnFoot(one, 5, 5 + kTick, 104.4f, CarZ(5, car.moves));
      }
      recording.others = {driver, beside};
      RollsOn(&recording, 5, car.rolls);
      PutDrive(&doc, recording);
      CHECK(Rides(doc, "Driver", 0, car.until * fps) && Rides(doc, "Passenger", 0, car.until * fps) && Rides(doc, "You", 10 * fps, -1));
    }
  }
}

// Taken out of a car the person is in already, at the wheel for all of it or on another seat a moment before: they are gone, as
// the person saw. So it is beside one who goes with the person. Two of those taken out one tick after the other, out of
// sight, drive on.
void WhoIsTakenFromBesideThePersonIsGone() {
  for (const bool with : {true, false}) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = Drives(30, 0, 30, 1);
    OtherTrack beside = Someone(1, kStreet, "Passenger");
    beside.with = with;
    InSeat(&beside, 0, 8, 1, 1);
    OnFoot(&beside, 8, 8 + kTick, 104.4f, CarZ(8, 1));
    recording.others = {beside};
    PutDrive(&doc, recording);
    CHECK(Rides(doc, "Passenger", 0, 8 * fps) && Rides(doc, "You", 0, -1));
  }
  {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = Drives(30, 7.9, 30, 1);
    for (RecordedSeat& one : recording.seats) one.seat = 1;
    OtherTrack driver = Someone(1, kStreet, "Driver");
    InSeat(&driver, 0, 8, 1);
    OnFoot(&driver, 8, 8 + kTick, 104.4f, CarZ(8, 1));
    recording.others = {driver};
    PutDrive(&doc, recording);
    CHECK(Rides(doc, "Driver", 0, 8 * fps) && Rides(doc, "You", static_cast<int>(std::lround(7.9 * fps)), -1));
  }
  for (const bool both : {false, true}) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = Street(20);
    OtherTrack driver = Someone(1, kLucia, "Companion"), beside = Someone(2, kStreet, "Passenger");
    driver.with = true;
    beside.with = both;
    InSeat(&driver, 0, both ? 8 + kTick : 20, 1);
    if (both) OnFoot(&driver, 8 + kTick, 8 + 2 * kTick, 104.4f, CarZ(8, 1));
    InSeat(&beside, 0, 8, 1, 1);
    OnFoot(&beside, 8, 8 + kTick, 104.4f, CarZ(8, 1));
    recording.others = {Car(0, 20, 1), driver, beside};
    Put(&doc, recording);
    CHECK(Rides(doc, "Passenger", 0, both ? -1 : 8 * fps) && Rides(doc, "Companion", 0, -1) && WithNobody(doc, 0, 20) == 0);
  }
}

// The one made again while the person is in it was there from when the recorder looked, some ticks late; seconds later the seat
// was empty until then.
void TheDriverOfThePersonsCarIsMadeAgain() {
  for (const double again : {8.2, 14.0}) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = Drives(30, 0, 30, 1);
    for (RecordedSeat& one : recording.seats) one.seat = 2;
    OtherTrack one = Someone(1, kStreet, "Driver"), two = Someone(2, kStreet, "Driver 2");
    one.with = two.with = true;
    InSeat(&one, 0, 8, 1);
    OnFoot(&one, 8, 8 + kTick, 104.4f, CarZ(8, 1));
    InSeat(&two, again, 30, 1);
    recording.others = {one, two};
    PutDrive(&doc, recording);
    const int at = static_cast<int>(std::lround(again * fps));
    CHECK(Rides(doc, "Driver", 0, again < 9 ? at : 8 * fps) && Rides(doc, "Driver 2", at, -1));
  }
}

// Taken out of a car of the street that stands from then on: it is empty, as it was. One who walks up to it and drives off has it
// to themselves, whoever sat beside the driver. One last seen as it rolled out of sight had its driver.
void ACarThatStoodEmptyIsEmpty() {
  for (const bool next : {false, true}) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = Street(20);
    const double moves = next ? 12 : 30;
    OtherTrack driver = Someone(1, kStreet, "Driver"), beside = Someone(2, kStreet, "Passenger"), two = Someone(3, kOther, "Next");
    for (OtherTrack* one : {&driver, &beside}) {
      InSeat(one, 0, 5, moves, one == &driver ? 0 : 1);
      OnFoot(one, 5, 5 + kTick, 104.4f, CarZ(5, moves));
    }
    OnFoot(&two, 0, 10, 98, 200, 0.6f);
    InSeat(&two, 10, 20, moves);
    recording.others = {Car(0, 20, moves), driver, beside};
    if (next) recording.others.push_back(two);
    Put(&doc, recording);
    CHECK(Rides(doc, "Driver", 0, 5 * fps) && Rides(doc, "Passenger", 0, 5 * fps) && (!next || Rides(doc, "Next", 10 * fps, -1)));
  }
  Document doc(GameFilm());
  Recording recording = Street(20);
  OtherTrack driver = Someone(1, kStreet, "Driver");
  InSeat(&driver, 0, 5, 1);
  OnFoot(&driver, 5, 5 + kTick, 104.4f, CarZ(5, 1));
  recording.others = {Car(0, 5 + 2 * kTick, 1), driver};
  Put(&doc, recording);
  CHECK(Rides(doc, "Driver", 0, -1));
}

// The frame up to which a vehicle drove on: braking slowly to its stand, in several drives, and not for a car that rocks.
void ItDroveOnUntilItStood() {
  const auto car = [](const std::vector<std::pair<double, double>>& way) {   // seconds, metres
    Item item;
    item.kind = ItemKind::Vehicle;
    std::vector<BodySample> samples;
    for (size_t i = 0; i + 1 < way.size(); ++i) {
      for (double t = way[i].first; t < way[i + 1].first - 1e-6; t += 1 / 30.0) {
        const double f = (t - way[i].first) / (way[i + 1].first - way[i].first);
        samples.push_back(Body(t, 104, static_cast<float>(way[i].second + (way[i + 1].second - way[i].second) * f)));
      }
    }
    Drive drive;
    drive.take = KeysOfBody(samples);
    item.drives.push_back(drive);
    return item;
  };
  const Item stands = car({{0, 0}, {5, 50}, {8, 50}, {8.1, 50.3}, {8.2, 50}, {20, 50}});
  CHECK(DroveUntil(stands, 300, 900, 60) == 300 && DroveUntil(stands, 300, -1, 60) == 300 && DroveUntil(stands, 400, 900, 60) == 400);
  CHECK(DroveUntil(stands, 240, 900, 60) == 300 && DroveUntil(stands, 240, 270, 60) == 270 && DroveUntil(stands, 240, -1, 60) == -1);
  const Item slowly = car({{0, 0}, {5, 50}, {6, 50.6}, {20, 50.6}});   // the last of it at a walk
  CHECK(DroveUntil(slowly, 240, 900, 60) >= 340 && DroveUntil(slowly, 240, 900, 60) <= 360);
  const Item lost = car({{0, 0}, {5, 50}});   // out of sight as it goes
  CHECK(DroveUntil(lost, 298, -1, 60) == -1 && DroveUntil(lost, 298, 900, 60) == 298 && DroveUntil(lost, 600, -1, 60) == 600);
  Item twice = car({{0, 0}, {3, 30}, {4, 30}});
  Drive later = twice.drives.front();
  later.start = 600;
  twice.drives.push_back(later);
  CHECK(DroveUntil(twice, 120, 480, 60) == 180 && DroveUntil(twice, 120, 1200, 60) == 780 && DroveUntil(twice, 200, 480, 60) == 200);
  CHECK(DroveUntil(twice, 200, -1, 60) == -1 && DroveUntil(Item(), 200, -1, 60) == 200);
}

// Another ped of the same model on the same seat, some ticks or seconds later, whichever of the two the film takes first: one
// after the other, and neither is nowhere. So it is in a car that waits at the lights meanwhile.
void TheGameMakesADriverAgain() {
  for (const bool out : {true, false}) {
    for (const bool turned : {true, false}) {
      for (const auto& [again, moves] : {std::pair<double, double>{5.1, 1}, {9.0, 1}, {5.1, 12}, {9.0, 12}}) {
        Document doc(GameFilm());
        Recording recording = Street(20);
        OtherTrack one = Someone(1, kStreet, "Driver"), two = Someone(2, kStreet, "Driver 2");
        InSeat(&one, 0, 5, moves);
        if (out) OnFoot(&one, 5, 5 + kTick, 104.4f, CarZ(5, moves));
        InSeat(&two, again, out ? 20 - kTick : 20, moves);
        if (out) OnFoot(&two, 20 - kTick, 20, 104.4f, CarZ(20, moves));
        recording.others = {Car(0, 20, moves), one, two};
        if (turned) std::swap(recording.others[1], recording.others[2]);
        Put(&doc, recording);
        const int at = static_cast<int>(std::lround(again * doc.film().fps));
        CHECK(WithNobody(doc, 0, 20) == 0 && Nowhere(doc) == 0 && Passing(doc) == 2);
        CHECK(Rides(doc, "Driver", 0, at) && Rides(doc, "Driver 2", at, -1));
        // Out of the seat they are gone, not beside its door for a frame.
        const Item* first = Named(doc, "Driver");
        CHECK(first && InScene(doc.shot(), *first, at - 1, doc.film().fps, MeasuredGaits()) &&
              !InScene(doc.shot(), *first, at, doc.film().fps, MeasuredGaits()));
      }
    }
  }
}

// Somebody else at the wheel later is somebody else, from when they were seen there.
void AnotherDriverComesLater() {
  for (const bool turned : {true, false}) {
    Document doc(GameFilm());
    Recording recording = Street(20);
    OtherTrack one = Someone(1, kStreet, "Driver"), two = Someone(2, kOther, "Driver 2");
    InSeat(&one, 0, 5, 1);
    InSeat(&two, 8, 20, 1);
    recording.others = {Car(0, 20, 1), one, two};
    if (turned) std::swap(recording.others[1], recording.others[2]);
    Put(&doc, recording);
    CHECK(WithNobody(doc, 0, 20) == 0 && Rides(doc, "Driver", 0, 8 * doc.film().fps) && Rides(doc, "Driver 2", 8 * doc.film().fps, -1));
  }
}

// Made again in the recording's first moments: the first of them has nothing left to do and does not come into the film.
void WhoHasNoSeatLeftIsNotInTheFilm() {
  Document doc(GameFilm());
  Recording recording = Street(20);
  OtherTrack one = Someone(1, kStreet, "Driver"), two = Someone(2, kStreet, "Driver 2");
  InSeat(&one, 0, 6 * kTick, 1);
  OnFoot(&one, 6 * kTick, 7 * kTick, 104.4f, CarZ(0, 1));
  InSeat(&two, 7 * kTick, 20, 1);
  recording.others = {Car(0, 20, 1), one, two};
  const Recorded made = Put(&doc, recording);
  CHECK(WithNobody(doc, 0, 20) == 0 && Nowhere(doc) == 0 && Passing(doc) == 1 && !Named(doc, "Driver") && Rides(doc, "Driver 2", 0, -1));
  CHECK(made.others.size() == 2 && made.Of(1) == 0 && made.Of(2) != 0 && made.kept.people == 1 && made.kept.twice_people == 1);
}

// Read on the seat for a moment while its driver has it, before and after: the driver keeps it to the end.
void AMomentOnADriversSeatTakesNobodyOffIt() {
  for (const bool turned : {true, false}) {
    Document doc(GameFilm());
    Recording recording = Street(20);
    OtherTrack one = Someone(1, kStreet, "Driver"), two = Someone(2, kOther, "Passer-by");
    InSeat(&one, 0, 20, 1);
    OnFoot(&two, 4, 8, 106, CarZ(8, 1));
    InSeat(&two, 8, 8 + 3 * kTick, 1);
    OnFoot(&two, 8 + 3 * kTick, 14, 106, CarZ(8, 1));
    recording.others = {Car(0, 20, 1), one, two};
    if (turned) std::swap(recording.others[1], recording.others[2]);
    Put(&doc, recording);
    CHECK(WithNobody(doc, 0, 20) == 0 && Rides(doc, "Driver", 0, -1) && RidesOfOne(doc, "Passer-by").empty());
  }
}

// Walked up to a parked car, drove off, and made again on the way: nobody sits in it before.
void NobodySitsInItBeforeTheyGetIn() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = Street(30);
  OtherTrack car = Car(10, 30, 12), one = Someone(1, kStreet, "Passer-by"), two = Someone(2, kStreet, "Driver");
  car.stood = true;
  OnFoot(&one, 0, 10, 98, 200, 0.6f);
  InSeat(&one, 10, 18, 12);
  InSeat(&two, 18.1, 30, 12);
  recording.others = {car, one, two};
  Put(&doc, recording);
  const int again = static_cast<int>(std::lround(18.1 * fps));
  CHECK(Rides(doc, "Passer-by", 10 * fps, again) && Rides(doc, "Driver", again, -1) && Nowhere(doc) == 0 && WithNobody(doc, 10, 30) == 0);
}

// Somebody first seen on the seat after the person had it was not on it before the person.
void WhoHasItAfterThePerson() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = Drives(30, 5, 10, 15);
  OtherTrack next = Someone(1, kStreet, "Next");
  InSeat(&next, 15, 30, 15);
  recording.others = {next};
  PutDrive(&doc, recording);
  CHECK(Rides(doc, "Next", 15 * fps, -1) && Rides(doc, "You", 5 * fps, 10 * fps) && WithNobody(doc, 15, 30) == 0);
}

// On foot for longer than they drove, out of sight for a while or put elsewhere by the game, then at the wheel: the car has its
// driver, who sat in it no sooner, and nobody loses the walk.
void WhoIsPutOnTheSeatDrives() {
  Document doc(GameFilm());
  Recording recording = Street(34);
  OtherTrack car = Car(24.8, 34, 25), one = Someone(1, kStreet, "Passer-by");
  car.stood = true;
  OnFoot(&one, 0, 15.4, 120, 230);
  OnFoot(&one, 15.4, 24.8, 160, 260);
  InSeat(&one, 24.8, 34, 25);
  recording.others = {car, one};
  Put(&doc, recording);
  const Item* they = Named(doc, "Passer-by");
  CHECK(WithNobody(doc, 25, 34) == 0 && they && they->walks.size() == 2 && they->walks[0].start == 0);

  for (const double gap : {0.8, 4.0}) {
    Document after(GameFilm());
    Recording longer = Street(102);
    OtherTrack parked = Car(79 + gap, 102, 92), walker = Someone(1, kStreet, "Passer-by");
    parked.stood = true;
    OnFoot(&walker, 0, 79, 100, 190, 0.05f);
    InSeat(&walker, 79 + gap, 102, 92);
    longer.others = {parked, walker};
    Put(&after, longer);
    const Item* he = Named(after, "Passer-by");
    const int in = static_cast<int>(std::lround((79 + gap) * after.film().fps));
    CHECK(he && he->walks.size() == 1 && he->walks[0].start == 0 && Rides(after, "Passer-by", in, -1));
  }
}

// On another seat of it for a minute, then not seen for a while, then at the wheel: each when they had it.
void AMinuteBesideTheDriver() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = Street(80);
  OtherTrack one = Someone(1, kStreet, "Passenger");
  InSeat(&one, 0, 60, 1, 1);
  InSeat(&one, 70, 70.2, 1, 0);
  recording.others = {Car(0, 80, 1), one};
  Put(&doc, recording);
  const std::vector<Ride> rides = RidesOfOne(doc, "Passenger");
  CHECK(rides.size() == 2 && rides[0].seat == 1 && rides[0].from == 0 && rides[0].until == 70 * fps);
  CHECK(rides.size() == 2 && rides[1].seat == 0 && rides[1].from == 70 * fps && rides[1].until == -1);
}

// Out of the car, out of sight, and seen on foot again: they are there on each walk and not in the while between, whether they
// drove or sat beside the driver.
void WhoDroveIsNotLeftStandingInTheStreet() {
  for (const int seat : {0, 1}) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording = Street(50);
    OtherTrack one = Someone(1, kStreet, "One");
    InSeat(&one, 0, 10, 1, seat);
    OnFoot(&one, 10, 14, 106, CarZ(10, 1), 1);
    OnFoot(&one, 40, 45, 120, 150, 1);
    recording.others = {Car(0, 20, 1), one};
    Put(&doc, recording);
    const Item* they = Named(doc, "One");
    CHECK(they && they->walks.size() == 2 && Rides(doc, "One", 0, 10 * fps));
    if (!they) continue;
    const auto there = [&](double second) { return InScene(doc.shot(), *they, second * fps, fps, MeasuredGaits()); };
    CHECK(there(5) && there(10) && there(13.9) && !there(15) && !there(39.9) && there(42) && !there(46));
  }
}

// Lost sight of at the wheel and seen on foot later, elsewhere: they drove the car as long as nobody saw them out of it.
void WhoIsLostAtTheWheelDrivesOn() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = Street(50);
  OtherTrack one = Someone(1, kStreet, "Driver");
  InSeat(&one, 0, 10, 1);
  OnFoot(&one, 30, 50, 120, 150, 1);
  recording.others = {Car(0, 25, 1), one};
  Put(&doc, recording);
  CHECK(Rides(doc, "Driver", 0, 30 * fps) && WithNobody(doc, 0, 25) == 0);
}

// Nobody at the wheel in the recording is nobody there in the film.
void ACarNobodyDroveHasNoDriver() {
  Document doc(GameFilm());
  Recording recording = Street(20);
  OtherTrack beside = Someone(2, kStreet, "Passenger");
  InSeat(&beside, 0, 20, 1, 1);
  recording.others = {Car(0, 20, 1), beside};
  Put(&doc, recording);
  CHECK(WithNobody(doc, 0, 20) > 1000 && Passing(doc) == 1);
}

// --- films of before ---

Item Actor(int id, const std::string& kit, bool passing) {
  Item item;
  item.id = id;
  item.kind = ItemKind::Actor;
  item.name = "Actor " + std::to_string(id);
  item.kit = kit;
  item.marked = item.faced = true;
  item.passing = passing;
  return item;
}
Item Seated(int id, const std::string& kit, int car, int seat, int from, int until, bool passing = true) {
  Item item = Actor(id, kit, passing);
  item.rides = car;
  item.seat = seat;
  item.rides_from = from;
  item.rides_until = until;
  return item;
}
Walk AWalk(int start, double seconds) {
  Walk walk;
  walk.start = start;
  walk.name = "Recording 1";
  walk.take = KeysOfBody({Body(0, 90, 190), Body(seconds, 95, 190)});
  return walk;
}
// A car of the street that stands until the second `moves`, `stops` again and is seen for 20 s.
Item ACar(int id, double moves, double stops = 1000) {
  Item item;
  item.id = id;
  item.kind = ItemKind::Vehicle;
  item.name = "Car " + std::to_string(id);
  item.kit = kSedan;
  item.passing = true;
  std::vector<BodySample> samples;
  for (int i = 0; i <= 600; ++i) samples.push_back(Body(i / 30.0, 104, CarZ(i / 30.0, moves, stops)));
  Drive drive;
  drive.name = "Recording 1";
  drive.take = KeysOfBody(samples);
  item.drives.push_back(drive);
  return item;
}
// The film as the version of before that wrote `features` in it left it, and as it is opened now.
Film Opened(const std::vector<Item>& items, int features) {
  Film film = GameFilm();
  film.fps = 60;
  film.shots.resize(1);
  film.shots[0].id = 100;   // the items have the small numbers
  film.shots[0].length = 1200;
  film.shots[0].items = items;
  std::string text = FilmToText(film);
  const std::string says = "\"features\": ";
  const size_t at = text.find(says);
  CHECK(at != std::string::npos);
  text.replace(at, text.find(',', at) - at, says + std::to_string(features));
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error));
  return read;
}
int UntilOf(const Film& film, int id) {
  for (const Item& item : film.shots[0].items) {
    if (item.id == id) return RidesOf(item).empty() ? -2 : RidesOf(item).back().until;
  }
  return -3;
}

void AFilmOfBeforeHasItsDriversBack() {
  const Item car = ACar(10, 1);
  // Lost at 5 s, the driver and who sat beside them; made anew by this version, somebody was put out of it by hand.
  const std::vector<Item> lost = {car, Seated(1, kStreet, 10, 0, 0, 300), Seated(2, kStreet, 10, 1, 0, 300)};
  CHECK(UntilOf(Opened(lost, 6), 1) == -1 && UntilOf(Opened(lost, 6), 2) == -1);
  CHECK(UntilOf(Opened(lost, 9), 1) == 300 && UntilOf(Opened(lost, 9), 2) == 300);
  // Up to the next one there; one who follows at once is right as it is.
  CHECK(UntilOf(Opened({car, Seated(1, kStreet, 10, 0, 0, 300), Seated(2, kOther, 10, 0, 480, -1)}, 8), 1) == 480);
  CHECK(UntilOf(Opened({car, Seated(1, kStreet, 10, 0, 0, 300), Seated(2, kStreet, 10, 0, 300, -1)}, 8), 1) == 300);
  // Who walked away, died, or had a car that stood from then on is left alone.
  Item walked = Seated(1, kStreet, 10, 0, 0, 300), died = Seated(2, kStreet, 10, 1, 0, 300);
  walked.walks.push_back(AWalk(300, 4));
  died.dies_at = 290;
  const Film film = Opened({car, walked, died}, 8);
  CHECK(UntilOf(film, 1) == 300 && UntilOf(film, 2) == 300);
  CHECK(UntilOf(Opened({ACar(10, 30), Seated(1, kStreet, 10, 0, 0, 300)}, 8), 1) == 300);
  // One the person has later is theirs from then on, and empty from where it stood before that; who was beside them is gone.
  for (const int seat : {0, 1}) {
    const auto before = [&](const Item& its, int from) {
      return UntilOf(Opened({its, Seated(1, kStreet, 10, seat, 0, 300), Seated(2, kLucia, 10, 1 - seat, from, -1, false)}, 8), 1);
    };
    CHECK(before(car, 600) == 600 && before(ACar(10, 1, 8), 600) == 480 && before(ACar(10, 1, 5), 600) == 300);
    CHECK(before(car, 300) == 300 && before(car, 120) == 300);
  }
  // Somebody who walked up to its wheel has it to themselves.
  Item next = Seated(2, kOther, 10, 0, 600, -1);
  CHECK(UntilOf(Opened({ACar(10, 11), Seated(1, kStreet, 10, 1, 0, 300), next}, 8), 1) == -1);
  next.walks.push_back(AWalk(0, 10));
  CHECK(UntilOf(Opened({ACar(10, 11), Seated(1, kStreet, 10, 1, 0, 300), next}, 8), 1) == 300);
}

// The one who sat in a parked car until the same one walked up and got in is nowhere, and so is who had no seat left. Nobody
// is put out of the seat of a car that drove meanwhile.
void AFilmOfBeforeHasNobodyInAParkedCar() {
  Item in = Seated(2, kStreet, 10, 0, 600, -1);
  in.walks.push_back(AWalk(0, 10));
  const Film film = Opened({ACar(10, 12), Seated(1, kStreet, 10, 0, 0, 600), in, Actor(3, kStreet, true)}, 8);
  CHECK(UntilOf(film, 1) == -2 && UntilOf(film, 2) == -1 && film.shots[0].items.size() == 4);
  CHECK(IsNowhere(film.shots[0].items[1]) && !IsNowhere(film.shots[0].items[2]) && IsNowhere(film.shots[0].items[3]));
  CHECK(UntilOf(Opened({ACar(10, 2), Seated(1, kStreet, 10, 0, 0, 600), in}, 8), 1) == 600);
  CHECK(UntilOf(Opened({ACar(10, 12), Seated(1, kOther, 10, 0, 0, 600), in}, 8), 1) == 600);
}

}  // namespace

int main() {
  TheGameTakesADriverAway();
  WhoIsSeenInItAgainStayedInIt();
  WhoGetsOutIsOut();
  WhoDiesOnTheWayOutIsNotPutBack();
  NobodyIsBesideThePersonWhoTakesIt();
  WhoIsTakenFromBesideThePersonIsGone();
  TheDriverOfThePersonsCarIsMadeAgain();
  ACarThatStoodEmptyIsEmpty();
  ItDroveOnUntilItStood();
  TheGameMakesADriverAgain();
  AnotherDriverComesLater();
  WhoHasNoSeatLeftIsNotInTheFilm();
  AMomentOnADriversSeatTakesNobodyOffIt();
  NobodySitsInItBeforeTheyGetIn();
  WhoHasItAfterThePerson();
  WhoIsPutOnTheSeatDrives();
  AMinuteBesideTheDriver();
  WhoDroveIsNotLeftStandingInTheStreet();
  WhoIsLostAtTheWheelDrivesOn();
  ACarNobodyDroveHasNoDriver();
  AFilmOfBeforeHasItsDriversBack();
  AFilmOfBeforeHasNobodyInAParkedCar();
  return test::Finish("who_drives_tests");
}
