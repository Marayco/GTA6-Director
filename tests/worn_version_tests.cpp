#include "core/worn_version.h"

#include "check.h"
#include "core/model_key.h"
#include "core/vehicle_parts.h"
#include "core/vehicle_shop.h"

using namespace gta6d;

namespace {

constexpr uint32_t kSirenSound = 0x6BB95519u, kEmergencyNumber = 0x0DE015EAu, kTaxiNumber = 0x2F888063u, kLightBar = 0x3DF45510u,
                   kInteriorSirens = 0x89FF4ACFu, kOuterSirens = 0x290F4879u;

const std::vector<VehicleKind>& Kinds() {
  static const std::vector<VehicleKind> kinds = ParseVehicleList(
      "SUVs & Pickups|landstalker2|Landstalker XL|||5.4|2.3\n"
      "SUVs & Pickups|landstalker2|Landstalker XL|Police|0x82D4A58C|5.4|2.3\n"
      "SUVs & Pickups|montagne|Montagne|||5.5|2.4\n"
      "SUVs & Pickups|montagne|Montagne|Police|0x38332F67|5.5|2.4\n"
      "SUVs & Pickups|montagne|Montagne|Police 4|0xB6213FB3|5.5|2.4\n"
      "Coupes & Sedans|stanierg2|Stanier|||5.4|2.1\n"
      "Coupes & Sedans|stanierg2|Stanier|Police|0x8BDE041C|5.4|2.1\n"
      "Coupes & Sedans|stanierg2|Stanier|Police 3|0x7F8AE636|5.4|2.1\n"
      "Coupes & Sedans|stanierg2|Stanier|Taxi|0x56C55834|5.4|2.1\n"
      "Coupes & Sedans|stanierg2|Stanier|Taxi 2|0x9B0D3072|5.4|2.1\n"
      "Coupes & Sedans|asea|Asea|||4.4|1.9\n"
      "Vans & Buses|bus2|Bus|||12|3\n"
      "Vans & Buses|bus2|Bus|Version 2|0x36F0ACD4|12|3\n"
      "Vans & Buses|minivan|Sojourn|||5.2|2.4\n"
      "Vans & Buses|minivan|Sojourn|Taxi|0x1E3584FF|5.2|2.4\n"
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
  CHECK(Kinds().size() == 18);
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
  CHECK(IsThePoliceCar(kPoliceLook, kPoliceLook, false, true) == PoliceCar::No && IsThePoliceCar(kPoliceLook, on, false, true) == PoliceCar::Yes);
  // Something of it came, but no light bar: that may come yet. Fails if the film is told with the first part.
  CHECK(IsThePoliceCar(kPoliceLook, kPoliceLook, true, false) == PoliceCar::NotYet && IsThePoliceCar(kPoliceLook, kPoliceLook, true, true) == PoliceCar::Yes);
  CHECK(IsThePoliceCar(kPoliceLook, on, true, false) == PoliceCar::NotYet && IsThePoliceCar(kPoliceLook, kPoliceLook, false, false) == PoliceCar::NotYet);
  // Its outer lights are on it before the light bar. Fails if any part it gained ends the wait: the film has no light bar then.
  const std::vector<VehiclePart> lights = WithPart(kPoliceLook, kOuterSirens, 6), all = WithPart(lights, kLightBar, 8);
  CHECK(IsThePoliceCar(kPoliceLook, lights, true, false) == PoliceCar::NotYet);
  CHECK(IsThePoliceCar(kPoliceLook, all, true, true) == PoliceCar::Yes);
  CHECK(PartIn(WithEmergencyOf(kPoliceLook, all), kOuterSirens) == 6 && PartIn(WithEmergencyOf(kPoliceLook, all), kLightBar) == 8);
  // A legacy marked Montagne saved under the slicktop preset (0xB6213FB3) upgrades to the marked lightbar preset,
  // while a genuine slicktop (no bull bars, searchlight, or outer sirens) stays 0xB6213FB3.
  const std::string m_slick = "Vehicles/SUVs & Pickups/montagne/Montagne/Police/0xB6213FB3";
  const std::string m_bar = "Vehicles/SUVs & Pickups/montagne/Montagne/Police/0x38332F67";
  CHECK(PoliceVersionOf(Kinds(), m_slick, kPoliceLook).empty());
  CHECK(PoliceVersionOf(Kinds(), m_slick, WithPart(kPoliceLook, 0x7057084Cu, 0xEB30AAFBu)) == m_bar);
  CHECK(PoliceVersionOf(Kinds(), m_bar, WithPart(kPoliceLook, 0x7057084Cu, 0xEB30AAFBu)).empty());
  // Existing films recorded before Roof Light Bar / Emergency Lights were tracked do not strip the preset's roofbar.
  const std::vector<VehiclePart> with_bar = WithPart(WithPart(kPoliceLook, 0x3B15E7E2u, 0xB7EC0DD7u), 0x2964C66Au, 0x5603AC09u);
  CHECK(ChangesFor(0x38332F67u, kPoliceLook, with_bar).empty());
  // Once a film tracks any of the new roof-siren slots, explicit removal of another is honored.
  const std::vector<VehiclePart> no_bar = WithPart(kPoliceLook, 0x2964C66Au, 0x5603AC09u);
  const std::vector<PartChange> stripped = ChangesFor(0x38332F67u, no_bar, with_bar);
  CHECK(stripped.size() == 1 && stripped[0].slot == 0x3B15E7E2u && stripped[0].remove == 0xB7EC0DD7u && stripped[0].fit == 0);
}

using Items = std::vector<uint32_t>;
bool Waits(VersionComesOn* comes, const Items& on, uint64_t now) { return comes->Waits(&on, now); }
void Begin(VersionComesOn* comes, const Items& had, uint64_t now) { comes->Begin(&had, now); }

void ItsPartsComeOneAfterTheOther() {
  VersionComesOn comes;
  CHECK(!comes.waits() && !Waits(&comes, {1}, 5) && comes.Whole(5) && !comes.MayComeYet(5));   // made in none
  Begin(&comes, {1, 2, 3}, 1000);
  CHECK(comes.waits() && !comes.Whole(5000));
  // Nothing has happened yet, for as long as it is loaded. Fails if only standing still is asked for.
  uint64_t now = 1000;
  for (int i = 0; i < 12; ++i) CHECK(Waits(&comes, {3, 2, 1}, now += 66));
  // What the plain one had goes at once, and what the version has is still loaded. Fails if anything that changes will do.
  for (int i = 0; i < 9; ++i) CHECK(Waits(&comes, {3}, now += 66));
  CHECK(!comes.came() && Waits(&comes, {3, 4}, now += 66) && comes.came());
  const uint64_t came = now;
  while (Waits(&comes, {4, 3}, now += 66)) CHECK(now - came < VersionComesOn::kQuiet);
  CHECK(!comes.waits() && comes.came() && comes.took() == now - 1000 && now - came < VersionComesOn::kQuiet + 66 && !comes.MayComeYet(now));
  // One that brings nothing new, or never comes, holds nothing up for good.
  Begin(&comes, {1, 2}, 0);
  now = 0;
  while (Waits(&comes, {1}, now += 66)) {}
  CHECK(!comes.came() && now >= 2000 && now < 2100 && comes.Whole(now));
  Begin(&comes, {1}, 0);
  now = 0;
  uint32_t part = 1;
  while (Waits(&comes, {++part}, now += 66)) {}
  CHECK(now >= 2000 && now < 2100);
}

// At 144 frames a second the looks are 28 ms apart: the siren's sound comes after 100 ms, the light bar after 500.
void TheLightBarComesLater() {
  const auto on_at = [](uint64_t ms, uint64_t bar) { return ms < 100 ? Items{1, 2} : ms < bar ? Items{1, 2, 7} : Items{1, 2, 7, 8}; };
  VersionComesOn comes;
  Begin(&comes, {1, 2}, 0);
  uint64_t now = 70;
  Items on;
  while (on = on_at(now, 500), Waits(&comes, on, now)) now += 28;
  CHECK(comes.came() && on == (Items{1, 2, 7, 8}) && now < 1100);
  // Later than that it is not waited for, but the vehicle is not whole until the two seconds are over.
  Begin(&comes, {1, 2}, 0);
  now = 70;
  while (on = on_at(now, 1500), Waits(&comes, on, now)) now += 28;
  CHECK(on.size() == 3 && !comes.Whole(now) && !comes.Whole(1999) && comes.Whole(2000));
}

// Fails if the clock alone counts: the game stood for as long while it read the place in.
void AStandingGameIsNotWaitedOut() {
  VersionComesOn comes;
  Begin(&comes, {1}, 0);
  CHECK(Waits(&comes, {1}, 2500) && Waits(&comes, {1}, 2530) && Waits(&comes, {1, 5}, 2560) && comes.came());
  // It has an end all the same.
  Begin(&comes, {1}, 0);
  uint64_t now = 0;
  while (Waits(&comes, {1}, now += 700)) {}
  CHECK(now >= VersionComesOn::kInAll && now < VersionComesOn::kInAll + 700);
}

// The game did not say what was on it: fails if all it had counts as its version's.
void WhatItHadIsNotKnown() {
  VersionComesOn comes;
  comes.Begin(nullptr, 0);
  uint64_t now = 0;
  CHECK(comes.Waits(nullptr, now += 66));
  for (int i = 0; i < 10; ++i) CHECK(Waits(&comes, {1, 2, 3}, now += 66));
  CHECK(!comes.came() && comes.Waits(nullptr, now += 66) && !comes.came());
  CHECK(Waits(&comes, {1, 2, 3, 9}, now += 66) && comes.came());
}

// Fails if one that brought nothing in time is learnt bare, or looked for without end.
void OneThatComesLate() {
  VersionComesOn comes;
  Begin(&comes, {1, 2}, 0);
  uint64_t now = 0;
  while (Waits(&comes, {1}, now += 66)) {}
  CHECK(comes.MayComeYet(now) && !comes.Late({1}, 5000) && !comes.waits() && comes.MayComeYet(5000));
  CHECK(comes.Late({1, 7}, 6000) && comes.waits() && comes.came() && !comes.MayComeYet(6000) && !comes.Whole(6000));
  now = 6000;
  while (Waits(&comes, now < 6300 ? Items{1, 7} : Items{1, 7, 8}, now += 66)) {}
  CHECK(now >= 6800 && now < 7000 && !comes.Whole(now) && comes.Whole(8000));
  Begin(&comes, {1, 2}, 0);
  now = 0;
  while (Waits(&comes, {1}, now += 66)) {}
  CHECK(comes.MayComeYet(19999) && !comes.MayComeYet(20000) && !comes.Late({7}, 20000) && !comes.came() && comes.Whole(20000));
}

// The two taxis with changing pictures on the roof. Fails if a livery or a roof goes on or off one of them.
void ATaxiKeepsItsLivery() {
  constexpr uint32_t kMinivan = 0x1E3584FFu, kStanier = 0x56C55834u, kPolice = 0x8BDE041Cu;
  constexpr uint32_t kLivery = 0x805D8F10u, kLayer = 0x46268FEEu, kRoof = 0xBC96A7E5u;
  const std::vector<VehiclePart> recorded = {{kLivery, 5}, {kLayer, 6}, {kRoof, 8}, {kTaxiNumber, 9}};
  const std::vector<VehiclePart> came = {{kLivery, 1}, {kRoof, 4}, {kTaxiNumber, 3}};
  for (const uint32_t taxi : {kMinivan, kStanier}) {
    const std::vector<PartChange> changes = ChangesFor(taxi, recorded, came);
    CHECK(changes.size() == 1 && changes[0].slot == kTaxiNumber && changes[0].remove == 3 && changes[0].fit == 9);
    // Nor off, where the film has nothing there.
    CHECK(ChangesFor(taxi, {{kTaxiNumber, 3}}, came).empty());
    CHECK(StaysAsItCame(taxi, kLivery) && StaysAsItCame(taxi, kLayer) && StaysAsItCame(taxi, kRoof) && !StaysAsItCame(taxi, kTaxiNumber));
  }
  // Every other version, and a plain vehicle, has all of its look.
  for (const uint32_t other : {kPolice, 0u}) CHECK(ChangesFor(other, recorded, came).size() == 4);
}

// Made as its version it would keep the livery and the paint that one has, whatever the street's was.
void ATaxiOfTheStreetIsThePlainOneInTheFilm() {
  for (const uint32_t taxi : {0x1E3584FFu, 0x56C55834u}) CHECK(ChangesPictures(taxi) && RecordedVersion(taxi) == 0);
  for (const uint32_t other : {0u, 0x9B0D3072u, 0x8BDE041Cu}) CHECK(!ChangesPictures(other) && RecordedVersion(other) == other);
}

// ... but the one the film takes over has its pictures still, and the rule for them has to hold for it.
void TheLivingOneIsATaxi() {
  const auto living = [](const char* model, const WornVersion& worn, const std::vector<VehiclePart>& look) {
    return LivingTaxi(ModelKey(model), Of(model, worn, look), look);
  };
  // As the street has them: no preset, and the taxi in the kit's list. Fails if only the preset is asked for.
  CHECK(living("minivan", {0, {0x1E3584FF}}, kTaxiLook) == 0x1E3584FF && living("minivan", {0, {0x1E3584FF}}, {}) == 0);
  CHECK(living("minivan", {0x1E3584FF, {}}, {}) == 0x1E3584FF && living("stanierg2", {0x56C55834, {}}, kTaxiLook) == 0x56C55834);
  // Nothing was read of it but its number.
  CHECK(living("minivan", {}, kTaxiLook) == 0x1E3584FF && living("stanierg2", {}, kTaxiLook) == 0x56C55834);
  // Neither another taxi, nor another model, nor a plain one.
  CHECK(living("stanierg2", {0x9B0D3072, {}}, kTaxiLook) == 0 && living("stanierg2", {0, {0x9B0D3072}}, kTaxiLook) == 0);
  CHECK(living("asea", {}, kTaxiLook) == 0 && living("minivan", {}, {}) == 0 && living("stanierg2", {0x8BDE041C, {}}, kPoliceLook) == 0);
}

}  // namespace

int main() {
  TheOneItWasMadeWith();
  WhatTheKitHas();
  OneTheFilmHasAsPlain();
  ItsPartsComeOneAfterTheOther();
  TheLightBarComesLater();
  AStandingGameIsNotWaitedOut();
  WhatItHadIsNotKnown();
  OneThatComesLate();
  ATaxiKeepsItsLivery();
  ATaxiOfTheStreetIsThePlainOneInTheFilm();
  TheLivingOneIsATaxi();
  return test::Finish("worn_version_tests");
}
