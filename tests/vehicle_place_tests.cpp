// Where somebody sat on a vehicle, for a seat the game does not take them onto (core/vehicle_place.h).

#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/game_walk.h"
#include "core/recording.h"
#include "core/ride.h"
#include "core/seat_watch.h"
#include "core/vehicle_place.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr char kCaracara[] = "Vehicles/SUVs & Pickups/caracara4x4/Caracara 4x4";
constexpr float kPi = 3.14159265f;

const Item* Find(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

bool Near(const VehiclePlace& a, const VehiclePlace& b, float metres = 0.02f) {
  return std::hypot(a.across - b.across, a.along - b.along, a.up - b.up) <= metres && std::fabs(std::remainder(a.turn - b.turn, 2 * kPi)) <= 0.02f;
}

BodySample At(double seconds, float x, float y, float z, float heading) {
  BodySample sample;
  sample.seconds = seconds;
  sample.place = {x, y, z};
  sample.heading = heading;
  return sample;
}

void TestAPlaceIsInTheVehiclesAxes() {
  const float ground[3] = {100, 20, -50}, level[3] = {0, 0, 0};
  // Its nose points along -z: ahead of it is less z, to its right more x.
  CHECK(Near(PlaceOnVehicle(ground, level, {101, 20.3f, -52}, 0.5f), {1, 2, 0.3f, 0.5f}));
  // Turned a quarter to the left it points along -x.
  const float left[3] = {0, 0, kPi / 2};
  CHECK(Near(PlaceOnVehicle(ground, left, {98, 20.3f, -51}, kPi / 2 + 0.5f), {1, 2, 0.3f, 0.5f}));
  // On a slope the place is the same: the middle of the body is that far ahead along the floor, and as high over it.
  const float up = 0.3f, uphill[3] = {up, 0, 0};
  const float over = 0.3f + 1.0f - kOriginOverGround;
  const WalkPoint feet{101, 20 + kOriginOverGround + 2 * std::sin(up) + over * std::cos(up) - 1.0f, -50 - 2 * std::cos(up) + over * std::sin(up)};
  CHECK(Near(PlaceOnVehicle(ground, uphill, feet, 0), {1, 2, 0.3f, 0}));
}

// And back: whoever is put there is where they are fastened then.
void TestAPlaceOnItInTheFilmsAxes() {
  const float car[3] = {100, 20, -50}, left[3] = {0, 0, kPi / 2};
  const std::array<float, 3> beside = OutOfVehicle(car, left, {1, 2, 0.3f});
  CHECK(std::hypot(beside[0] - 98, beside[1] - 20.3f, beside[2] + 51) <= 1e-4f);
  for (const float up : {-0.4f, 0.0f, 0.3f}) {
    for (const float lean : {-0.5f, 0.0f, 0.2f}) {
      const float turn[3] = {up, lean, 2.1f};
      const std::array<float, 3> within = {-0.5f, -1.7f, 0.9f}, there = OutOfVehicle(car, turn, within);
      const std::array<float, 3> again = WithinVehicle(car, turn, there.data());
      CHECK(std::hypot(again[0] - within[0], again[1] - within[1], again[2] - within[2]) <= 1e-4f);
    }
  }
}

void TestWhereTheyAreAsItStands() {
  std::vector<VehicleLook> looks;
  for (int i = 0; i <= 200; ++i) {
    VehicleLook look;
    look.speed = 0.2f * static_cast<float>(i);   // up to 40 m/s
    look.at = {0.01f * static_cast<float>(i % 3 - 1), -2.15f - 0.043f * look.speed, -0.42f, kPi - 0.01f * static_cast<float>(i % 3)};
    looks.push_back(look);
  }
  // Two in which they were thrown off, and it back again.
  looks[60].at = {3, 5, 1, 0};
  looks[61].at = {3, 5, 1, 0};
  VehiclePlace at;
  float late = 0;
  CHECK(PlaceAtAStand(looks, &at, &late));
  CHECK(Near(at, {0, -2.15f, -0.42f, kPi - 0.01f}, 0.03f));
  CHECK(std::fabs(late - 0.043f) < 0.003f);
  // One who is never late, and one look alone.
  for (VehicleLook& look : looks) look.at.along = -2.15f;
  CHECK(PlaceAtAStand(looks, &at, &late) && std::fabs(at.along + 2.15f) < 0.01f && late < 0.002f);
  CHECK(PlaceAtAStand({looks[5]}, &at, &late) && std::fabs(at.along + 2.15f) < 0.01f && late == 0);
  CHECK(!PlaceAtAStand({}, &at, &late));
}

// A recorded drive of a pickup that somebody gets onto the bed of, as films from before 0.3.0 have it: on foot up to the frame
// they are on seat 6 from.
Shot OldFilm(const VehiclePlace& sits, const char* kit = kCaracara) {
  Shot shot;
  Item car;
  car.id = 1;
  car.kind = ItemKind::Vehicle;
  car.kit = kit;
  Drive drive;
  drive.name = "Recording 1";
  std::vector<BodySample> samples;
  for (int i = 0; i <= 300; ++i) samples.push_back(At(i / 30.0, 200, 5, -10.0f - 0.3f * static_cast<float>(std::max(0, i - 150)), 0));
  drive.take = KeysOfBody(samples);
  car.drives.push_back(drive);
  shot.items.push_back(car);
  Item who;
  who.id = 2;
  who.stands_in = true;
  who.rides = 1;
  who.seat = 6;
  who.rides_from = 120;
  Walk walk;
  walk.name = "Recording 1";
  samples.clear();
  for (int i = 0; i <= 60; ++i) {
    const float left = static_cast<float>(60 - i) / 60;
    samples.push_back(At(i / 30.0, 200 + sits.across - 4 * left, 5 + sits.up, -10 - sits.along, sits.turn));
  }
  walk.take = KeysOfBody(samples);
  who.walks.push_back(walk);
  shot.items.push_back(who);
  return shot;
}

void TestAnOldFilmTellsWhereTheySat() {
  const VehiclePlace sits{-0.4f, -1.5f, 0.2f, -3.0f};
  Shot shot = OldFilm(sits);
  VehiclePlace at;
  CHECK(SeatPlaceOf(shot, shot.items[0], 6, 60, &at) && Near(at, sits));
  CHECK(!SeatPlaceOf(shot, shot.items[0], 5, 60, &at));
  // As they leave the seat, when nothing tells how they got there.
  shot = OldFilm(sits);
  shot.items[1].rides_from = 0;
  shot.items[1].rides_until = 180;
  Walk& walk = shot.items[1].walks[0];
  walk.start = 180;
  std::vector<BodySample> samples = {At(0, 200 + sits.across, 5 + sits.up, -10 - sits.along, sits.turn), At(1, 203, 5, -10, 0)};
  walk.take = KeysOfBody(samples);
  CHECK(SeatPlaceOf(shot, shot.items[0], 6, 60, &at) && Near(at, sits));
  // From one of its kind.
  Item other = shot.items[0];
  other.id = 3;
  shot.items.push_back(other);
  CHECK(SeatPlaceOf(shot, shot.items[2], 6, 60, &at) && Near(at, sits));
  // What the film says of the seat itself goes before all that.
  shot.items[0].seat_places.push_back({6, {-0.45f, -1.6f, 0.25f, 3.1f}});
  CHECK(SeatPlaceOf(shot, shot.items[0], 6, 60, &at) && Near(at, {-0.45f, -1.6f, 0.25f, 3.1f}));
}

// A walk that ends far from the vehicle, as before a cut, tells nothing; a few places are known all the same.
void TestAWalkThatEndsElsewhereTellsNothing() {
  VehiclePlace at;
  const Shot far_off = OldFilm({40, 12, 0, 0}, "Vehicles/SUVs & Pickups/bison/Bison");
  CHECK(!SeatPlaceOf(far_off, far_off.items[0], 6, 60, &at));
  const Shot over_it = OldFilm({0, 0, 6, 0}, "Vehicles/SUVs & Pickups/bison/Bison");
  CHECK(!SeatPlaceOf(over_it, over_it.items[0], 6, 60, &at));
  const Shot caracara = OldFilm({40, 12, 0, 0});
  CHECK(SeatPlaceOf(caracara, caracara.items[0], 6, 60, &at));
  CHECK(at.along < -1 && at.along > -2.5f && std::fabs(at.across) < 1 && std::fabs(at.turn) > 3);
}

// A new recording keeps where everybody sat: the person in the bed of the one that somebody else drove, and a passenger beside.
void TestARecordingKeepsWhereTheySat() {
  constexpr double kClock = 500;   // the recorder's, as it begins
  const auto way = [](double t) { return std::array<float, 2>{static_cast<float>(3 * t), static_cast<float>(-8 * t)}; };
  const float heading = std::atan2(-3.0f, 8.0f);   // the way it goes
  const auto on_it = [&](double t, const VehiclePlace& at) {
    const float s = std::sin(heading), c = std::cos(heading);
    const std::array<float, 2> car = way(t);
    return At(t, car[0] + at.across * c - at.along * s, 5 + at.up, car[1] - at.across * s - at.along * c, heading + at.turn);
  };
  const VehiclePlace bed{-0.5f, -1.6f, 0.25f, 3.0f}, beside{0.45f, 0.3f, -0.1f, 0};
  Recording recording;
  recording.seconds = 8;
  recording.seats_known = true;
  recording.car_key = 7;
  OtherTrack friend_of_theirs;
  friend_of_theirs.kit = "cs_dave";
  friend_of_theirs.name = "Dave";
  friend_of_theirs.key = 3;
  friend_of_theirs.with = true;
  for (int i = 0; i <= 240; ++i) {
    const double t = i / 30.0;
    recording.car.push_back(At(kClock + t, way(t)[0], 5, way(t)[1], heading));
    BodySample feet = on_it(t, bed);
    recording.seats.push_back({kClock + t, -1, 6, false, true, feet.place, feet.heading});
    OtherSample sample;
    sample.body = on_it(t, beside);
    sample.seated = true;
    sample.car = 7;
    sample.seat = 1;
    friend_of_theirs.samples.push_back(sample);
  }
  recording.others.push_back(friend_of_theirs);
  Film film;
  film.fps = 60;
  film.shots.emplace_back();
  Document doc(film);
  RecordedDriver you;
  you.kit = "player_story000_00";
  const Recorded made = AddRecordedDrive(&doc, 0, kCaracara, "Caracara 4x4", "", recording, MeasuredGaits(), &you);
  const Item* car = Find(doc, made.item);
  CHECK(car && car->seat_places.size() == 2);
  VehiclePlace at;
  CHECK(car && SeatPlaceOf(doc.shot(), *car, 6, 60, &at) && Near(at, bed));
  CHECK(car && SeatPlaceOf(doc.shot(), *car, 1, 60, &at) && Near(at, beside));
  const Item* who = Find(doc, made.driver);
  CHECK(who && who->rides == made.item && who->seat == 6 && RideIsRecorded(doc.shot(), *who, RidesOf(*who).front()));
  // Again into the same vehicle: the new one counts, and the film has each seat once.
  for (RecordedSeat& seat : recording.seats) seat.place[1] += 0.1f;
  const Recorded again = AddRecordedDrive(&doc, made.item, kCaracara, "Caracara 4x4", "", recording, MeasuredGaits(), &you);
  car = Find(doc, again.item);
  CHECK(car && car->seat_places.size() == 2 && SeatPlaceOf(doc.shot(), *car, 6, 60, &at) && Near(at, {bed.across, bed.along, bed.up + 0.1f, bed.turn}));
  // A step back takes them with it.
  CHECK(doc.Undo() && doc.Undo() && doc.shot().items.empty());
  // One who drives alone leaves nothing, nor does a seat whose place was not read.
  for (RecordedSeat& seat : recording.seats) seat.seat = 0;
  recording.others.clear();
  const Recorded alone = AddRecordedDrive(&doc, 0, kCaracara, "Caracara 4x4", "", recording, MeasuredGaits(), &you);
  car = Find(doc, alone.item);
  CHECK(car && car->seat_places.empty());
  for (RecordedSeat& seat : recording.seats) seat.seat = 6, seat.placed = false;
  const Recorded unread = AddRecordedDrive(&doc, 0, kCaracara, "Caracara 4x4", "", recording, MeasuredGaits(), &you);
  car = Find(doc, unread.item);
  CHECK(car && car->seat_places.empty());
}

void TestAFilmKeepsThem() {
  Film film;
  film.shots.emplace_back();
  Item car;
  car.id = 1;
  car.kind = ItemKind::Vehicle;
  car.kit = kCaracara;
  film.shots[0].items.push_back(car);
  // A film without any is written as before.
  const std::string before = FilmToText(film);
  CHECK(before.find("seat_places") == std::string::npos);
  std::string why;
  CHECK(FilmFromText(before, &film, &why));
  film.shots[0].items[0].seat_places = {{1, {0.45f, 0.3f, -0.1f, 0}}, {6, {-0.49f, -1.66f, 0.28f, 3.13f}}};
  const std::string text = FilmToText(film);
  Film read;
  CHECK(FilmFromText(text, &read, &why));
  CHECK(FilmToText(read) == text);
  const std::vector<SeatPlace>& places = read.shots[0].items[0].seat_places;
  CHECK(places.size() == 2 && places[1].seat == 6 && Near(places[1].at, {-0.49f, -1.66f, 0.28f, 3.13f}, 0.0001f));
  // What nobody can sit on is left out: the wheel, a seat there is not, no numbers, too few, one twice.
  const size_t at = text.find("\"seat_places\": ") + 15;
  size_t end = at;
  for (int open = 0; end < text.size();) {
    open += text[end] == '[' ? 1 : text[end] == ']' ? -1 : 0;
    ++end;
    if (open == 0) break;
  }
  const std::string bad = "[[0, 1, 1, 1, 1], [8, 1, 1, 1, 1], [3, \"a\", 1, 1, 1], [2, 1, 1], 5, [4, 1, 1, 1, 1000], [5, 1, 2, 0, 1], [5, 2, 2, 0, 1]]";
  CHECK(FilmFromText(text.substr(0, at) + bad + text.substr(end), &read, &why));
  CHECK(read.shots[0].items[0].seat_places.size() == 1 && Near(read.shots[0].items[0].seat_places[0].at, {1, 2, 0, 1}));
}

}  // namespace

int main() {
  TestAPlaceIsInTheVehiclesAxes();
  TestAPlaceOnItInTheFilmsAxes();
  TestWhereTheyAreAsItStands();
  TestAnOldFilmTellsWhereTheySat();
  TestAWalkThatEndsElsewhereTellsNothing();
  TestARecordingKeepsWhereTheySat();
  TestAFilmKeepsThem();
  return test::Finish("vehicle_place_tests");
}
