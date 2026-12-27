#include "core/lent_car.h"

#include <cmath>

#include "check.h"

using namespace gta6d;

namespace {

LentCar SatIn() {
  LentCar car;
  car.persons_game = car.the_films = car.at_its_wheel = car.held = true;
  return car;
}

void OnlyTheOneTheySitInAndOnlyInTheirOwnGame() {
  CHECK(LendIt(SatIn()));
  LentCar car = SatIn();
  car.persons_game = false;   // the editor is open, or a take is recorded: the recorder lets go of it then
  CHECK(!LendIt(car));
  car = SatIn();
  car.the_films = false;
  CHECK(!LendIt(car));
  car = SatIn();
  car.at_its_wheel = false;
  CHECK(!LendIt(car));
  car = SatIn();
  car.held = false;   // once
  CHECK(!LendIt(car));
}

void NearItsMarkTheDriverKeepsTheSeat() {
  const float mark[3] = {1843.8f, 2.4f, -334.2f};
  const float street[3] = {1796.6f, 2.5f, -332.9f};
  const float town[3] = {1843.8f, 2.4f, -834.2f};
  const float up[3] = {1843.8f, 302.4f, -334.2f};
  const float nowhere[3] = {NAN, 0, 0};
  CHECK(WhereItsDriverGoes(mark, mark) == DriverGoes::WithIt);
  CHECK(WhereItsDriverGoes(street, mark) == DriverGoes::WithIt);
  CHECK(WhereItsDriverGoes(town, mark) == DriverGoes::StaysBehind);
  CHECK(WhereItsDriverGoes(up, mark) == DriverGoes::StaysBehind);
  CHECK(WhereItsDriverGoes(nowhere, mark) == DriverGoes::StaysBehind);
}

void NobodyIsLeftInsideIt() {
  const float mark[3] = {10, 2, 20};
  const VehicleSize size{5, 2};
  const float feet[3] = {10, 3, 20};
  const float nose[3] = {10, 3, 17.4f};
  const float beside[3] = {12, 3, 20};
  const float floor_above[3] = {10, 6, 20};
  const float cellar[3] = {10, 0, 20};
  CHECK(InItsPlace(feet, mark, 0, size));
  CHECK(InItsPlace(nose, mark, 0, size));
  CHECK(!InItsPlace(nose, mark, 1.5708f, size));   // it stands across
  CHECK(InItsPlace(beside, mark, 1.5708f, size));
  CHECK(!InItsPlace(beside, mark, 0, size));
  CHECK(!InItsPlace(floor_above, mark, 0, size));
  CHECK(!InItsPlace(cellar, mark, 0, size));
}

}  // namespace

int main() {
  OnlyTheOneTheySitInAndOnlyInTheirOwnGame();
  NearItsMarkTheDriverKeepsTheSeat();
  NobodyIsLeftInsideIt();
  return test::Finish("lent_car_tests");
}
