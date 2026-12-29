#include "core/vehicle_engine.h"

#include <string>

#include "check.h"
#include "core/film.h"

using namespace gta6d;

namespace {

const char* kUh60 = "Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/TransportAir/Vehicle_UH60_SP";
const char* kAbrams = "Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/CombatGround/Vehicle_Abrams_SP";
const char* kF16 = "Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/Planes/Vehicle_F16_SP";

// Rotors turn on what flies and is not a jet. Fails if a tank or a jet is given an engine to run, or a
// helicopter is not.
void WhoHasRotors() {
  CHECK(TurnsRotors(kUh60));
  CHECK(TurnsRotors("Vehicles/Helicopters/maverick/Maverick"));
  // The police's and the army's, which the list has among their cars.
  for (const char* one : {"polmav/Police Maverick", "cargobob/Cargobob", "valkyrie/Valkyrie", "crake/Crake"}) {
    CHECK(TurnsRotors(std::string("Vehicles/Emergency & Military/") + one));
  }
  CHECK(!TurnsRotors("Vehicles/Emergency & Military/lazer/P-996 LAZER"));
  CHECK(!TurnsRotors("Vehicles/Emergency & Military/coastguard/Garda"));
  CHECK(!TurnsRotors("Vehicles/Emergency & Military/riot/Police Riot"));
  CHECK(!TurnsRotors("Vehicles/Super/banshee/Banshee"));
  CHECK(!TurnsRotors(kAbrams));
  CHECK(!TurnsRotors(kF16));
  CHECK(!TurnsRotors(""));
}

// The helicopter of a chase that comes after half a minute, and once more later: its engine is off until a little before it comes, and
// off again once it has gone. Fails when it runs for as long as the film does, heard over the place where nobody sees it.
void NobodyHearsOneThatIsNotThere() {
  for (const char* kit : {"Vehicles/Emergency & Military/polmav/Police Maverick", "Vehicles/Helicopters/maverick/Maverick"}) {
    Item item;
    item.kind = ItemKind::Vehicle;
    item.kit = kit;
    item.passing = true;
    CHECK(!StartsBeforeItComes(item, 0, 60));   // no drive ever brings it
    for (const int start : {1800, 6000}) {
      Drive drive;
      drive.start = start;
      drive.take = {BodyKey{}, BodyKey{}};
      drive.take[1].seconds = 10;
      item.drives.push_back(drive);
    }
    for (const int start : {1800, 6000}) {
      CHECK(!StartsBeforeItComes(item, start - 60 * kRotorsStartBefore - 1, 60));
      CHECK(StartsBeforeItComes(item, start - 60 * kRotorsStartBefore, 60) && StartsBeforeItComes(item, start - 0.5, 60));
      CHECK(!StartsBeforeItComes(item, start, 60) && !StartsBeforeItComes(item, start + 601, 60));   // there, and gone
    }
    CHECK(!StartsBeforeItComes(item, 0, 60) && !StartsBeforeItComes(item, 1e6, 60));
    CHECK(StartsBeforeItComes(item, 1500, 60) && !StartsBeforeItComes(item, 1500, 24));   // seconds, whatever the film's rate
    // What has no rotors to start waits for its time.
    for (const char* other : {"Vehicles/Emergency & Military/lazer/P-996 LAZER", "Vehicles/Emergency & Military/riot/Police Riot"}) {
      item.kit = other;
      CHECK(!StartsBeforeItComes(item, 1790, 60));
    }
  }
}

}  // namespace

int main() {
  WhoHasRotors();
  NobodyHearsOneThatIsNotThere();
  return test::Finish("vehicle_engine_tests");
}
