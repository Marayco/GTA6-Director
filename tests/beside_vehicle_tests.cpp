#include <cmath>
#include <vector>

#include "check.h"
#include "core/beside_vehicle.h"

using namespace gta6d;

// A body that came to rest on a vehicle goes beside it: core/beside_vehicle.h.

namespace {

std::vector<FlatPoint> Moved(std::vector<FlatPoint> body, const FlatPoint& way) {
  for (FlatPoint& point : body) point = {point[0] + way[0], point[1] + way[1]};
  return body;
}

void TestOnTheBonnet() {
  // A car that points along -z, turned step by step, with somebody across its bonnet, more to its right.
  for (int turn = 0; turn < 12; ++turn) {
    VehicleBox car;
    car.x = 10;
    car.z = -4;
    car.heading = static_cast<float>(turn) * 0.55f;
    car.half_width = 1;
    car.half_length = 2.4f;
    const float s = std::sin(car.heading), c = std::cos(car.heading);
    const auto at = [&](float across, float along) { return FlatPoint{car.x + across * c - along * s, car.z - across * s - along * c}; };
    const FlatPoint back = WithinBox(car, at(0.4f, 1.5f));
    CHECK(std::fabs(back[0] - 0.4f) < 1e-4f && std::fabs(back[1] - 1.5f) < 1e-4f);
    const std::vector<FlatPoint> body = {at(-0.4f, 1.3f), at(0.4f, 1.5f), at(1.3f, 1.6f)};
    CHECK(OverBox(car, body));
    const std::vector<FlatPoint> ways = WaysBeside(car, {}, body, 0.3f);
    CHECK(ways.size() == 4);
    for (const FlatPoint& way : ways) CHECK(!OverBox(car, Moved(body, way), 0.29f));
    // Ahead of it is nearest: 1.4 m.
    CHECK(!ways.empty() && std::fabs(std::hypot(ways[0][0], ways[0][1]) - 1.4f) < 1e-3f);
    // Another car right ahead: past the side.
    VehicleBox next = car;
    next.x = at(0, 5.2f)[0];
    next.z = at(0, 5.2f)[1];
    const std::vector<FlatPoint> left = WaysBeside(car, {next}, body, 0.3f);
    CHECK(left.size() == 3 && std::fabs(std::hypot(left[0][0], left[0][1]) - 1.7f) < 1e-3f);
  }
}

void TestBesideItIsNotOverIt() {
  VehicleBox car;
  car.half_width = 1;
  car.half_length = 2.4f;
  CHECK(!OverBox(car, {{1.1f, 0}, {1.5f, 0.8f}}));
  CHECK(OverBox(car, {{1.1f, 0}, {0.9f, 0.8f}}));
  CHECK(!OverBox(car, {}) && WaysBeside(car, {}, {}, 0.3f).empty());
}

}  // namespace

int main() {
  TestOnTheBonnet();
  TestBesideItIsNotOverIt();
  return test::Finish("beside_vehicle_tests");
}
