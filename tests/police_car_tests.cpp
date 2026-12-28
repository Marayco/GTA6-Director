// Which car nobody sits in is of a recording's scene (core/police_car.h).
#include "core/police_car.h"

#include "check.h"

using namespace gta6d;

int main() {
  CHECK(IsPoliceGroup("Police & Law") && IsPoliceGroup("SWAT & Tactical"));
  CHECK(!IsPoliceGroup("Military & Coast Guard") && !IsPoliceGroup("Gangs") && !IsPoliceGroup(""));

  const float car[3] = {100, 5, 200}, by_it[3] = {104, 5, 203}, across[3] = {100, 5, 216}, on_the_roof[3] = {100, 25, 200};
  CHECK(StandsBy(car, by_it) && !StandsBy(car, across) && !StandsBy(car, on_the_roof));

  CHECK(FollowsLeftCar({30, true, true}, 0));
  CHECK(!FollowsLeftCar({30, false, true}, 0));    // a car somebody left running
  CHECK(!FollowsLeftCar({30, true, false}, 0));    // parked, and police walk past; or the game did not say
  CHECK(!FollowsLeftCar({81, true, true}, 0));
  CHECK(FollowsLeftCar({30, true, true}, kMostLeftCars - 1) && !FollowsLeftCar({30, true, true}, kMostLeftCars));
  return test::Finish("police_car_tests");
}
