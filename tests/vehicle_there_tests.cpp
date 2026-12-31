// When the game had the vehicles that the leads were in (core/vehicle_there.h): each is in the film then alone, with those on its seats.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/away.h"
#include "core/drive_plan.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/ride.h"
#include "core/trim.h"
#include "core/vehicle_there.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr char kTruck[] = "Vehicles/Sedans/allander/Allander";
constexpr double kClock = 500;   // the recorder's, when a recording begins

// Ten ticks a second from one second up to another, from (x, z) along z at `speed`.
std::vector<BodySample> Way(double from, double until, float x, float z, float speed = 0, double clock = 0) {
  std::vector<BodySample> way;
  for (int i = 0; from + i / 10.0 <= until + 1e-9; ++i) {
    BodySample sample;
    sample.seconds = clock + from + i / 10.0;
    sample.place = {x, 2, z + static_cast<float>(i / 10.0) * speed};
    way.push_back(sample);
  }
  return way;
}
OtherTrack Track(int key, const std::vector<BodySample>& way, int car = -1, int seat = 0) {
  OtherTrack track;
  track.key = key;
  track.kit = "a_f_y_aa_hiphop_casual_mixed_mid_00";
  track.name = "Passer-by " + std::to_string(key);
  for (const BodySample& sample : way) {
    OtherSample one;
    one.body = sample;
    one.seated = car >= 0;
    one.car = car;
    one.seat = car >= 0 ? seat : -1;
    track.samples.push_back(one);
  }
  return track;
}
bool Is(const std::vector<Away>& all, const std::vector<std::pair<int, int>>& spans) {
  if (all.size() != spans.size()) return false;
  for (size_t i = 0; i < all.size(); ++i) {
    if (all[i].from != spans[i].first || all[i].until != spans[i].second) return false;
  }
  return true;
}
const Item* Find(const Shot& shot, int id) {
  for (const Item& item : shot.items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}
bool There(const Shot& shot, int fps, int id, double second) {
  const Item* item = Find(shot, id);
  CHECK(item);
  return item && InScene(shot, *item, second * fps, fps, MeasuredGaits());
}
// Whoever sits in a vehicle goes with it: not the person, who was elsewhere by the frame it was gone.
bool ThereAllAlong(const Shot& shot, int fps, int id, double from, double until) {
  const Item* item = Find(shot, id);
  for (int frame = static_cast<int>(from * fps); item && frame <= static_cast<int>(until * fps); ++frame) {
    if (!InScene(shot, *item, frame, fps, MeasuredGaits())) return false;
  }
  return item != nullptr;
}
Film OpenedAgain(const Film& film, bool of_before = false) {
  std::string text = FilmToText(film);
  if (of_before) {
    const size_t at = text.find("\"features\"");
    CHECK(at != std::string::npos);
    text.erase(at, text.find(',', at) + 1 - at);
  }
  Film again;
  std::string error;
  CHECK(FilmFromText(text, &again, &error));
  return again;
}

void WhatIsKnownOfIt() {
  const auto when = [](double seen, bool came, double gone, const std::vector<BodySample>& samples) {
    VehicleThere there;
    there.seen = seen;
    there.came = came;
    there.gone = gone;
    return WhenItWasNot(there, samples, {}, 950, 10);
  };
  const std::vector<BodySample> stands = Way(480, 940, 5, 5), drives = Way(480, 940, 5, 5, 12);
  CHECK(Is(when(471, true, -1, stands), {{0, 4710}}));    // its place was in sight before, and nothing there
  CHECK(when(471, false, -1, stands).empty());            // come round a corner
  CHECK(when(-1, false, -1, stands).empty() && when(0.1, true, -1, stands).empty() && when(0, false, -1, drives).size() == 1);
  CHECK(Is(when(-1, false, -1, drives), {{0, 4800}}));    // nobody read a store: on its way it did not stand there
  CHECK(when(-1, false, -1, Way(0.1, 940, 5, 5, 12)).empty());
  CHECK(Is(when(-1, false, 940.1, stands), {{9401, kMostFilmFrames}}));
  CHECK(when(-1, false, 949.5, Way(480, 949.4, 5, 5)).empty());
  CHECK(Is(when(471, true, 940.1, stands), {{0, 4710}, {9401, kMostFilmFrames}}));
  CHECK(WhenItWasNot({}, {}, {}, 950, 10).empty());
  const VehicleThere later = Since({kClock + 471, true, kClock + 940}, kClock);
  CHECK(later.came && later.seen == 471 && later.gone == 940);
  const VehicleThere before = Since({kClock - 1, false, -1}, kClock);
  CHECK(before.seen == 0 && before.gone == -1);
}

// The person as they were in a recording of so many seconds, and the vehicles 1 (the first they were in) and 2 (the other).
struct Try {
  Recording recording;
  Document doc{GameFilm()};
  Recorded made;
  int fps = 0;

  void Seated(int car, double from, double until) {
    for (const BodySample& sample : Way(from, until, 0, 0)) recording.seats.push_back({kClock + sample.seconds, car == 1 ? -1 : car - 2, 0});
  }
  void OnFoot(double from, double until, float x, float z) {
    for (const BodySample& sample : Way(from, until, x, z, 0, kClock)) recording.body.push_back(sample);
  }
  void Other(const std::vector<BodySample>& samples) {
    RecordedCar car;
    car.key = 2;
    car.kit = kTruck;
    car.title = "Truck 2";
    car.samples = samples;
    recording.other_cars.push_back(car);
  }
  // Those of the street who were there from the start.
  void Street(int people, double until) {
    for (int i = 0; i < people; ++i) recording.others.push_back(Track(100 + i, Way(0, until, 30 + static_cast<float>(i), 0)));
  }
  void Add(double seconds) {
    recording.seconds = seconds;
    recording.car_key = 1;
    recording.seats_known = true;
    RecordedDriver driver;
    driver.kit = "player_story000_00";
    driver.name = "Lucia";
    made = AddRecordedDrive(&doc, 0, kTruck, "Truck", "", recording, MeasuredGaits(), &driver);
    CHECK(made.item != 0 && made.cars.size() == recording.other_cars.size());
    fps = doc.film().fps;
  }
  bool Of(int vehicle, double second) const { return There(doc.shot(), fps, vehicle == 1 ? made.item : made.cars[0], second); }
};

// A mission failed at 949.6 s: the lead was set back to where they had been at 640 s, and a truck like the first one was there at 953 s.
// `cut`: a scene of the game's own took them somewhere else instead. `told`: the recorder says when the first was gone and the second came.
Try TheMissionBeganAgain(bool cut, bool told) {
  Try one;
  one.recording.car = Way(0, 100, 10, 0, 0, kClock);
  for (const BodySample& sample : Way(100.1, 900, 10, 0, 1, kClock)) one.recording.car.push_back(sample);
  for (const BodySample& sample : Way(900.1, 949.5, 10, 800, 0, kClock)) one.recording.car.push_back(sample);
  one.OnFoot(0, 99.9, 12, 0);
  one.Seated(1, 100, 900);
  one.OnFoot(900.1, 949.5, 12, 800);
  const float back = cut ? 5000.0f : 540.0f;
  one.OnFoot(949.6, 953.4, 12, back);
  std::vector<BodySample> second = Way(953, 955, 14, back + 2, 0, kClock);
  for (const BodySample& sample : Way(955.1, 960, 14, back + 2, 3, kClock)) second.push_back(sample);
  one.Other(second);
  one.Seated(2, 953.5, 960);
  one.Street(7, 949.5);
  one.recording.others.push_back(Track(50, Way(100, 949.5, 0, 0), 1, 1));   // the other lead, who was in the first one all the time
  one.recording.others.back().kit = "player_story000_01";
  one.recording.others.back().with = true;
  if (told) one.recording.car_there.gone = kClock + 949.6;
  if (told) one.recording.other_cars[0].there = {kClock + 953, true, -1};
  one.Add(960);
  return one;
}

void TheSecondTryHasItsOwnTruck() {
  for (const bool told : {true, false}) {
    const Try one = TheMissionBeganAgain(false, told);
    CHECK(one.made.wipes.size() == 1 && one.made.wipes[0].restart() && std::fabs(one.made.wipes[0].back - 260) < 1);
    for (const double second : {0.0, 60.0, 500.0, 871.0, 900.0, 949.0}) CHECK(one.Of(1, second) && !one.Of(2, second));
    for (const double second : {953.5, 957.0, 960.0, 990.0}) CHECK(!one.Of(1, second) && one.Of(2, second));
    // With no store read nobody knows that it was not there yet when the person was set back, and walks up to it.
    CHECK(!one.Of(1, 950) && one.Of(2, 950) == !told && one.Of(2, 949.7) == !told);
    const int jason = one.made.Of(50);
    CHECK(There(one.doc.shot(), one.fps, jason, 500) && There(one.doc.shot(), one.fps, jason, 949));
    CHECK(!There(one.doc.shot(), one.fps, jason, 950) && !There(one.doc.shot(), one.fps, jason, 959));
    CHECK(ThereAllAlong(one.doc.shot(), one.fps, one.made.driver, 948, 955) && ThereAllAlong(one.doc.shot(), one.fps, one.made.driver, 0, 1));
  }
  // Nor whether one that was seen a while after it came then: its place was not in sight before, or the store could not be read.
  for (const double seen : {-1.0, 953.0, 958.0, 968.0}) {
    VehicleThere there;
    there.seen = seen;
    Wipe wipe;
    wipe.from = 949.5;
    wipe.until = 949.6;
    wipe.back = 260;
    CHECK(Is(WhenItWasNot(there, Way(968, 990, 5, 5), {wipe}, 990, 10), {{0, 9496}}));
    there.came = seen >= 0;
    CHECK(Is(WhenItWasNot(there, Way(968, 990, 5, 5), {wipe}, 990, 10), {{0, seen < 0 ? 9496 : static_cast<int>(seen * 10)}}));
  }
  // The scene was cleared for something else: a vehicle nobody says was gone is there.
  const Try cut = TheMissionBeganAgain(true, false);
  CHECK(cut.made.wipes.size() == 1 && !cut.made.wipes[0].restart());
  for (const double second : {0.0, 500.0, 900.0, 951.0, 959.0}) CHECK(cut.Of(1, second) && cut.Of(2, second));
}

// Both vehicles of a chase end with everybody else at 571.17 s, and the lead is where they were 69 s before.
void BothAreGoneWithTheirRiders() {
  Try one;
  one.recording.car = Way(0, 571.1, 10, 0, 1, kClock);
  one.Seated(1, 0, 571.1);
  one.OnFoot(571.3, 573.9, 10.9f, 502);
  one.Street(28, 571.1);
  one.recording.others.push_back(Track(60, Way(0, 571.1, 20, 0, 1)));   // the plane the other lead is in
  one.recording.others.back().vehicle = true;
  one.recording.others.back().kit = kTruck;
  one.recording.others.push_back(Track(50, Way(0, 571.1, 0, 0), 60, 0));
  one.recording.others.back().kit = "player_story000_01";
  one.recording.others.back().with = true;
  one.recording.others.push_back(Track(51, Way(0, 571.1, 0, 0), 60, 1));
  one.recording.others.push_back(Track(52, Way(0, 571.1, 0, 0), 1, 1));
  one.recording.others.back().with = true;
  one.Add(573.9);
  CHECK(one.made.wipes.size() == 1 && one.made.wipes[0].ended == 31 && one.made.wipes[0].of == 31);
  const Item* plane = Find(one.doc.shot(), one.made.Of(60));
  CHECK(plane && !plane->passing);
  for (const int id : {one.made.item, one.made.Of(60), one.made.Of(50), one.made.Of(51), one.made.Of(52)}) {
    CHECK(There(one.doc.shot(), one.fps, id, 1) && There(one.doc.shot(), one.fps, id, 571) && !There(one.doc.shot(), one.fps, id, 572));
  }
  CHECK(ThereAllAlong(one.doc.shot(), one.fps, one.made.driver, 570, 573.9));

  // The one the person played is gone too, and the other lead, who was in another vehicle, is where they were 69 s before.
  Try other;
  other.recording.car = Way(0, 571.1, 10, 0, 1, kClock);
  other.Seated(1, 0, 571.1);
  other.Street(28, 571.1);
  other.recording.others.push_back(one.recording.others[28]);
  OtherTrack lead = Track(50, Way(0, 571, 20, 0, 1), 60, 0);
  for (const OtherSample& sample : Track(50, Way(571.2, 573.9, 20.5f, 502)).samples) lead.samples.push_back(sample);
  lead.kit = "player_story000_01";
  lead.with = true;
  other.recording.others.push_back(lead);
  other.Add(573.9);
  CHECK(other.made.wipes.size() == 1 && other.made.wipes[0].restart());
  for (const int id : {other.made.item, other.made.Of(60), other.made.driver}) {
    CHECK(There(other.doc.shot(), other.fps, id, 1) && There(other.doc.shot(), other.fps, id, 571) && !There(other.doc.shot(), other.fps, id, 572));
  }
  for (const double second : {0.0, 300.0, 571.0, 572.0, 573.5}) CHECK(There(other.doc.shot(), other.fps, other.made.Of(50), second));

  // Up to the frame they are seen elsewhere in it is there with them, and not a frame longer.
  const auto with = [](std::vector<Away> away, int from, int until) {
    Item vehicle;
    vehicle.away = std::move(away);
    Ride ride;
    ride.from = from;
    ride.until = until;
    ThereWithThePerson(&vehicle.away, ride);
    return vehicle.away;
  };
  CHECK(Is(with({{0, 50}, {571, kMostFilmFrames}}, 100, 580), {{0, 50}, {580, kMostFilmFrames}}));
  CHECK(Is(with({{0, 50}, {571, kMostFilmFrames}}, 100, 300), {{0, 50}, {571, kMostFilmFrames}}));
  CHECK(Is(with({{0, 50}, {571, kMostFilmFrames}}, 40, -1), {{0, 40}, {571, kMostFilmFrames}}) && with({{0, 50}}, 0, 300).empty());
}

// A car of the street that stood there and is driven at 300 s, one that drove up then, and one the game made in sight.
void WhatStoodThereStoodThereBefore() {
  const auto of = [](const std::vector<BodySample>& samples, const VehicleThere& there) {
    Try one;
    one.recording.car = Way(0, 400, 10, 0, 0, kClock);
    one.recording.car_there.seen = kClock;
    one.OnFoot(0, 99.9, 12, 0);
    one.Seated(1, 100, 150);
    one.OnFoot(150.1, 299.9, 12, 0);
    one.Seated(1, 300, 310);   // into it again
    one.OnFoot(310.1, 320, 12, 0);
    one.Other(samples);
    one.recording.other_cars[0].there = there;
    one.Seated(2, 320.1, 400);
    one.Add(400);
    for (const double second : {0.0, 120.0, 200.0, 305.0, 399.0}) CHECK(one.Of(1, second));
    return one;
  };
  std::vector<BodySample> driven = Way(300, 325, 20, 0, 0, kClock);
  for (const BodySample& sample : Way(325.1, 400, 20, 0, 9, kClock)) driven.push_back(sample);
  const Try parked = of(driven, {kClock, false, -1});
  for (const double second : {0.0, 200.0, 299.0, 350.0}) CHECK(parked.Of(2, second));
  const Try made = of(driven, {kClock + 250, true, -1});
  CHECK(!made.Of(2, 0) && !made.Of(2, 249) && made.Of(2, 251) && made.Of(2, 299) && made.Of(2, 400));
  const Try drove_up = of(Way(300, 400, 20, 0, 9, kClock), {});
  CHECK(!drove_up.Of(2, 0) && !drove_up.Of(2, 299) && drove_up.Of(2, 300) && drove_up.Of(2, 400));

  // Recorded again it is one of the film's own, which was there before.
  Document doc = made.doc;
  Recording again;
  again.seconds = 20;
  again.car = Way(5, 20, 20, 0, 9, kClock);
  again.car_from = 5;
  const int id = made.made.cars[0];
  CHECK(AddRecordedDrive(&doc, id, kTruck, "", "", again, MeasuredGaits()).item == id);
  CHECK(There(doc.shot(), made.fps, id, 0) && There(doc.shot(), made.fps, id, 10));
}

// The gaps are the same in the file, in a film that is cut, and when the drive is moved in time.
void TheyStayWithTheDrive() {
  const Try one = TheMissionBeganAgain(false, true);
  const int fps = one.fps, first = one.made.item, second = one.made.cars[0];
  const Film again = OpenedAgain(one.doc.film());
  for (const int id : {first, second}) {
    const std::vector<Away>&was = Find(one.doc.shot(), id)->away, &is = Find(again.shots[0], id)->away;
    CHECK(was.size() == 1 && is.size() == 1 && was[0].from == is[0].from && was[0].until == is[0].until);
  }
  CHECK(!Find(again.shots[0], first)->away.empty() && Find(again.shots[0], first)->away.back().until == kMostFilmFrames);
  Shot cut = again.shots[0];
  CHECK(TrimShot(&cut, 940 * fps, 958 * fps, fps, MeasuredGaits()));
  cut.length = 100 * fps;
  CHECK(There(cut, fps, first, 9) && !There(cut, fps, first, 10) && !There(cut, fps, first, 90));
  CHECK(!There(cut, fps, second, 0) && !There(cut, fps, second, 12) && There(cut, fps, second, 13.5) && There(cut, fps, second, 90));
  cut = again.shots[0];
  CHECK(TrimShot(&cut, 0, 600 * fps, fps, MeasuredGaits()));   // the end is cut off: it does not come back in a longer film
  cut.length = 1000 * fps;
  CHECK(There(cut, fps, first, 900) && !There(cut, fps, second, 900) && !There(cut, fps, second, 999));

  Shot shot = again.shots[0];
  for (Item& item : shot.items) {
    if (item.id != first && item.id != second) continue;
    std::vector<Drive> later = item.drives;
    for (Drive& drive : later) drive.start += 2 * fps;
    item.away = AwayWithDrives(item.away, item.drives, later);
    item.drives = later;
  }
  CHECK(There(shot, fps, first, 0) && There(shot, fps, first, 951) && !There(shot, fps, first, 952) && !There(shot, fps, first, 2000));
  // The person gets into the second at 953.5 s as before: it stands there for them until it drives.
  CHECK(!There(shot, fps, second, 0) && !There(shot, fps, second, 953.4) && There(shot, fps, second, 953.5) && There(shot, fps, second, 955));
  CHECK(ThereAllAlong(shot, fps, one.made.driver, 948, 960));
  // Where the person has it drive by hand it is there, before and after that too; without its recorded drive all along.
  Item truck = *Find(shot, first);
  const auto gone = [&](double second) { return NotThere(shot.items, truck, second * fps); };
  CHECK(!gone(951) && gone(960));
  Drive drawn;
  drawn.start = 970 * fps;
  drawn.points = {{10, 2, 900}};
  truck.drives.push_back(drawn);
  CHECK(!gone(960) && !gone(975) && !gone(1500));
  CHECK(AwayWithDrives(truck.away, truck.drives, {drawn}).empty() && AwayWithDrives(truck.away, truck.drives, {}).empty());
  CHECK(AwayWithDrives(truck.away, truck.drives, truck.drives).size() == 1);
}

// Drawn where its recorded drive ends, which is a tick before the game had it no more, a drive is driven to its end.
void ADriveIsDrawnRightBehindIt() {
  Try one;
  one.recording.car = Way(0, 60, 10, 0, 1, kClock);
  one.recording.car_there.gone = kClock + 60.05;
  one.Seated(1, 0, 40);
  one.OnFoot(40.1, 100, 12, 40);
  one.recording.others.push_back(Track(50, Way(0, 60, 0, 0), 1, 1));
  one.Add(100);
  const int fps = one.fps, car = one.made.item, rider = one.made.Of(50);
  const auto there = [&](const Shot& shot, double from, double until) {
    return ThereAllAlong(shot, fps, car, from, until) && ThereAllAlong(shot, fps, rider, from, until);
  };
  CHECK(there(one.doc.shot(), 0, 60) && !There(one.doc.shot(), fps, car, 60.2) && !There(one.doc.shot(), fps, rider, 60.2));
  for (const double at : {30.0, 60.0, 60.1, 90.0}) {   // with the playhead on the recorded drive, at its end, and behind it
    Shot shot = one.doc.shot();
    for (Item& item : shot.items) {
      if (item.id != car) continue;
      const Item was = item;
      Drive drawn;
      drawn.start = static_cast<int>(at * fps);
      drawn.points = {{10, 2, 100}};
      const int index = PlaceDrive(&item, drawn, fps);
      item.away = AwayWithDrives(was.away, was.drives, item.drives);
      CHECK(index == 1 && item.drives[1].start >= 60 * fps && DrivesEnd(DriveBlocks(item, fps)) > 61 * fps);
    }
    CHECK(there(shot, 0, 100));
    for (Item& item : shot.items) {   // and without that drive it is gone where it was
      if (item.id == car) item.drives.pop_back();
    }
    CHECK(there(shot, 0, 60) && !There(shot, fps, car, 60.2) && !There(shot, fps, rider, 60.2));
  }
}

// A car that the game made in sight at 50 s and took away at 100 s. The person was in it from 52 s to 90 s. Its recorded drive is moved in
// time, and their ride is not.
void WhoeverGetsInFindsItThere() {
  Try one;
  one.recording.car = Way(0, 40, 10, 0, 0, kClock);
  one.recording.car_there.seen = kClock;
  one.OnFoot(0, 9.9, 12, 0);
  one.Seated(1, 10, 20);
  one.OnFoot(20.1, 51.9, 12, 0);
  one.Other(Way(50, 100, 14, 0, 1, kClock));
  one.recording.other_cars[0].there = {kClock + 50, true, kClock + 100.05};
  one.Seated(2, 52, 90);
  one.OnFoot(90.1, 200, 12, 40);
  one.Add(200);
  const int fps = one.fps, car = one.made.cars[0], person = one.made.driver;
  Shot shot = one.doc.shot();
  const Item was = *Find(shot, car);
  CHECK(Is(was.away, {{0, 3000}, {6003, kMostFilmFrames}}));
  const auto move_by = [&](int seconds) {
    for (Item& item : shot.items) {
      if (item.id != car) continue;
      std::vector<Drive> drives = item.drives;
      for (Drive& drive : drives) drive.start = was.drives[0].start + seconds * fps;
      item.away = AwayWithDrives(item.away, item.drives, drives);
      item.drives = drives;
    }
    CHECK(ThereAllAlong(shot, fps, person, 0, 200));
  };
  const auto there = [&](double second) { return There(shot, fps, car, second); };
  CHECK(!there(49.9) && ThereAllAlong(shot, fps, car, 50, 100) && !there(100.1) && !there(199));
  for (const int by : {3, 6, 10}) move_by(by);   // as it is dragged: it stands there as they get in, and drives off later
  CHECK(!there(51.9) && ThereAllAlong(shot, fps, car, 52, 110) && !there(110.1));
  Shot cut = shot;
  CHECK(TrimShot(&cut, 55 * fps, 150 * fps, fps, MeasuredGaits()));
  CHECK(ThereAllAlong(cut, fps, person, 0, 95) && ThereAllAlong(cut, fps, car, 0, 55) && !There(cut, fps, car, 55.1));
  for (const int by : {4, -9, -30}) move_by(by);   // gone at 70 s now, and there until they get out
  CHECK(!there(19.9) && ThereAllAlong(shot, fps, car, 20, 90) && !there(90.1) && !there(199));
  move_by(0);
  CHECK(!there(49.9) && ThereAllAlong(shot, fps, car, 50, 100) && !there(100.1));

  // Whom the person puts into it for the whole film comes with it: it does not stand there before for that. From a frame of their own
  // on it does. And a passer-by has none of it.
  Item other;
  other.id = 900;
  other.kind = ItemKind::Actor;
  other.rides = car;
  other.seat = 1;
  shot.items.push_back(other);
  CHECK(!there(0) && !there(49.9) && !there(100.1) && !There(shot, fps, 900, 49.9) && ThereAllAlong(shot, fps, 900, 50, 100));
  shot.items.back().rides_until = 120 * fps;
  CHECK(!there(49.9) && ThereAllAlong(shot, fps, car, 50, 119.9) && !there(120.1) && ThereAllAlong(shot, fps, 900, 50, 200));
  shot.items.back().rides_from = 30 * fps;
  CHECK(!there(29.9) && ThereAllAlong(shot, fps, car, 30, 119.9) && !there(120.1) && ThereAllAlong(shot, fps, 900, 0, 200));
  CHECK(NeededIn(shot, *Find(shot, car), 0, fps, MeasuredGaits()) == 30 * fps);
  shot.items.back().passing = true;
  CHECK(!there(49.9) && !there(100.1) && !There(shot, fps, 900, 40));
}

// One that is not there is in no other's way, and is needed when it comes.
void ItIsInNobodysWay() {
  Film film = GameFilm();
  Item stands;
  stands.id = 7;
  stands.kind = ItemKind::Vehicle;
  stands.kit = kTruck;
  stands.marked = true;
  stands.position[2] = -30;
  Item drives = stands;
  drives.id = 8;
  drives.position[2] = 0;
  Drive drive;
  drive.points = {{0, 0, -60}};
  drives.drives = {drive};
  film.shots[0].length = 2000;
  film.shots[0].items.push_back(stands);
  film.shots[0].items.push_back(drives);
  Document doc(film);
  DriveBakery bakery;
  const DriveWorld world;
  CHECK(!bakery.Get(doc, world)->clashes.empty());
  doc.EditItem(7, "Test")->away = {{0, 1500}};
  CHECK(bakery.Get(doc, world)->clashes.empty());
  const int actor = doc.AddItem(ItemKind::Actor, "Somebody", "test", false);
  doc.EditItem(actor, "Test")->rides = 7;
  doc.EditItem(actor, "Test")->rides_from = 1;   // they sit in it, and are there
  CHECK(!bakery.Get(doc, world)->clashes.empty());
  doc.EditItem(actor, "Test")->rides = 0;
  CHECK(bakery.Get(doc, world)->clashes.empty());

  const Item& item = *Find(doc.shot(), 7);
  const auto needed = [&](double frame) { return NeededIn(doc.shot(), item, frame, 60, MeasuredGaits()); };
  CHECK(needed(0) == 1500 && needed(1499) == 1 && needed(1500) == -1);
  doc.EditItem(7, "Test")->away = {{100, kMostFilmFrames}};
  CHECK(needed(99) == -1 && needed(100) > 1e8 && needed(1999) > 1e8);
  CHECK(NeededIn(doc.shot(), *Find(doc.shot(), 8), 0, 60, MeasuredGaits()) == -1);
}

// In a film of before 0.3.0 two of the very same look that are on their drives one after the other are one.
void TwinsOfAnOlderFilm() {
  Film film = GameFilm();
  const auto put = [&](int id, int from, int until, const std::string& name) {
    Item item;
    item.id = id;
    item.kind = ItemKind::Vehicle;
    item.kit = kTruck;
    for (uint32_t i = 0; i < 25; ++i) item.parts.push_back({100 + i, 900 + i});
    Drive drive;
    drive.start = from;
    drive.name = name;
    drive.take.resize(2);
    drive.take[1].seconds = static_cast<float>(until - from) / 60;
    item.drives = {drive};
    film.shots[0].items.push_back(item);
    return film.shots[0].items.size() - 1;
  };
  film.fps = 60;
  film.shots[0].length = 57400;
  const size_t a = put(3, 8198, 56977, "Recording 1"), b = put(4, 57179, 57358, "Recording 1");
  const auto there = [&](const Film& one, int id, int frame) { return InScene(one.shots[0], *Find(one.shots[0], id), frame, 60, MeasuredGaits()); };
  const auto in = [&](const Film& one, int frame) { return (there(one, 3, frame) ? 1 : 0) + (there(one, 4, frame) ? 2 : 0); };
  Film again = OpenedAgain(film, true);
  for (const int frame : {0, 8198, 53000, 56977, 57178}) CHECK(in(again, frame) == 1);
  for (const int frame : {57179, 57300, 57399}) CHECK(in(again, frame) == 2);
  CHECK(in(OpenedAgain(again), 57300) == 2 && in(OpenedAgain(again), 0) == 1);
  // One of 0.3.0 says itself when they were there.
  CHECK(in(OpenedAgain(film), 0) == 3 && in(OpenedAgain(film), 57300) == 3);

  const Film was = film;
  const auto both = [&](const char* what) {
    again = OpenedAgain(film, true);
    const bool all = in(again, 0) == 3 && in(again, 53000) == 3 && in(again, 57300) == 3;
    if (!all) std::printf("not there all along: %s\n", what);
    CHECK(all);
    film = was;
  };
  film.shots[0].items[b].parts[7].item = 1;
  both("another part");
  film.shots[0].items[a].parts.clear();
  film.shots[0].items[b].parts.clear();
  both("no parts known");
  film.shots[0].items[b].drives[0].name = "Recording 2";
  both("another recording");
  film.shots[0].items[b].drives[0].start = 56000;
  both("both on their drives at one time");
  film.shots[0].items[b].drives.push_back(Drive{});
  film.shots[0].items[b].drives.back().start = 57360;
  film.shots[0].items[b].drives.back().points = {{0, 0, -60}};
  both("the person has it drive by hand");
  // Three of them, each in its time; one that only passed by is what it was.
  put(5, 57360, 57390, "Recording 1");
  film.shots[0].items[put(6, 100, 200, "Recording 1")].passing = true;
  again = OpenedAgain(film, true);
  CHECK(in(again, 0) == 1 && in(again, 57300) == 2 && in(again, 57370) == 0);
  CHECK(!there(again, 5, 0) && !there(again, 5, 57300) && there(again, 5, 57370) && there(again, 5, 57399));
  CHECK(there(again, 6, 150) && !there(again, 6, 250) && Find(again.shots[0], 6)->away.empty());
}

}  // namespace

// A bus the game had twice for a while: only one of them is there then, and the driver sits in that one all the time.
void TwoBusesInOne() {
  const auto bus = [](int id, const char* model, int start, double from, double until, bool passing) {
    Item item;
    item.id = id;
    item.kind = ItemKind::Vehicle;
    item.kit = std::string("Vehicles/Vans & Buses/") + model + "/Bus";
    item.passing = passing;
    Drive drive;
    drive.name = "Recording 1";
    drive.start = start;
    for (double t = from; t < until; t += 0.03) {
      BodyKey key;
      key.seconds = static_cast<float>(t - from);
      key.place = {static_cast<float>(20 * t), 3, 0};
      drive.take.push_back(key);
    }
    item.drives = {drive};
    return item;
  };
  Shot shot;
  shot.length = 60 * 60;
  Item driver;
  driver.id = 7;
  driver.kind = ItemKind::Actor;
  driver.rides = 11, driver.seat = -1, driver.rides_from = 10 * 60, driver.rides_until = 20 * 60;
  driver.later_rides = {{4, -1, 20 * 60, 24 * 60}, {11, -1, 24 * 60, 30 * 60}, {4, -1, 30 * 60, 50 * 60}};
  shot.items = {bus(4, "bus2_dmg", 20 * 60, 20, 50, false), bus(11, "bus2_frag", 10 * 60, 10, 30, true), driver, bus(12, "bus", 10 * 60, 10, 30, true)};
  Item behind = bus(13, "bus2", 10 * 60, 10.3, 30, true);   // the same make, but it drives behind
  shot.items.push_back(behind);
  CHECK(MendDoubles(&shot, 60));
  CHECK(shot.items[0].away.empty() && shot.items[3].away.empty() && shot.items[4].away.empty());
  CHECK(shot.items[1].away.size() == 1);
  if (shot.items[1].away.size() == 1) {
    CHECK(std::abs(shot.items[1].away[0].from - 20 * 60) <= 2 && std::abs(shot.items[1].away[0].until - 30 * 60) <= 4);
  }
  const std::vector<Ride> rides = RidesOf(shot.items[2]);
  CHECK(rides.size() == 2);
  if (rides.size() == 2) {
    CHECK(rides[0].vehicle == 11 && rides[0].from == 10 * 60 && std::abs(rides[0].until - 20 * 60) <= 2);
    CHECK(rides[1].vehicle == 4 && rides[1].seat == -1 && std::abs(rides[1].from - 20 * 60) <= 2 && rides[1].until == 50 * 60);
  }
  CHECK(!MendDoubles(&shot, 60));   // once
}

int main() {
  TwoBusesInOne();
  WhatIsKnownOfIt();
  TheSecondTryHasItsOwnTruck();
  BothAreGoneWithTheirRiders();
  WhatStoodThereStoodThereBefore();
  TheyStayWithTheDrive();
  ADriveIsDrawnRightBehindIt();
  WhoeverGetsInFindsItThere();
  ItIsInNobodysWay();
  TwinsOfAnOlderFilm();
  return test::Finish("vehicle_there_tests");
}
