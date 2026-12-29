// Since when those who go with the person are on their seats, and until when (core/companions.h), and where somebody was who rode for a
// part of the time.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/companions.h"
#include "core/film.h"
#include "core/leads.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/ride.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr char kStreet[] = "a_f_y_aa_hiphop_casual_mixed_mid_00";
constexpr char kFriend[] = "cs_brian_heder";
constexpr int kOwnCar = 90;    // the key of the vehicle the person was in
constexpr int kThatCar = 91;   // of another one

BodySample Body(double seconds, float x, float z) {
  BodySample sample;
  sample.seconds = seconds;
  sample.place = {x, 2, z};
  return sample;
}
// Adds ticks from one second up to, not including, another, ten a second: on foot along x at 1 m/s, or on a `seat` of `car`.
void Seen(OtherTrack* track, double from, double until, int car = -1, int seat = 0, float x = 100) {
  for (int i = 0; from + i / 10.0 < until - 1e-9; ++i) {
    OtherSample one;
    one.body = Body(from + i / 10.0, x + (car < 0 ? static_cast<float>(i) * 0.1f : 0.0f), 200);
    one.seated = car >= 0;
    one.car = car;
    one.seat = car >= 0 ? seat : -1;
    track->samples.push_back(one);
  }
}
OtherTrack Someone(int key, const std::string& kit, bool with) {
  OtherTrack track;
  track.key = key;
  track.kit = kit;
  track.name = "Somebody";
  track.with = with;
  return track;
}
// Another vehicle, going along x at 1 m/s.
OtherTrack ThatCar(double from, double until) {
  OtherTrack track = Someone(kThatCar, "Vehicles/Sedans/allander/Allander", false);
  track.vehicle = true;
  Seen(&track, from, until);
  return track;
}

// The person at the wheel of their own vehicle up to `out`, then on foot to the end.
Document Driven(double out, double seconds, const std::vector<OtherTrack>& others) {
  Recording recording;
  recording.seconds = seconds;
  recording.car_key = kOwnCar;
  for (int i = 0; i / 10.0 < seconds - 1e-9; ++i) {
    const float t = static_cast<float>(i) / 10;
    if (t < out) recording.car.push_back(Body(50 + i / 10.0, 100, 210 - t * 2));
    else recording.body.push_back(Body(50 + i / 10.0, 98 - t + static_cast<float>(out), 210 - static_cast<float>(out) * 2));
  }
  recording.others = others;
  Document doc(GameFilm());
  RecordedDriver driver;
  driver.kit = kJasonModel;
  driver.name = "Jason";
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits(), &driver);
  CHECK(made.item != 0 && made.driver != 0);
  return doc;
}
// How many of a kind are in the scene at a second.
int There(const Document& doc, const char* kit, double second) {
  const int fps = doc.film().fps;
  return static_cast<int>(std::count_if(doc.shot().items.begin(), doc.shot().items.end(), [&](const Item& item) {
    return item.kit == kit && InScene(doc.shot(), item, second * fps, fps, MeasuredGaits());
  }));
}
OtherTrack Beside(double from, double until, const char* kit = kFriend, int key = 1) {
  OtherTrack track = Someone(key, kit, true);
  Seen(&track, from, until, kOwnCar, 1);
  return track;
}

// Last seen on the seat at 201.2 s, with the person driving on to 373 s: they are gone from then on. Fails when who was never seen again
// sits there to the end.
void WhoVanishedDoesNotRideOn() {
  const Document doc = Driven(373, 400, {Beside(0, 201.2)});
  CHECK(There(doc, kFriend, 0) == 1 && There(doc, kFriend, 200) == 1);
  for (const double second : {201.5, 210.0, 300.0, 372.0, 390.0}) CHECK(There(doc, kFriend, second) == 0);
  // The person left them in the vehicle: nobody looked at its seats after that, and there they stay.
  const Document left = Driven(201, 400, {Beside(0, 201.2)});
  CHECK(There(left, kFriend, 200) == 1 && There(left, kFriend, 300) == 1 && There(left, kFriend, 390) == 1);
  // Who died on the seat, and the other lead, whom the game puts away (core/leads.h), stay on it.
  OtherTrack dead = Beside(0, 201.2);
  dead.died = 150;
  CHECK(There(Driven(373, 400, {dead}), kFriend, 300) == 1);
  CHECK(There(Driven(373, 400, {Beside(0, 201.2, kLuciaModel)}), kLuciaModel, 300) == 1);
}

// A cut made them anew: the seat is never empty for a moment, nor has it two. Made anew eight seconds later it was empty until then.
void MadeAnewTheyKeepTheSeat() {
  Document doc = Driven(373, 400, {Beside(0, 100), Beside(100.4, 300, kFriend, 2)});
  for (const double second : {50.0, 99.0, 100.2, 101.0, 299.0}) CHECK(There(doc, kFriend, second) == 1);
  CHECK(There(doc, kFriend, 301) == 0);
  doc = Driven(373, 400, {Beside(0, 100), Beside(108, 300, kFriend, 2)});
  CHECK(There(doc, kFriend, 99) == 1 && There(doc, kFriend, 104) == 0 && There(doc, kFriend, 109) == 1);
  // With the person out of it since 60 s nobody looked at that seat meanwhile: they sat there.
  doc = Driven(60, 400, {Beside(0, 100), Beside(108, 300, kFriend, 2)});
  for (const double second : {99.0, 104.0, 109.0, 299.0}) CHECK(There(doc, kFriend, second) == 1);
}

// Found half a second after the start they sat there from the start. Found minutes later beside the person who drove without them until
// then, or in a vehicle that came by only then, they did not. Fails when each first ride begins with the film.
void WhoWasFoundLateWasNotThere() {
  Document doc = Driven(373, 400, {Beside(0.5, 380)});
  CHECK(There(doc, kFriend, 0) == 1 && There(doc, kFriend, 0.3) == 1 && There(doc, kFriend, 370) == 1);
  doc = Driven(373, 400, {Beside(50, 380)});
  CHECK(There(doc, kFriend, 0) == 0 && There(doc, kFriend, 49) == 0 && There(doc, kFriend, 50.5) == 1);
  // At the wheel of their own from 106 s on, seen there at 108 s, later beside the person.
  OtherTrack drives = Someone(1, kFriend, true);
  Seen(&drives, 108, 120, kThatCar, 0);
  Seen(&drives, 120, 130);
  Seen(&drives, 130, 380, kOwnCar, 1);
  doc = Driven(373, 400, {ThatCar(106, 125), drives});
  CHECK(There(doc, kFriend, 0) == 0 && There(doc, kFriend, 50) == 0 && There(doc, kFriend, 105) == 0);
  for (const double second : {106.5, 109.0, 125.0, 200.0, 370.0}) CHECK(There(doc, kFriend, second) == 1);
}

void TheRulesAlone() {
  CHECK(OnTheSeatFrom(0.5, 0, {{0, 90}}, 1) == 0 && OnTheSeatFrom(50, 0, {{0, 90}}, 1) == 50 && OnTheSeatFrom(50, 0, {{49.5, 90}}, 1) == 0);
  CHECK(OnTheSeatFrom(110, 106, {{120, 200}}, 1) == 106 && OnTheSeatFrom(110, 111, {}, 1) == 110 && OnTheSeatFrom(110, 0.5, {}, 1) == 0);
  CHECK(!GoesOnWithout(100, {}) && !GoesOnWithout(100, {{0, 100.5}}) && GoesOnWithout(100, {{0, 50}, {0, 101}}));
}

// A passer-by walks for a minute, rides for ten seconds and walks for a minute again: three pieces, each when it was recorded. And one
// who walked up to a vehicle and rode in it is not in it when the film begins.
void WhoRodeOnceIsThereBeforeAndAfter() {
  OtherTrack walks = Someone(1, kStreet, false);
  Seen(&walks, 0, 60);
  Seen(&walks, 60, 70, kThatCar, 1, 165);
  Seen(&walks, 70, 130, -1, 0, 170);
  Document doc = Driven(130, 140, {ThatCar(0, 140), walks});
  const int fps = doc.film().fps;
  const auto its = [&]() -> const Item* {
    for (const Item& item : doc.shot().items) {
      if (item.kit == kStreet) return &item;
    }
    return nullptr;
  };
  const Item* item = its();
  CHECK(item && item->walks.size() == 2 && RidesOf(*item).size() == 1);
  if (item && item->walks.size() == 2 && RidesOf(*item).size() == 1) {
    CHECK(item->walks[0].start == 0 && item->walks[1].start == 70 * fps);
    CHECK(std::fabs(TakeSeconds(item->walks[0].take) - 60) < 0.2 && std::fabs(TakeSeconds(item->walks[1].take) - 60) < 0.2);
    CHECK(RidesOf(*item)[0].from == 60 * fps && RidesOf(*item)[0].until == 70 * fps);
  }
  for (const double second : {0.0, 30.0, 65.0, 100.0, 129.0}) CHECK(There(doc, kStreet, second) == 1);

  OtherTrack later = Someone(1, kStreet, false);
  Seen(&later, 40, 50, -1, 0, 140);
  Seen(&later, 50, 60, kThatCar, 1, 155);
  doc = Driven(130, 140, {ThatCar(0, 140), later});
  item = its();
  Riding riding;
  CHECK(item && !RidesAt(doc.shot(), *item, 0, &riding) && !RidesAt(doc.shot(), *item, 49 * fps, &riding) && RidesAt(doc.shot(), *item, 55 * fps, &riding));
}

}  // namespace

int main() {
  WhoVanishedDoesNotRideOn();
  MadeAnewTheyKeepTheSeat();
  WhoWasFoundLateWasNotThere();
  TheRulesAlone();
  WhoRodeOnceIsThereBeforeAndAfter();
  return ::test::Finish("companions_tests");
}
