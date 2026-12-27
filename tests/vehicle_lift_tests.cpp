// How far a recorded vehicle's origin rests over the ground.

#include "check.h"
#include "core/vehicle_lift.h"

int main() {
  using namespace gta6d;
  // As it was measured: a sports car, a truck and a coach.
  CHECK(LiftOf(0.31f, 0.30f) == 0.31f);
  CHECK(LiftOf(1.15f, 1.19f) == 1.15f);
  CHECK(LiftOf(1.86f, 1.90f) == 1.86f);
  // In the air, on a ramp or afloat as it was seen: its model's.
  CHECK(LiftOf(2.40f, 0.60f) == 0.60f);
  CHECK(LiftOf(2.90f, 1.90f) == 1.90f);
  CHECK(LiftOf(0, 1.90f) == 1.90f);   // nothing under it was found
  // With no model's to compare it with.
  CHECK(LiftOf(1.86f, 0) == 1.86f);
  CHECK(LiftOf(2.90f, 0) == 0 && LiftOf(0.05f, 0) == 0 && LiftOf(0, 0) == 0);
  return test::Finish("vehicle_lift_tests");
}
