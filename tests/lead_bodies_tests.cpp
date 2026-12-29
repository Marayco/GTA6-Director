// The bodies the game makes of a lead nobody plays, one after the other or beside each other (core/lead_bodies.h), and how
// they come into the film.

#include "core/lead_bodies.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recording.h"
#include "core/ride.h"
#include "core/stood_on.h"

using namespace gta6d;

namespace {

constexpr char kJason[] = "player_story000_01";
constexpr char kStreet[] = "a_f_y_aa_hiphop_casual_mixed_mid_00";
constexpr int kOwnCar = 90, kThatCar = 91;   // the person's, and one of the street

// Ticks from `from` up to, not including, `until`, 30 a second.
std::vector<OtherSample> Ticks(double from, double until, float x = 100, int car = -1) {
  std::vector<OtherSample> out;
  for (int i = 0; from + i / 30.0 < until - 1e-9; ++i) {
    OtherSample one;
    one.body.seconds = from + i / 30.0;
    one.body.place = {x, 2, 200};
    one.seated = car >= 0;
    one.car = car;
    one.seat = car >= 0 ? 1 : -1;
    out.push_back(one);
  }
  return out;
}
SeenBody Seen(double from, double until, bool died = false) { return {Ticks(from, until), died}; }
bool Near(double a, double b) { return std::fabs(a - b) < 0.05; }

// One alone is what it was seen to be.
void OneBody() {
  const std::vector<LeadBody> one = BodiesOfALead({Seen(5, 20)}, false);
  CHECK(one.size() == 1 && one[0].goes_on && !one[0].kept && one[0].There(-100) && one[0].There(1000));
  CHECK(BodiesOfALead({}, false).empty() && BodiesOfALead({}, true).empty());
  // Never seen but put away or dead: the same.
  CHECK(BodiesOfALead({SeenBody{}}, false)[0].goes_on);
}

// The game took one away after 2.3 s and made another at 3 s: both are the lead, the first until the second is there.
void OneAfterTheOther() {
  const std::vector<LeadBody> two = BodiesOfALead({Seen(0, 2.3), Seen(3, 60)}, false);
  CHECK(two[0].goes_on && two[1].goes_on);
  CHECK(Near(two[0].until, 3) && two[1].until < 0);
  CHECK(two[0].There(0) && two[0].There(2.9) && !two[0].There(3.01));
  CHECK(!two[1].There(2.9) && two[1].There(3) && two[1].There(500));
  // For half a second of the change both were there.
  const std::vector<LeadBody> change = BodiesOfALead({Seen(9.5, 60), Seen(0, 10)}, false);
  CHECK(change[0].goes_on && change[1].goes_on && Near(change[1].until, 9.5));
  // Three of them, and one of a few ticks, which is nobody.
  const std::vector<LeadBody> four = BodiesOfALead({Seen(0, 20), Seen(20.5, 24), Seen(24.2, 24.5), Seen(25, 40)}, false);
  CHECK(four[0].goes_on && four[1].goes_on && four[3].goes_on && !four[2].goes_on && !four[2].kept);
  CHECK(Near(four[0].until, 20.5) && Near(four[1].until, 25) && four[3].until < 0);
  // One that died lies where it fell, also when the next is there.
  const std::vector<LeadBody> dead = BodiesOfALead({Seen(0, 10, true), Seen(15, 60)}, false);
  CHECK(dead[0].goes_on && dead[0].until < 0 && dead[1].goes_on);
}

// A scene of the game had a second one beside the first for 1.9 s: somebody else, there while they were seen.
void BesideTheOther() {
  const std::vector<LeadBody> two = BodiesOfALead({Seen(40.89, 42.81), Seen(0, 90)}, false);
  CHECK(two[1].goes_on && two[1].until < 0 && two[1].There(41));
  CHECK(!two[0].goes_on && two[0].kept && !two[0].There(40.8) && two[0].There(41) && !two[0].There(43));
  // The same with the first one far off in a vehicle, who is looked at with every third tick.
  SeenBody far_off = Seen(0, 90);
  for (size_t i = 0; i < far_off.up.size(); ++i) {
    if (i % 3 == 0) far_off.up[i / 3] = far_off.up[i];
  }
  far_off.up.resize((far_off.up.size() + 2) / 3);
  const std::vector<LeadBody> seldom = BodiesOfALead({Seen(30, 32), far_off}, false);
  CHECK(!seldom[0].goes_on && seldom[0].kept && seldom[1].goes_on && seldom[1].until < 0);
  // Too short to be anybody.
  const std::vector<LeadBody> flicker = BodiesOfALead({Seen(40, 40.3), Seen(0, 90)}, false);
  CHECK(!flicker[0].goes_on && !flicker[0].kept);
  // The person played that lead: whoever else was there is somebody else, one alone too.
  const std::vector<LeadBody> played = BodiesOfALead({Seen(40.89, 42.81)}, true);
  CHECK(!played[0].goes_on && played[0].kept && !played[0].There(50));
}

OtherTrack Someone(int key, const std::string& kit, const std::string& name) {
  OtherTrack track;
  track.key = key;
  track.kit = kit;
  track.name = name;
  return track;
}
Recording Standing(double seconds) {
  Recording recording;
  recording.seconds = seconds;
  for (const OtherSample& one : Ticks(0, seconds, 100)) recording.body.push_back(one.body);
  return recording;
}

// A hundred of the street are nearer than any of them: the film has every body of the lead, each in its own clothes, and the
// one of a scene too.
void AllOfThemComeIn() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < 100; ++i) {
    tracks.push_back(Someone(i, kStreet, "Passer-by"));
    tracks.back().samples = Ticks(0, 60, 101);
  }
  const std::vector<SeenBody> seen = {Seen(0, 2.3), Seen(3, 60), Seen(40.89, 42.81)};
  const std::vector<LeadBody> bodies = BodiesOfALead(seen, false);
  for (int i = 0; i < 3; ++i) {
    const LeadBody& body = bodies[static_cast<size_t>(i)];
    OtherTrack jason = Someone(200 + i, kJason, "Jason " + std::to_string(i));
    jason.samples = seen[static_cast<size_t>(i)].up;
    for (OtherSample& sample : jason.samples) sample.body.place[0] = 140;
    jason.with = body.goes_on;
    jason.fought = body.kept;
    SetThere(body, 0, &jason);
    jason.dress = {DressPiece{0x600u + static_cast<uint32_t>(i)}};
    tracks.push_back(jason);
  }
  Recording recording = Standing(60);
  recording.others = tracks;
  Document doc(GameFilm());
  AddRecordedWalk(&doc, 0, kStreet, "The person", "", recording, MeasuredGaits());
  int found = 0;
  for (const Item& item : doc.shot().items) {
    if (item.kit != kJason || item.dress.empty()) continue;
    ++found;
    const int which = static_cast<int>(item.dress.front().item) - 0x600;
    const auto there = [&](double second) { return InScene(doc.shot(), item, second * doc.film().fps, doc.film().fps, MeasuredGaits()); };
    CHECK(which != 0 || (there(1) && !there(3.5) && !there(30)));
    CHECK(which != 1 || (!there(1) && there(30) && there(59)));
    CHECK(which != 2 || (!there(38) && there(42) && !there(44) && !there(59)));
  }
  CHECK(found == 3);
}

// The bodies of a lead as tracks, as the plugin makes them (director.cpp OthersOf).
std::vector<OtherTrack> Leads(const std::vector<SeenBody>& seen, bool played = false) {
  const std::vector<LeadBody> bodies = BodiesOfALead(seen, played);
  std::vector<OtherTrack> tracks;
  for (size_t i = 0; i < seen.size(); ++i) {
    OtherTrack track = Someone(200 + static_cast<int>(i), kJason, "Jason " + std::to_string(i));
    for (const OtherSample& sample : seen[i].up) {
      if (bodies[i].There(sample.body.seconds)) track.samples.push_back(sample);
    }
    track.with = bodies[i].goes_on;
    track.fought = bodies[i].kept;
    SetThere(bodies[i], 0, &track);
    tracks.push_back(track);
  }
  return tracks;
}
SeenBody On(double from, double until, int car = -1) { return {Ticks(from, until, 104, car), false}; }

// The person stands there for `seconds`, and a car beside them; and these.
Recording Beside(double seconds, const std::vector<OtherTrack>& leads) {
  Recording recording = Standing(seconds);
  OtherTrack car = Someone(kThatCar, "Vehicles/Sedans/allander/Allander", "Allander");
  car.vehicle = true;
  car.samples = Ticks(0, seconds, 104);
  recording.others = leads;
  recording.others.push_back(car);
  return recording;
}
Recorded Record(Document* doc, const Recording& recording, int again = 0, const char* kit = kStreet) {
  return AddRecordedWalk(doc, again, kit, "The person", "", recording, MeasuredGaits());
}
// How many of the lead are in the picture at a frame, the person's actor among them.
int HowMany(const Document& doc, double frame) {
  const int fps = doc.film().fps;
  return static_cast<int>(std::count_if(doc.shot().items.begin(), doc.shot().items.end(), [&](const Item& item) {
    return item.kit == kJason && InScene(doc.shot(), item, frame, fps, MeasuredGaits());
  }));
}
const Item* Called(const Document& doc, const std::string& name) {
  for (const Item& item : doc.shot().items) {
    if (item.name == name) return &item;
  }
  return nullptr;
}

// The next body of a lead is first seen on a vehicle's seat, or on foot soon after the start: it was not there before that, as
// the first one was. Whoever is alone came with the vehicle.
void TheNextIsNotThereBeforeItsTime() {
  const auto film = [](const std::vector<SeenBody>& seen, double seconds, bool played = false) {
    Document doc(GameFilm());
    Record(&doc, Beside(seconds, Leads(seen, played)));
    return doc;
  };
  for (const int before : {-1, kThatCar}) {   // the first on foot, or on that very seat
    for (const double comes : {5.6, 25.0}) {
      const Document doc = film({On(0, comes > 6 ? 20 : 2.3, before), On(comes, 40, kThatCar)}, 40);
      const int fps = doc.film().fps;
      const Item* next = Called(doc, "Jason 1");
      CHECK(next && next->rides != 0 && next->rides_from == static_cast<int>(std::lround(comes * fps)));
      for (int frame = 0; frame <= 40 * fps; ++frame) CHECK(HowMany(doc, frame) <= 1);
      CHECK(HowMany(doc, fps) == 1 && HowMany(doc, 30 * fps) == 1);
    }
  }
  // The second one of a scene, seen on a seat for 1.9 s: with the first on foot, and with the person the lead themselves.
  const Document scene = film({On(0, 60), On(40.89, 42.81, kThatCar)}, 60);
  const int fps = scene.film().fps;
  CHECK(HowMany(scene, 10 * fps) == 1 && HowMany(scene, 40 * fps) == 1 && HowMany(scene, 42 * fps) == 2 && HowMany(scene, 44 * fps) == 1);
  const Document played = film({On(40.89, 42.81, kThatCar)}, 60, true);
  CHECK(HowMany(played, 0) == 0 && HowMany(played, 40 * fps) == 0 && HowMany(played, 42 * fps) == 1 && HowMany(played, 44 * fps) == 0);
  // Half a second into it, on foot: a moment one alone is drawn back over.
  const Document soon = film({On(0.5, 2.4), On(0, 60)}, 60);
  CHECK(HowMany(soon, 0.3 * fps) == 1 && HowMany(soon, fps) == 2);
  // One alone, found late on the seat, came with the car.
  const Document alone = film({On(3, 20, kThatCar)}, 20);
  CHECK(HowMany(alone, 0) == 1 && Called(alone, "Jason 0") && Called(alone, "Jason 0")->rides_from == 0);
}

// The person walks to a car, drives it from 5.4 s on, and these are with them.
Recorded Drives(Document* doc, const std::vector<OtherTrack>& leads, const Recorded& before = {}) {
  Recording recording;
  recording.seconds = 40;
  recording.car_key = kOwnCar;
  recording.car_from = 5.4;
  for (const OtherSample& one : Ticks(0, 40, 104)) {
    BodySample body = one.body;
    const bool drives = body.seconds > 5.4 - 1e-9;
    body.place[2] -= drives ? static_cast<float>(body.seconds - 5.4) * 5 : 0;
    (drives ? recording.car : recording.body).push_back(body);
  }
  recording.others = leads;
  RecordedDriver driver;
  driver.item = before.driver;
  driver.kit = kStreet;
  driver.name = "The person";
  return AddRecordedDrive(doc, before.item, "Vehicles/Sedans/allander/Allander", "Allander", "", recording, MeasuredGaits(), &driver);
}
// The next body is first seen beside the person in the car they drive.
void TheNextGetsIntoThePersonsCar() {
  Document doc(GameFilm());
  const Recorded made = Drives(&doc, Leads({On(0, 2.3), On(5.6, 40, kOwnCar)}));
  const int fps = doc.film().fps;
  const Item* next = Called(doc, "Jason 1");
  CHECK(next && next->rides == made.item && next->seat == 1 && next->rides_from == static_cast<int>(std::lround(5.6 * fps)));
  for (int frame = 0; frame < 40 * fps; ++frame) {
    const int there = HowMany(doc, frame);
    CHECK(frame > 2.2 * fps && frame < 5.6 * fps ? there <= 1 : there == 1);
  }
}

// Where one goes and the next comes there is one of them in every picture and between two, whatever the ticks: never two, and
// never none. In the film as it is saved too.
void OneInEveryPicture() {
  for (int step = 0; step < 24; ++step) {
    for (const double over : {-0.3, 0.0, 0.4}) {   // seconds between the two, or that both were there
      for (const int seat : {-1, kThatCar}) {
        const double comes = 10 + step * 0.0071;
        Document made(GameFilm());
        Record(&made, Beside(20, Leads({On(step % 2 == 0 ? 0.31 : 1.213, comes + over), On(comes, 20, seat)})));
        Film film;
        std::string error;
        CHECK(FilmFromText(FilmToText(made.film()), &film, &error));
        const Document saved(film);
        for (const Document* doc : std::vector<const Document*>{&made, &saved}) {
          const int fps = doc->film().fps;
          int none = 0, two = 0;
          for (double frame = 9 * fps; frame < 12 * fps; frame += 0.25) {
            none += HowMany(*doc, frame) == 0 ? 1 : 0;
            two += HowMany(*doc, frame) > 1 ? 1 : 0;
          }
          CHECK(none == 0);
          CHECK(two == 0);
        }
      }
    }
  }
}

// A second recording in place of the first: no body of a lead stays from the first beside those of the second. One the person
// gave something to do stays, and so do they all where the second has nobody of that lead.
void NobodyIsLeftOfTheOneBefore() {
  const std::vector<SeenBody> two = {On(0, 20), On(25, 60)}, one = {On(0, 60)};
  const auto most = [](const Document& doc) {
    int most = 0;
    for (int second = 0; second < 60; ++second) most = std::max(most, HowMany(doc, second * doc.film().fps));
    return most;
  };
  const auto leads = [](const Document& doc) {
    return std::count_if(doc.shot().items.begin(), doc.shot().items.end(), [](const Item& item) { return item.kit == kJason; });
  };
  Document doc(GameFilm());
  const int you = Record(&doc, Beside(60, Leads(two))).item;
  CHECK(leads(doc) == 2 && most(doc) == 1);
  CHECK(Record(&doc, Beside(60, Leads(one)), you).item == you);
  CHECK(leads(doc) == 1);
  for (int second = 0; second < 60; ++second) CHECK(HowMany(doc, second * doc.film().fps) == 1);
  CHECK(doc.Undo() && leads(doc) == 2 && most(doc) == 1);
  // The other way round, and two again.
  CHECK(doc.Redo() && Record(&doc, Beside(60, Leads(two)), you).item == you && leads(doc) == 2 && most(doc) == 1);
  Record(&doc, Beside(60, Leads(two)), you);
  CHECK(leads(doc) == 2 && most(doc) == 1);
  // In a car that is driven again.
  Document car(GameFilm());
  const Recorded before = Drives(&car, Leads({On(0, 20), On(25, 40)}));
  CHECK(leads(car) == 2);
  Drives(&car, Leads({On(0, 40)}), before);
  CHECK(leads(car) == 1 && HowMany(car, 30 * car.film().fps) == 1);
  // Nobody of them is in the next one.
  Record(&doc, Beside(60, {}), you);
  CHECK(leads(doc) == 2);

  // The person plays that lead: the second one of the scene before goes, also when there was nobody else around this time.
  Document played(GameFilm());
  const int jason = Record(&played, Beside(60, Leads({On(40.89, 42.81)}, true)), 0, kJason).item;
  CHECK(leads(played) == 2);
  Document around = played;
  Record(&around, Beside(60, {}), jason, kJason);
  CHECK(leads(around) == 1);
  Record(&played, Standing(60), jason, kJason);
  CHECK(leads(played) == 1 && Called(played, "The person"));

  // One who performs by now is the person's.
  Document given(GameFilm());
  const int person = Record(&given, Beside(60, Leads(two))).item;
  const Item* second = Called(given, "Jason 1");
  CHECK(second);
  if (!second) return;
  const int kept = second->id;
  given.EditItem(kept, "test")->clips.push_back({});
  Record(&given, Beside(60, Leads(one)), person);
  CHECK(leads(given) == 2 && Called(given, "Jason 1") && Called(given, "Jason 1")->id == kept);
}

// The first body sat in a vehicle that goes on without it: it is out of the seat when the next body is there, not at the
// film's end.
void TheSeatIsFreeForTheNext() {
  OtherTrack car = Someone(kThatCar, "Vehicles/Sedans/allander/Allander", "Allander");
  car.vehicle = true;
  car.samples = Ticks(0, 20, 104);
  for (OtherSample& one : car.samples) one.seated = false;
  OtherTrack first = Someone(1, kJason, "Jason"), second = Someone(2, kJason, "Jason 2");
  first.samples = Ticks(0, 5, 104, kThatCar);
  second.samples = Ticks(6, 20, 110);
  first.with = second.with = true;
  first.until = 6;
  Recording recording = Standing(20);
  recording.others = {car, first, second};
  Document doc(GameFilm());
  AddRecordedWalk(&doc, 0, kStreet, "The person", "", recording, MeasuredGaits());
  int rode = 0;
  for (const Item& item : doc.shot().items) {
    if (item.name != "Jason") continue;
    const std::vector<Ride> rides = RidesOf(item);
    CHECK(rides.size() == 1);
    if (rides.empty()) continue;
    ++rode;
    CHECK(rides[0].until == 6 * doc.film().fps);
  }
  CHECK(rode == 1);
}

// Who is there no more from a second on does not stand on after it, though nobody of the street would be in their way.
void WhoIsGoneDoesNotStandOn() {
  for (const bool gone : {false, true}) {
    std::vector<OtherTrack> tracks = {Someone(1, kJason, "Jason")};
    tracks[0].samples = Ticks(10, 15, 140);
    if (gone) tracks[0].until = 15;
    std::vector<BodySample> path;
    for (const OtherSample& one : Ticks(0, 40, 100)) path.push_back(one.body);
    std::vector<KeptOther> kept = KeptOthers(tracks, path);
    CHECK(kept.size() == 1);
    if (kept.empty()) continue;
    PeopleStandOn(&kept, tracks, path, path, 40, {});
    CHECK((kept[0].way.parts.back().samples.back().seconds > 20) == !gone);
  }
}

}  // namespace

int main() {
  OneBody();
  OneAfterTheOther();
  BesideTheOther();
  AllOfThemComeIn();
  TheSeatIsFreeForTheNext();
  TheNextIsNotThereBeforeItsTime();
  TheNextGetsIntoThePersonsCar();
  OneInEveryPicture();
  NobodyIsLeftOfTheOneBefore();
  WhoIsGoneDoesNotStandOn();
  return test::Finish("lead_bodies_tests");
}
