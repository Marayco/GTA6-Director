#include "core/worn_version.h"

#include "check.h"
#include "core/model_key.h"
#include "core/vehicle_parts.h"
#include "core/vehicle_shop.h"

using namespace gta6d;

namespace {

constexpr uint32_t kSirenSound = 0x6BB95519u, kEmergencyNumber = 0x0DE015EAu, kTaxiNumber = 0x2F888063u, kLightBar = 0x3DF45510u,
                   kInteriorSirens = 0x89FF4ACFu;

const std::vector<VehicleKind>& Kinds() {
  static const std::vector<VehicleKind> kinds = ParseVehicleList(
      "SUVs & Pickups|landstalker2|Landstalker XL|||5.4|2.3\n"
      "SUVs & Pickups|landstalker2|Landstalker XL|Police|0x82D4A58C|5.4|2.3\n"
      "Coupes & Sedans|stanierg2|Stanier|||5.4|2.1\n"
      "Coupes & Sedans|stanierg2|Stanier|Police|0x8BDE041C|5.4|2.1\n"
      "Coupes & Sedans|stanierg2|Stanier|Police 3|0x7F8AE636|5.4|2.1\n"
      "Coupes & Sedans|stanierg2|Stanier|Taxi|0x56C55834|5.4|2.1\n"
      "Coupes & Sedans|asea|Asea|||4.4|1.9\n"
      "Vans & Buses|bus2|Bus|||12|3\n"
      "Vans & Buses|bus2|Bus|Version 2|0x36F0ACD4|12|3\n"
      "Super|tempesta|Tempesta|||4.5|2.3\n"
      "Super|tempesta|Tempesta|Wrapped|0x015C91B5|4.5|2.3\n"
      "Super|tempesta|Tempesta|Police|0xAA5C6802|4.5|2.3\n");
  return kinds;
}

const std::vector<VehiclePart> kPoliceLook = {{kEmergencyNumber, 1}, {kInteriorSirens, 2}, {kSirenSound, 3}};
const std::vector<VehiclePart> kTaxiLook = {{kTaxiNumber, 1}};

uint32_t Of(const char* model, const WornVersion& worn, const std::vector<VehiclePart>& look = {}) {
  return VersionOf(Kinds(), ModelKey(model), worn, look);
}

void TheOneItWasMadeWith() {
  CHECK(Kinds().size() == 12);
  CHECK(HasVersions(Kinds(), ModelKey("stanierg2")) && !HasVersions(Kinds(), ModelKey("asea")) && !HasVersions(Kinds(), 7));
  CHECK(Of("stanierg2", {0x7F8AE636, {}}) == 0x7F8AE636);
  CHECK(Of("bus2", {0x36F0ACD4, {}}) == 0x36F0ACD4 && Of("bus", {0x36F0ACD4, {}}) == 0x36F0ACD4);
  CHECK(Of("tempesta", {0x015C91B5, {}}) == 0x015C91B5);
  // Another model's: the game would strip the car to its default. And one the list has not.
  CHECK(Of("stanierg2", {0x82D4A58C, {0x82D4A58C}}, kPoliceLook) == 0);
  CHECK(Of("stanierg2", {0x12345678, {}}, kPoliceLook) == 0);
}

// The kit's list only counts where the look says so: every plain car has a preset too, of a kit that may have versions.
void WhatTheKitHas() {
  const WornVersion kit{0x12345678, {0x11111111, 0x7F8AE636, 0x8BDE041C, 0x56C55834}};
  CHECK(Of("stanierg2", kit) == 0);
  CHECK(Of("stanierg2", kit, kPoliceLook) == 0x8BDE041C);
  CHECK(Of("stanierg2", {0, {0x7F8AE636}}, kPoliceLook) == 0x7F8AE636);
  CHECK(Of("stanierg2", kit, kTaxiLook) == 0x56C55834);
  CHECK(Of("bus2", {0, {0x36F0ACD4}}, kPoliceLook) == 0);
  CHECK(Of("tempesta", {0, {0x015C91B5}}, kPoliceLook) == 0);
  CHECK(Of("tempesta", {0, {0x015C91B5, 0xAA5C6802}}, kPoliceLook) == 0xAA5C6802);
}

// A police car of a film from before.
void OneTheFilmHasAsPlain() {
  const std::string plain = "Vehicles/SUVs & Pickups/landstalker2/Landstalker XL", police = plain + "/Police/0x82D4A58C";
  CHECK(PoliceVersionOf(Kinds(), plain, kPoliceLook) == police);
  CHECK(PoliceVersionOf(Kinds(), police, kPoliceLook).empty());
  // It is of the same model as before: the one the game has there still, which a take left, is hidden for it all the same.
  CHECK(IsOfModel(plain, ModelKey("landstalker2")) && IsOfModel(police, ModelKey("landstalker2")));
  CHECK(!IsOfModel(police, ModelKey("asea")) && !IsOfModel("", ModelKey("landstalker2")) && !IsOfModel(plain, 0));
  CHECK(PoliceVersionOf(Kinds(), plain, {{kSirenSound, 3}}).empty() && PoliceVersionOf(Kinds(), plain, {{kEmergencyNumber, 3}}).empty());
  CHECK(PoliceVersionOf(Kinds(), "Vehicles/Coupes & Sedans/asea/Asea", kPoliceLook).empty() && PoliceVersionOf(Kinds(), "", kPoliceLook).empty());
  // Its version's light bar goes into the film with it; what it had it keeps, and nothing else comes in.
  const std::vector<VehiclePart> on = {{0xBB45CC6Cu, 9}, {kEmergencyNumber, 1}, {kInteriorSirens, 7}, {kLightBar, 8}, {kSirenSound, 3}};
  const std::vector<VehiclePart> whole = WithEmergencyOf(kPoliceLook, on);
  CHECK(whole.size() == 4 && PartIn(whole, kLightBar) == 8 && PartIn(whole, kInteriorSirens) == 2);
  CHECK(WithEmergencyOf(whole, on) == whole);
  // Its version did not come on, and nothing of it is there: the film keeps it as it is, for the next time it is made.
  CHECK(!IsThePoliceCar(kPoliceLook, kPoliceLook, false) && IsThePoliceCar(kPoliceLook, kPoliceLook, true) && IsThePoliceCar(kPoliceLook, on, false));
}

void ItsPartsComeOneAfterTheOther() {
  VersionComesOn comes;
  CHECK(!comes.waits() && !comes.Waits({1}, 5));
  comes.Begin({1, 2, 3}, 1000);
  CHECK(comes.waits());
  // Nothing has happened yet, for as long as it is loaded. Fails if only standing still is asked for.
  uint64_t now = 1000;
  for (int i = 0; i < 12; ++i) CHECK(comes.Waits({3, 2, 1}, now += 66));
  // What the plain one had goes at once, and what the version has is still loaded. Fails if anything that changes will do.
  for (int i = 0; i < 9; ++i) CHECK(comes.Waits({3}, now += 66));
  CHECK(!comes.came() && comes.Waits({3, 4}, now += 66) && comes.came());
  CHECK(comes.Waits({4, 3}, now += 66) && comes.Waits({3, 4}, now += 66));
  CHECK(!comes.Waits({3, 4}, now += 66) && !comes.waits() && comes.came() && comes.took() == now - 1000);
  // One that brings nothing new, or never comes, holds nothing up for good.
  comes.Begin({1, 2}, 0);
  CHECK(!comes.came() && comes.Waits({1}, 1999) && !comes.Waits({1}, 2000) && !comes.came());
  comes.Begin({1}, 0);
  now = 0;
  uint32_t part = 1;
  while (comes.Waits({++part}, now += 66)) {}
  CHECK(now >= 2000 && now < 2100);
}

}  // namespace

int main() {
  TheOneItWasMadeWith();
  WhatTheKitHas();
  OneTheFilmHasAsPlain();
  ItsPartsComeOneAfterTheOther();
  return test::Finish("worn_version_tests");
}
