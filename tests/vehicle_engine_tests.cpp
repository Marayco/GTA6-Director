#include "core/vehicle_engine.h"

#include "check.h"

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
  CHECK(!TurnsRotors("Vehicles/Super/banshee/Banshee"));
  CHECK(!TurnsRotors(kAbrams));
  CHECK(!TurnsRotors(kF16));
  CHECK(!TurnsRotors(""));
}

}  // namespace

int main() {
  WhoHasRotors();
  return test::Finish("vehicle_engine_tests");
}
