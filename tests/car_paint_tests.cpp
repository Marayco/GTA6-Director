#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/car_paint.h"
#include "core/vehicle_kinds.h"
#include "core/vehicle_parts.h"
#include "core/vehicle_shop.h"

using namespace gta6d;

namespace {

void CarsArePaintedAndVersionsAreNot() {
  CHECK(TakesFirstPaint("Vehicles/Super/emerus/Emerus"));
  CHECK(TakesFirstPaint("Vehicles/Coupes & Sedans/drafter/8F Drafter"));
  CHECK(TakesFirstPaint("Vehicles/SUVs & Pickups/bison/Bison"));
  CHECK(TakesFirstPaint("Vehicles/Motorcycles & Bicycles/alvinov1/Alvino V1"));
  CHECK(!TakesFirstPaint("Vehicles/Coupes & Sedans/stanierg2/Stanier G2/Taxi/0x56C55834"));
  CHECK(!TakesFirstPaint("Vehicles/Super/tempesta/Tempesta/Wrapped/0x015C91B5"));
  CHECK(!TakesFirstPaint("Vehicles/Boats/airgator/Airgator"));
  CHECK(!TakesFirstPaint("Vehicles/Vans & Buses/airbus/Airport Bus"));
  CHECK(!TakesFirstPaint(""));
  CHECK(!TakesFirstPaint("Vehicles"));
  CHECK(!TakesFirstPaint("a model of an old film"));
  CHECK(FirstPaint("Vehicles/Boats/airgator/Airgator", 3).empty());
}

// A van that was a taxi has the black coat too: its orange over the game's own pick was beige now and then.
void ATaxiHasItsOwnColours() {
  const std::vector<VehiclePart> taxi = {{0xFDB508CBu, 0x79B22037u}, {0x2F888063u, 0xF3144A03u}}, painted = {{0xFDB508CBu, 0x79B22037u}};
  const std::string van = "Vehicles/Vans & Buses/minivan/Sojourn", version = van + "/Taxi/0x1E3584FF";
  CHECK(ColoursAreItsPaints(van, taxi) && !TakesFirstPaint(van) && CoatOf(taxi, ColoursAreItsPaints(van, taxi)) == kBlackCoat);
  CHECK(!ColoursAreItsPaints(van, painted) && !ColoursAreItsPaints(van, {}));   // any other van is left as the game makes it
  CHECK(!ColoursAreItsPaints(version, taxi) && CoatOf(taxi, ColoursAreItsPaints(version, taxi)) == 0);
  CHECK(ColoursAreItsPaints("Vehicles/Coupes & Sedans/stanierg2/Stanier G2", taxi) && ColoursAreItsPaints("Vehicles/Coupes & Sedans/stanierg2/Stanier G2", painted));
  CHECK(!ColoursAreItsPaints("", taxi) && FirstPaint(van, 3).empty());
}

void EveryRollIsAPaintAndAnInterior() {
  const std::string kit = "Vehicles/Super/emerus/Emerus";
  std::set<uint32_t> bodies;
  for (uint32_t roll = 0; roll < FirstPaints(); ++roll) {
    const std::vector<VehiclePart> look = FirstPaint(kit, roll);
    CHECK(look.size() == 2);
    if (look.size() != 2) return;
    // Slots of a look the film keeps, so the paint is written down and fitted again.
    CHECK(FindLookSlot(look[0].slot) != nullptr);
    CHECK(FindLookSlot(look[1].slot) != nullptr);
    CHECK(look[0].slot != look[1].slot);
    CHECK(look[0].slot == kFirstPaintSlot && look[1].slot == kInteriorSlot);
    CHECK(CoatOf(look, true) == kBlackCoat);
    CHECK(look[0].item != 0 && look[1].item != 0);
    bodies.insert(look[0].item);
  }
  CHECK(bodies.size() == FirstPaints());
  CHECK(!FirstPaint(kit, 0xFFFFFFFFu).empty());
}

constexpr uint32_t kSecond = 0x96853611u;
constexpr uint32_t kThird = 0x5A3D8325u;
constexpr uint32_t kRoof = 0xBC96A7E5u;

void AFirstPaintGoesOverABlackCoat() {
  const std::vector<VehiclePart> painted = {{kFirstPaintSlot, 0x11u}, {kSecond, 0x22u}, {kRoof, 0x33u}};
  CHECK(CoatOf(painted, true) == kBlackCoat);
  CHECK(CoatOf(painted, false) == 0);   // a taxi, a police car: as the game made it
  // One saved with both is painted: the paint was chosen over the factory's.
  const std::vector<VehiclePart> both = {{kFirstPaintSlot, 0x11u}, {kFactoryPaintSlot, 0x44u}};
  CHECK(CoatOf(both, true) == kBlackCoat);
  const std::vector<VehiclePart> factory = {{kFactoryPaintSlot, 0x44u}, {kRoof, 0x33u}};
  CHECK(CoatOf(factory, true) == 0x44u);
  CHECK(CoatOf(factory, false) == 0x44u);
  CHECK(CoatOf({}, true) == 0);
  CHECK(CoatOf({{kRoof, 0x33u}}, true) == 0);
  CHECK(SetByCoat(kFirstPaintSlot) && SetByCoat(kSecond) && SetByCoat(kThird));
  CHECK(!SetByCoat(kFactoryPaintSlot) && !SetByCoat(kRoof) && !SetByCoat(kInteriorSlot));
  // One in place of another, or taken off, is not one for an empty slot; nor is any other part.
  CHECK(PaintOnNone({kFirstPaintSlot, 0, 5}) && PaintOnNone({kSecond, 0, 5}) && PaintOnNone({kThird, 0, 5}));
  CHECK(!PaintOnNone({kFirstPaintSlot, 4, 5}) && !PaintOnNone({kFirstPaintSlot, 4, 0}) && !PaintOnNone({kRoof, 0, 5}));
}

void AChosenPaintTakesTheOthersPlace() {
  const std::vector<VehiclePart> painted = {{kFirstPaintSlot, 0x11u}, {kSecond, 0x22u}, {kThird, 0x23u}, {kRoof, 0x33u}, {kInteriorSlot, 0x55u}};
  // A factory paint sets the three: what was chosen for them before is not put over it again.
  const std::vector<VehiclePart> factory = WithChosenPart(painted, kFactoryPaintSlot, 0x44u);
  CHECK(PartIn(factory, kFactoryPaintSlot) == 0x44u);
  CHECK(PartIn(factory, kFirstPaintSlot) == 0 && PartIn(factory, kSecond) == 0 && PartIn(factory, kThird) == 0);
  CHECK(PartIn(factory, kRoof) == 0x33u && PartIn(factory, kInteriorSlot) == 0x55u);
  // A second paint chosen after it stays with it; a first paint takes its place.
  const std::vector<VehiclePart> striped = WithChosenPart(factory, kSecond, 0x66u);
  CHECK(PartIn(striped, kFactoryPaintSlot) == 0x44u && PartIn(striped, kSecond) == 0x66u);
  const std::vector<VehiclePart> again = WithChosenPart(striped, kFirstPaintSlot, 0x77u);
  CHECK(PartIn(again, kFactoryPaintSlot) == 0 && PartIn(again, kFirstPaintSlot) == 0x77u && PartIn(again, kSecond) == 0x66u);
  // Any other part, or none, changes its own slot alone.
  CHECK(WithChosenPart(painted, kRoof, 0x34u) == WithPart(painted, kRoof, 0x34u));
  CHECK(WithChosenPart(painted, kFactoryPaintSlot, 0) == painted);
  CHECK(WithChosenPart(factory, kFirstPaintSlot, 0) == factory);
}

// Each is a part the game has a name for, so the Vehicle page can say which paint a car has.
void EveryPaintHasAName() {
  std::ifstream file("data/vehicle_parts.txt", std::ios::binary);
  std::stringstream text;
  text << file.rdbuf();
  PartNames names;
  names.Load(text.str());
  if (names.size() == 0) return;   // not run from the project's folder
  for (uint32_t roll = 0; roll < FirstPaints(); ++roll) {
    for (const VehiclePart& part : FirstPaint("Vehicles/Super/emerus/Emerus", roll)) {
      CHECK(names.Find(part.item) != nullptr);
    }
  }
}

}  // namespace

int main() {
  CarsArePaintedAndVersionsAreNot();
  ATaxiHasItsOwnColours();
  EveryRollIsAPaintAndAnInterior();
  AFirstPaintGoesOverABlackCoat();
  AChosenPaintTakesTheOthersPlace();
  EveryPaintHasAName();
  return test::Finish("car_paint_tests");
}
