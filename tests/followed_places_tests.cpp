// Who of those a recording follows gives a place to one much nearer (core/followed_places.h).
#include "core/followed_places.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

// A street with 150 cars that drive 110 to 150 m off for all of it, and 30 that come by, one after the other, each from 200 m to 20 m
// and off again; the recorder has room for 40. Every one of the 30 is followed once it is near, and none of them is given up again.
// Fails when one that comes near has to be at half the distance of the farthest first, or when the farthest goes, near once or not.
void NearOnesAmongManyFar() {
  constexpr size_t kRoom = 40, kFar = 150, kNear = 30;
  struct Car {
    float away = 0;
    bool near_by = false, held = false, came_near = false, let_go = false, missed = false;
  };
  std::vector<Car> cars(kFar + kNear);
  for (int second = 0; second < 300; ++second) {
    for (size_t i = 0; i < cars.size(); ++i) {
      Car& car = cars[i];
      car.near_by = i >= kFar;
      const int on_its_way = second - static_cast<int>(i - kFar) * 6;
      car.away = !car.near_by ? 110.0f + static_cast<float>((i * 37 + static_cast<size_t>(second) * 3) % 40)
                 : on_its_way < 0 || on_its_way > 36 ? 1000.0f : 20.0f + 10.0f * static_cast<float>(std::abs(18 - on_its_way));
      if (car.away > 350) car.held = false;
      car.came_near = car.came_near || (car.held && car.away <= kCameNear);
    }
    std::vector<size_t> order;
    for (size_t i = 0; i < cars.size(); ++i) {
      if (!cars[i].held && cars[i].away <= 250) order.push_back(i);
    }
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return cars[a].away < cars[b].away; });
    for (const size_t i : order) {
      std::vector<HeldPlace> held;
      std::vector<size_t> which;
      for (size_t k = 0; k < cars.size(); ++k) {
        if (!cars[k].held) continue;
        held.push_back({cars[k].away, false, cars[k].came_near});
        which.push_back(k);
      }
      if (held.size() >= kRoom) {
        const int given = VehiclePlaceGiven(held, cars[i].away, false);
        if (given < 0) {
          cars[i].missed = cars[i].missed || cars[i].away < kCameNear - 10;
          continue;
        }
        Car& goes = cars[which[static_cast<size_t>(given)]];
        goes.held = false;
        goes.let_go = goes.let_go || goes.came_near;
      }
      cars[i].held = true;
      cars[i].came_near = cars[i].came_near || cars[i].away <= kCameNear;
    }
  }
  CHECK(std::none_of(cars.begin(), cars.end(), [](const Car& car) { return car.let_go; }));
  CHECK(std::none_of(cars.begin() + kFar, cars.end(), [](const Car& car) { return car.missed; }));
  CHECK(std::all_of(cars.begin() + kFar, cars.end(), [](const Car& car) { return car.came_near; }));
}

// Whose place a vehicle may have. The third of each: it was near once.
void WhoseVehiclesPlace() {
  // One that is near now has that of the farthest who never was; one far off only that of a far one twice as far.
  CHECK(VehiclePlaceGiven({{90, false, true}, {150, false}, {240, true}, {230, false}}, 95, false) == 3);
  CHECK(VehiclePlaceGiven({{90, false, true}, {150, false}}, 95, false) == 1);
  CHECK(VehiclePlaceGiven({{90, false, true}, {240, false}}, 130, false) == -1);
  CHECK(VehiclePlaceGiven({{90, false, true}, {240, false}}, 119, false) == 1);
  // One that was near keeps its place when it is far off by now, but for one that is much nearer.
  CHECK(VehiclePlaceGiven({{240, false, true}, {90, false, true}}, 110, false) == -1);
  CHECK(VehiclePlaceGiven({{240, false, true}, {90, false, true}}, 99, false) == 0);
  CHECK(VehiclePlaceGiven({{60, false, true}, {40, false, true}}, 35, false) == -1);
  // It is near now, whether it was noted already or not.
  CHECK(VehiclePlaceGiven({{100, false}}, 160, true) == -1);
  // The police have the place of any that never was near, however far off they are, and of a near one that is farther off than they.
  CHECK(VehiclePlaceGiven({{60, false, true}, {150, false}}, 240, true) == 1);
  CHECK(VehiclePlaceGiven({{60, false, true}, {95, false, true}}, 90, true) == 1);
  CHECK(VehiclePlaceGiven({{60, false, true}, {95, false, true}}, 120, true) == -1);
  CHECK(VehiclePlaceGiven({{60, true}, {240, true}}, 5, true) == -1);
  CHECK(VehiclePlaceGiven({}, 5, true) == -1);
}

// Forty in a room, from two metres off to `farthest`.
std::vector<HeldPlace> ARoom(float farthest) {
  std::vector<HeldPlace> held;
  for (int i = 0; i < 40; ++i) held.push_back({2 + (farthest - 2) * static_cast<float>(i) / 39, false, false, 60});
  return held;
}

void ANearOneHasAPlaceInACrowd() {
  std::vector<HeldPlace> held = ARoom(27);
  CHECK(PlaceGiven(held, 8) == -1 && PlaceGivenToTheNear(held, 8) == 39);
  // Nobody but the near, and only of one a good deal farther.
  CHECK(PlaceGivenToTheNear(held, 12.5f) == -1 && PlaceGivenToTheNear(ARoom(14), 11) == -1);
  CHECK(PlaceGivenToTheNear(ARoom(15.5f), 11) == -1 && PlaceGivenToTheNear(ARoom(16.5f), 11) == 39);
  // Who stays keeps theirs, and so does who had it for a moment only: the next farthest goes.
  held[39].stays = true;
  held[38].had = 1;
  CHECK(PlaceGivenToTheNear(held, 8) == 37);
  for (HeldPlace& one : held) one.stays = true;
  CHECK(PlaceGivenToTheNear(held, 8) == -1 && PlaceGivenToTheNear({}, 1) == -1);
}

// The street gives its places first: to one of the street and to one of a mission, who has one nearer than the old rules allow as well.
// Fails when only how far off somebody is decides.
void TheStreetGivesItsPlacesFirst() {
  std::vector<HeldPlace> held = ARoom(27);
  CHECK(FootPlaceGiven(held, 8, 1e9, kOfTheStreet) == 39 && FootPlaceGiven(held, 20, 1e9, kOfTheStreet) == -1);
  for (size_t i = 30; i < 40; ++i) held[i].story = kOfAMission;
  CHECK(FootPlaceGiven(held, 8, 1e9, kOfTheStreet) == 29 && FootPlaceGiven(held, 8, 1e9, kOfAMission) == 29);
  // One of a mission who is no nearer than somebody else has the place of the farthest of the street, and nobody's who is nearer than they.
  CHECK(FootPlaceGiven(held, 19, 1e9, kOfAMission) == 29 && FootPlaceGiven(held, 19, 1e9, kOfTheStreet) == -1);
  CHECK(FootPlaceGiven(held, 21, 1e9, kOfAMission) == -1);
  // Not at once again, nor of one who had it for a moment only.
  CHECK(FootPlaceGiven(held, 19, 1, kOfAMission) == -1);
  held[29].had = 1;
  CHECK(FootPlaceGiven(held, 19, 1e9, kOfAMission) == 28);
  held[28].stays = held[27].stays = true;
  CHECK(FootPlaceGiven(held, 19, 1e9, kOfAMission) == -1);
  // Where none of the street can, one of the mission gives theirs.
  for (HeldPlace& one : held) one.story = kOfAMission;
  CHECK(FootPlaceGiven(held, 8, 1e9, kOfTheStreet) == 39 && FootPlaceGiven({}, 8, 1e9, kOfAMission) == -1);
}

// Two who change their distance with each second, one place for them both.
void TwoDoNotChangePlacesForEver() {
  int has = 0, changes = 0;
  double since[2] = {-60, 0}, gave[2] = {-1e9, -1e9};
  for (int second = 0; second < 10; ++second) {
    const float away[2] = {second % 2 ? 8.0f : 22.0f, second % 2 ? 22.0f : 8.0f};
    const int waits = 1 - has;
    if (PlaceGivenToTheNear({{away[has], false, false, second - since[has]}}, away[waits], second - gave[waits]) != 0) continue;
    gave[has] = since[waits] = second;
    has = waits;
    ++changes;
  }
  CHECK(changes == 1);
}

// Noticed fifty metres off, they walk up and stop beside the person, and have no place all that time.
void TheyWaitWhereTheyStand() {
  Waits waits;
  for (int second = 5; second <= 60; ++second) {
    const float at[3] = {std::min(50.0f, 1.4f * static_cast<float>(second - 5)), 2, 20};
    waits.Seen(at, second);
  }
  CHECK(waits.since == 41);   // there after 50 m at 1.4 m a second
  // Who shifts a little has not left, and who goes off again waits anew.
  const float shifted[3] = {50.3f, 2, 20}, off[3] = {52, 2, 20};
  waits.Seen(shifted, 61);
  CHECK(waits.since == 41);
  waits.Seen(off, 62);
  CHECK(waits.since == 62);
}

}  // namespace

int main() {
  NearOnesAmongManyFar();
  WhoseVehiclesPlace();
  ANearOneHasAPlaceInACrowd();
  TheyWaitWhereTheyStand();
  TheStreetGivesItsPlacesFirst();
  TwoDoNotChangePlacesForEver();
  // The farthest goes, for one much nearer only.
  CHECK(PlaceGiven({{100, false}, {240, false}, {30, false}}, 60) == 1);
  CHECK(PlaceGiven({{100, false}, {240, false}, {30, false}}, 119) == 1);
  CHECK(PlaceGiven({{100, false}, {240, false}, {30, false}}, 121) == -1);
  // Close by, half as far is not much.
  CHECK(PlaceGiven({{30, false}}, 12) == -1);
  CHECK(PlaceGiven({{30, false}}, 9) == 0);
  // Who goes with the person keeps theirs, however far.
  CHECK(PlaceGiven({{100, false}, {240, true}}, 40) == 0);
  CHECK(PlaceGiven({{300, true}, {240, true}}, 1) == -1);
  CHECK(PlaceGiven({}, 1) == -1);
  // The one that went does not come back for the other at once.
  CHECK(PlaceGiven({{60, false}}, 240) == -1);
  return test::Finish("followed_places_tests");
}
