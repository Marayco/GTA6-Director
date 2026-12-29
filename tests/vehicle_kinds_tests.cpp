#include "core/vehicle_kinds.h"

#include <cmath>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/cast.h"
#include "core/drive_plan.h"

#define CHECK_EQ(a, b) CHECK((a) == (b))

using namespace gta6d;

namespace {

const std::string kRoot = "Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/";

VehicleKind Parsed(const std::string& path, uint32_t id = 1) {
  VehicleKind kind;
  CHECK(ParseVehicleKind(path, &kind));
  kind.id = id;
  return kind;
}

// A campaign record names its model and version; the model gives the tab, not the game's folder.
void ARecordNamesItsModelAndVersion() {
  const VehicleKind abrams = Parsed(kRoot + "CombatGround/Vehicle_Abrams_Team_SP");
  CHECK_EQ(abrams.model, "Abrams");
  CHECK_EQ(abrams.title, "M1 Abrams");
  CHECK_EQ(abrams.version, "Team");
  CHECK(abrams.group == VehicleGroup::Tanks);
  CHECK_EQ(Parsed(kRoot + "CombatGround/Vehicle_Abrams_SP").version, "Standard");
  // The Beast is a car, though the game keeps it among its exotics with the boat.
  CHECK(Parsed(kRoot + "Exotics/Vehicle_TheBeast_SP").group == VehicleGroup::Cars);
  CHECK(Parsed(kRoot + "Exotics/Vehicle_RHIB_SP").group == VehicleGroup::Other);
  CHECK(Parsed(kRoot + "TransportAir/Vehicle_UH60_Enemy_SP").group == VehicleGroup::Helicopters);
  CHECK(Parsed(kRoot + "Planes/Vehicle_JAS39_Enemy_SP").group == VehicleGroup::Jets);
  CHECK(Parsed(kRoot + "Stationary/Vehicle_BGM-71TOW_Squad_SP").group == VehicleGroup::Guns);
  CHECK(Parsed(kRoot + "Vehicle_Drone_SP").group == VehicleGroup::Other);
}

// Words after "_SP" belong to the version too; mission tags are left out.
void AVersionReadsInWords() {
  CHECK_EQ(Parsed(kRoot + "CombatGround/Vehicle_Abrams_Player_SP_M07_NoTurret").version, "Player, no turret");
  CHECK_EQ(Parsed(kRoot + "CombatAir/Vehicle_AH6M_Team_M05_Cine_SP").version, "Team, cinematic");
  CHECK_EQ(Parsed(kRoot + "CombatGround/Vehicle_Bradley_M03_Escort_PersistentWreck_SP").version, "Escort, wreck");
  CHECK_EQ(Parsed(kRoot + "TransportGround/Vehicle_Marauder_Enemy_SP_LightsOn").version, "Enemy, lights on");
  CHECK_EQ(Parsed(kRoot + "TransportGround/Vehicle_Vector_Player_Exotic_CarChase_SP").version, "Player, car chase");
  CHECK_EQ(Parsed(kRoot + "CombatAir/Vehicle_Eurocopter_NightRaid_Enemy_SP").version, "Night raid, Enemy");
}

// The multiplayer game's kits share the catalog and are not offered; nor is anything else.
void OnlyTheCampaignsVehiclesAreOffered() {
  VehicleKind kind;
  CHECK(!ParseVehicleKind("Game/GlacierMP/Kits/Vehicle_Coalition_Tank_MBT", &kind));
  CHECK(!ParseVehicleKind("Game/GlacierSP/Kits/Mission01/Gameplay/PDAISC_Squad_Assault_M01", &kind));
  CHECK(!ParseVehicleKind(kRoot + "CombatGround/NotAVehicle", &kind));
  CHECK(!ParseVehicleKind(kRoot + "CombatGround/Vehicle_", &kind));
  CHECK(!ParseVehicleKind("", &kind));
}

// An unknown model keeps its own name and goes by the game's folder.
void AnUnknownModelGoesByItsFolder() {
  const VehicleKind kind = Parsed(kRoot + "TransportGround/Vehicle_Humvee_Team_SP");
  CHECK_EQ(kind.title, "Humvee");
  CHECK(kind.group == VehicleGroup::Cars);
}

void ALabelSaysModelAndVersion() {
  CHECK_EQ(VehicleLabel(kRoot + "CombatGround/Vehicle_Abrams_SP"), "M1 Abrams");
  CHECK_EQ(VehicleLabel(kRoot + "TransportAir/Vehicle_UH60_Team_Prologue_SP"), "UH-60 Black Hawk (Team, Prologue)");
  CHECK_EQ(VehicleLabel("Game/GlacierMP/Kits/Vehicle_Coalition_Tank_MBT"), "Vehicle_Coalition_Tank_MBT");
}

// A tab lists its models by title, each with its plain version first; a kind listed twice is shown once.
void ATabListsItsModelsWithTheirVersions() {
  const std::vector<VehicleKind> kinds = {
      Parsed(kRoot + "CombatGround/Vehicle_CV90_Enemy_SP", 1),
      Parsed(kRoot + "CombatGround/Vehicle_Abrams_Team_SP", 2),
      Parsed(kRoot + "CombatGround/Vehicle_Abrams_SP", 3),
      Parsed(kRoot + "CombatGround/Vehicle_Abrams_SP", 3),
      Parsed(kRoot + "CombatGround/Vehicle_CV90_SP", 4),
      Parsed(kRoot + "TransportAir/Vehicle_UH60_SP", 5),
  };
  const std::vector<VehicleModel> tanks = ModelsOf(kinds, VehicleGroup::Tanks);
  CHECK_EQ(tanks.size(), 2u);
  if (tanks.size() != 2) return;
  CHECK_EQ(tanks[0].title, "CV90");
  CHECK_EQ(tanks[1].title, "M1 Abrams");
  CHECK_EQ(tanks[1].versions.size(), 2u);
  CHECK_EQ(tanks[1].versions[0].version, "Standard");
  CHECK_EQ(tanks[1].versions[1].version, "Team");
  CHECK_EQ(tanks[0].versions[0].version, "Standard");
  CHECK_EQ(ModelsOf(kinds, VehicleGroup::Helicopters).size(), 1u);
  CHECK(ModelsOf(kinds, VehicleGroup::Jets).empty());
}

// Each tab has a title and a short name.
void EveryGroupHasNames() {
  for (int i = 0; i < kVehicleGroups; ++i) {
    const VehicleGroup group = static_cast<VehicleGroup>(i);
    CHECK(std::string(VehicleGroupTitle(group)).size() > 0);
    CHECK(std::string(VehicleGroupTab(group)).size() <= 7);
  }
}

// --- the city's vehicles (GTA VI) ------------------------------------------------------------------

bool Close(float a, float b) { return std::fabs(a - b) <= 1e-4f; }

const char kCityList[] =
    "# category|model|title|version|preset|length|width\n"
    "Super|tempesta|Tempesta|||4.54|2.34\n"
    "Super|tempesta|Tempesta|Wrapped|0x015C91B5|4.54|2.34\n"
    "Super|tempesta|Tempesta|Police|0xAA5C6802|4.54|2.34\r\n"
    "Coupes & Sedans|lowline|Lowline|||5.33|2.38\n"
    "Coupes & Sedans|lowline|Lowline|Police|0x25A217E7|5.33|2.38\n"
    "SUVs & Pickups|growler|Growler||\n"
    "Emergency & Military|riot|Riot|||7.90|2.90\n"
    "Motorcycles & Bicycles|bati|Bati 801||\n"
    "Boats|dinghy|Dinghy|||7.99|3.08\n"
    "Helicopters|maverick|Maverick|||15.60|14.45\n"
    "Planes|dodo|Dodo||\n"
    "Trailers & Trains|freight|Freight train||\n"
    "\n"
    "Super|tempesta|Tempesta|||4.54|2.34\n"          // listed twice: once
    "Spaceships|saucer|Saucer||\n"                   // no category of the game's
    "Super|broken|Broken|Police|\n"                  // a version without its preset
    "Super|broken|Broken||0x12\n"                    // a preset without its version
    "Super|broken|Broken|Police|12345678\n"          // a preset that is no hex number
    "Super|short\n";

// A line of the list is a kind: its path says the category, the model, the title and the version with
// its preset, and that is all a film keeps of it.
void TheCitysListGivesItsKinds() {
  const std::vector<VehicleKind> kinds = ParseVehicleList(kCityList);
  CHECK_EQ(kinds.size(), 12u);
  CHECK_EQ(kinds[0].path, "Vehicles/Super/tempesta/Tempesta");
  CHECK_EQ(kinds[0].model, "tempesta");
  CHECK_EQ(kinds[0].title, "Tempesta");
  CHECK_EQ(kinds[0].version, "Standard");
  CHECK(kinds[0].group == VehicleGroup::Cars);
  CHECK_EQ(kinds[2].path, "Vehicles/Super/tempesta/Tempesta/Police/0xAA5C6802");
  CHECK_EQ(kinds[2].version, "Police");
  for (size_t i = 0; i < kinds.size(); ++i) {
    CHECK(kinds[i].id != 0);
    for (size_t j = i + 1; j < kinds.size(); ++j) CHECK(kinds[i].id != kinds[j].id);
    // The path alone gives the kind back: a film opened later knows what its vehicle is.
    VehicleKind again;
    CHECK(ParseVehicleKind(kinds[i].path, &again));
    CHECK(again.id == kinds[i].id && again.model == kinds[i].model && again.title == kinds[i].title &&
          again.version == kinds[i].version && again.group == kinds[i].group);
  }
  CHECK_EQ(VehicleLabel(kinds[0].path), "Tempesta");
  CHECK_EQ(VehicleLabel(kinds[2].path), "Tempesta (Police)");
  CHECK(ParseVehicleList("").empty());
  CHECK(ParseVehicleList("# nothing\n\n").empty());
}

// The bus the game never gets ready. Fails if it is offered, or if a film or a recording that has it has none.
void TheBusThatIsNeverMadeIsAnother() {
  const std::vector<VehicleKind> kinds = ParseVehicleList("Vans & Buses|bus|Bus|||12.84|3.28\nVans & Buses|bus2|Bus|||12.84|3.28\n");
  CHECK_EQ(kinds.size(), 1u);
  CHECK_EQ(kinds[0].model, "bus2");
  std::string model;
  uint32_t preset = 1;
  CHECK(CityVehicle("Vehicles/Vans & Buses/bus/Bus", &model, &preset) && preset == 0);
  CHECK_EQ(model, "bus2");
  VehicleKind kind;
  CHECK(ParseVehicleKind("Vehicles/Vans & Buses/bus/Bus", &kind) && kind.path == "Vehicles/Vans & Buses/bus/Bus");   // the film keeps its own
  CHECK(ModelToMake(0x5F827F993AA01E18ull) == 0x684A6B97B6B0AC27ull);
  CHECK(ModelToMake(0x684A6B97B6B0AC27ull) == 0x684A6B97B6B0AC27ull);
  for (const char* one : {"bus2", "rentalbus", "airbus", "", "busker"}) CHECK_EQ(ModelToMake(std::string(one)), one);
}

// What the game is asked for: the model's name and the preset put on the new vehicle.
void ACityPathNamesTheModelAndThePreset() {
  std::string model;
  uint32_t preset = 7;
  CHECK(CityVehicle("Vehicles/Coupes & Sedans/lowline/Lowline", &model, &preset));
  CHECK_EQ(model, "lowline");
  CHECK_EQ(preset, 0u);
  CHECK(CityVehicle("Vehicles/Coupes & Sedans/lowline/Lowline/Police/0x25A217E7", &model, &preset));
  CHECK_EQ(model, "lowline");
  CHECK_EQ(preset, 0x25A217E7u);
  CHECK(CityVehicle("Vehicles/Boats/dinghy/Dinghy", nullptr, nullptr));
  CHECK(!CityVehicle(kRoot + "CombatGround/Vehicle_Abrams_SP", &model, &preset));
  CHECK(!CityVehicle("Vehicles/Coupes & Sedans/lowline", &model, &preset));
  CHECK(!CityVehicle("Vehicles/Coupes & Sedans/lowline/Lowline/Police", &model, &preset));
  CHECK(!CityVehicle("Vehicles/Coupes & Sedans/lowline/Lowline/Police/0x0", &model, &preset));
  CHECK(!CityVehicle("Vehicles/Coupes & Sedans/lowline/Lowline/Police/25A217E7", &model, &preset));
  CHECK(!CityVehicle("Vehicles/Spaceships/saucer/Saucer", &model, &preset));
  CHECK(!CityVehicle("Vehicles/Super//Tempesta", &model, &preset));
  CHECK(!CityVehicle("", &model, &preset));
}

// The game's fifteen categories are eight tabs, and a version is listed under its model.
void TheCityHasItsOwnTabs() {
  const std::vector<VehicleKind> kinds = ParseVehicleList(kCityList);
  const std::vector<VehicleGroup> tabs = VehicleTabs(kinds);
  CHECK_EQ(tabs.size(), 8u);
  CHECK(tabs.front() == VehicleGroup::Cars && tabs.back() == VehicleGroup::Other);
  size_t models = 0;
  for (const VehicleGroup tab : tabs) {
    CHECK(!ModelsOf(kinds, tab).empty());   // this list has something for each
    models += ModelsOf(kinds, tab).size();
  }
  CHECK_EQ(models, 9u);
  const std::vector<VehicleModel> cars = ModelsOf(kinds, VehicleGroup::Cars);
  CHECK_EQ(cars.size(), 2u);
  CHECK_EQ(cars[0].title, "Lowline");
  CHECK_EQ(cars[1].versions.size(), 3u);
  CHECK_EQ(cars[1].versions[0].version, "Standard");
  CHECK_EQ(cars[1].versions[1].version, "Police");
  CHECK_EQ(cars[1].versions[2].version, "Wrapped");
  CHECK(ModelsOf(kinds, VehicleGroup::Trucks).front().model == "growler");
  CHECK(ModelsOf(kinds, VehicleGroup::Service).front().model == "riot");
  // The war game's kinds keep its six.
  const std::vector<VehicleGroup> war = VehicleTabs({Parsed(kRoot + "CombatGround/Vehicle_Abrams_SP")});
  CHECK_EQ(war.size(), 6u);
  CHECK(war.front() == VehicleGroup::Tanks);
  CHECK_EQ(VehicleTabs({}).size(), 6u);
}

// How each goes, and how much ground it covers: the game's own box where the list has it.
void ACityVehicleHasItsMoverAndItsSize() {
  CHECK(MoverOf("Vehicles/Coupes & Sedans/lowline/Lowline") == VehicleMover::Ground);
  CHECK(MoverOf("Vehicles/Motorcycles & Bicycles/bati/Bati 801") == VehicleMover::Ground);
  CHECK(MoverOf("Vehicles/Trailers & Trains/freight/Freight train") == VehicleMover::Ground);
  CHECK(MoverOf("Vehicles/Boats/dinghy/Dinghy") == VehicleMover::Water);
  CHECK(MoverOf("Vehicles/Helicopters/maverick/Maverick") == VehicleMover::Air);
  CHECK(MoverOf("Vehicles/Planes/dodo/Dodo") == VehicleMover::Air);
  // What the game takes along a drawn drive: every city vehicle (wheels, boats, helicopters, planes). Fails if
  // one of them is refused a drive.
  CHECK(CityDrivenKind("Vehicles/Coupes & Sedans/lowline/Lowline"));
  CHECK(CityDrivenKind("Vehicles/Coupes & Sedans/lowline/Lowline/Police/0x25A217E7"));
  CHECK(CityDrivenKind("Vehicles/Motorcycles & Bicycles/bati/Bati 801"));
  CHECK(CityDrivenKind("Vehicles/Helicopters/maverick/Maverick"));
  CHECK(CityDrivenKind("Vehicles/Planes/dodo/Dodo"));
  CHECK(CityDrivenKind("Vehicles/Boats/dinghy/Dinghy"));
  CHECK(!CityDrivenKind(""));
  CHECK(!CityDrivenKind(kRoot + "Stationary/Vehicle_M2MG_SP"));   // the war game's gun stays put

  const std::vector<VehicleModelSize> sizes = ParseVehicleSizes(kCityList);
  CHECK_EQ(sizes.size(), 5u);   // tempesta, lowline, riot, dinghy, maverick: once each
  CHECK_EQ(sizes[1].model, "lowline");
  CHECK(Close(sizes[1].size.length, 5.33f) && Close(sizes[1].size.width, 2.38f));
  KnowVehicleSizes({});
  const VehicleSize guessed = VehicleSizeOf("Vehicles/Coupes & Sedans/lowline/Lowline");
  CHECK(Close(guessed.length, 4.8f) && Close(guessed.width, 2.0f));   // a car's typical size
  KnowVehicleSizes(sizes);
  const VehicleSize known = VehicleSizeOf("Vehicles/Coupes & Sedans/lowline/Lowline/Police/0x25A217E7");
  CHECK(Close(known.length, 5.33f) && Close(known.width, 2.38f));     // the version is the model's size
  const VehicleSize bike = VehicleSizeOf("Vehicles/Motorcycles & Bicycles/bati/Bati 801");
  CHECK(bike.length > 1.5f && bike.length < 3.0f && bike.width < 1.2f);   // not in the list: a bike's typical size
  // The war game's sizes are its own, list or no list.
  CHECK(Close(VehicleSizeOf(kRoot + "CombatGround/Vehicle_Abrams_SP").length, 9.8f));
  // The list's drones are among its planes: a plane shorter than 3 m is one. Fails if a Dodo flies as a drone,
  // or a DZY 80 as a plane.
  KnowVehicleSizes(ParseVehicleSizes("Planes|dzy80|DZY 80|||0.23|0.23\nPlanes|dodo|Dodo|||11.53|14.77\n"));
  CHECK(IsCityDrone("Vehicles/Planes/dzy80/DZY 80"));
  CHECK(!IsCityDrone("Vehicles/Planes/dodo/Dodo"));
  CHECK(!IsCityDrone("Vehicles/Planes/shamal/Shamal"));   // not in that list: a plane's typical size
  CHECK(!IsCityDrone("Vehicles/Coupes & Sedans/lowline/Lowline"));
  CHECK(!IsCityDrone(kRoot + "Exotics/Vehicle_Drone_SP"));  // the war game's drone is its own
  KnowVehicleSizes({});
  CHECK(ParseVehicleSizes("Super|x|X|||0|2\nSuper|y|Y|||abc|2\nSuper|z|Z||\n").empty());
}

// The list the plugin carries (data/vehicles.txt; the tests run in the project's folder).
void TheCarriedListReads() {
  std::ifstream file("data/vehicles.txt", std::ios::binary);
  CHECK(file.good());
  std::stringstream buffer;
  buffer << file.rdbuf();
  const std::string text = buffer.str();
  const std::vector<VehicleKind> kinds = ParseVehicleList(text);
  size_t lines = 0;
  size_t from = 0;
  while (from < text.size()) {
    size_t end = text.find('\n', from);
    if (end == std::string::npos) end = text.size();
    if (end > from && text[from] != '#') ++lines;
    from = end + 1;
  }
  CHECK(lines > 300);
  CHECK_EQ(kinds.size(), lines);   // every line is a kind: none is left out, none is there twice
  size_t models = 0;
  for (const VehicleGroup tab : VehicleTabs(kinds)) {
    const std::vector<VehicleModel> of = ModelsOf(kinds, tab);
    CHECK(!of.empty());
    models += of.size();
    for (const VehicleModel& model : of) {
      CHECK(!model.versions.empty() && model.versions.front().version == "Standard");
    }
  }
  const std::vector<VehicleModelSize> sizes = ParseVehicleSizes(text);
  CHECK_EQ(sizes.size(), models);   // each model has its box
  for (const VehicleModelSize& size : sizes) CHECK(size.size.length > 0.2f && size.size.width > 0.2f);
  // The presets Kerosene found to leave a vehicle without its body are not offered.
  for (const VehicleKind& kind : kinds) {
    uint32_t preset = 0;
    CHECK(CityVehicle(kind.path, nullptr, &preset));
    CHECK(preset != 0x526BC3A0u && preset != 0x6459677Bu && preset != 0x691E2C3Bu);
  }
}

// Boats and aircraft are ones wherever the carried list has them: the Police Maverick and the Garda are among the police's cars. One the
// list gets some day is noticed by its width. Fails when its folder says how it goes.
void ThePolicesHelicopterFlies() {
  std::ifstream file("data/vehicles.txt", std::ios::binary);
  std::stringstream buffer;
  buffer << file.rdbuf();
  std::string among_cars;
  for (const VehicleKind& kind : ParseVehicleList(buffer.str())) {
    const bool by_folder = kind.group == VehicleGroup::Boats || kind.group == VehicleGroup::Helicopters || kind.group == VehicleGroup::Planes;
    CHECK(SwimsOrFlies(kind.path) == (MoverOf(kind) != VehicleMover::Ground));
    CHECK(ListedAmongCars(kind.path) == (SwimsOrFlies(kind.path) && !by_folder));
    if (by_folder) CHECK(SwimsOrFlies(kind.path) && GoesAs(kind) == kind.group);
    if (ListedAmongCars(kind.path)) among_cars += kind.model + " ";
  }
  CHECK_EQ(among_cars, "cargobob coastguard coastguard coastguard coastguard coastguard crake lazer polmav valkyrie ");
  KnowVehicleSizes(ParseVehicleSizes(buffer.str()));
  for (const VehicleKind& kind : ParseVehicleList(buffer.str())) {
    if (VehicleSizeOf(kind.path).width > 8) CHECK(SwimsOrFlies(kind.path));   // the widest on wheels, a dumper, has 7.3 m
  }
  KnowVehicleSizes({});
  const std::string police = "Vehicles/Emergency & Military/";
  for (const char* one : {"polmav/Police Maverick", "cargobob/Cargobob", "valkyrie/Valkyrie", "crake/Crake"}) {
    CHECK(MoverOf(police + one) == VehicleMover::Air && GoesAs(Parsed(police + one)) == VehicleGroup::Helicopters);
  }
  CHECK(MoverOf(police + "lazer/P-996 LAZER") == VehicleMover::Air && GoesAs(Parsed(police + "lazer/P-996 LAZER")) == VehicleGroup::Planes);
  CHECK(MoverOf(police + "coastguard/Garda/Police 2/0x34F77311") == VehicleMover::Water);
  CHECK(GoesAs(Parsed(police + "coastguard/Garda")) == VehicleGroup::Boats);
  // Not in the list of sizes, it is as large as its like.
  CHECK(Close(VehicleSizeOf(police + "polmav/Police Maverick").width, VehicleSizeOf("Vehicles/Helicopters/maverick/Maverick").width));
  // A police car stays a car, in whichever folder.
  for (const std::string& car : {police + "riot/Police Riot/Police/0x0948AC66", std::string("Vehicles/Coupes & Sedans/lowline/Lowline/Police/0x25A217E7")}) {
    CHECK(MoverOf(car) == VehicleMover::Ground && !SwimsOrFlies(car) && !ListedAmongCars(car) && GoesAs(Parsed(car)) == Parsed(car).group);
  }
  CHECK(!SwimsOrFlies("") && !ListedAmongCars(""));
}

// The picker's tab, icon and name of each are the list's own, however it goes: the Police Maverick stays among the police's cars.
void EachStaysWhereItIsListed() {
  const std::map<std::string, VehicleGroup> tabs = {
      {"Coupes & Sedans", VehicleGroup::Cars},      {"Muscle", VehicleGroup::Cars},
      {"Sports", VehicleGroup::Cars},               {"Sports Classics", VehicleGroup::Cars},
      {"Super", VehicleGroup::Cars},                {"SUVs & Pickups", VehicleGroup::Trucks},
      {"Off-Road", VehicleGroup::Trucks},           {"Vans & Buses", VehicleGroup::Trucks},
      {"Industrial & Utility", VehicleGroup::Trucks}, {"Emergency & Military", VehicleGroup::Service},
      {"Motorcycles & Bicycles", VehicleGroup::Bikes}, {"Boats", VehicleGroup::Boats},
      {"Helicopters", VehicleGroup::Helicopters},   {"Planes", VehicleGroup::Planes},
      {"Trailers & Trains", VehicleGroup::Other}};
  std::ifstream file("data/vehicles.txt", std::ios::binary);
  std::stringstream buffer;
  buffer << file.rdbuf();
  const std::vector<VehicleKind> kinds = ParseVehicleList(buffer.str());
  size_t at = 0;
  for (std::string line; std::getline(buffer, line);) {
    if (line.empty() || line[0] == '#' || line[0] == '\r') continue;
    std::vector<std::string> fields;
    std::stringstream parts(line);
    for (std::string field; std::getline(parts, field, '|');) fields.push_back(field);
    CHECK(at < kinds.size() && fields.size() > 2);
    if (at >= kinds.size() || fields.size() < 3) return;
    const VehicleKind& kind = kinds[at++];
    CHECK(tabs.count(fields[0]) == 1 && kind.group == tabs.at(fields[0]));
    CHECK_EQ(kind.model, fields[1]);
    CHECK_EQ(kind.title, fields[2]);
    VehicleKind again;   // as a film has it, by its path
    CHECK(ParseVehicleKind(kind.path, &again) && again.group == kind.group && again.title == kind.title);
  }
  CHECK_EQ(at, kinds.size());
}

bool Near(float a, float b, float within = 1e-5f) { return std::fabs(a - b) <= within; }

// Its turn is the one the keeper writes, and faces the heading as an actor does.
void ItsTurnFacesTheHeading() {
  for (const float h : {0.0f, 0.7f, 1.5707964f, -2.5f}) {
    float q[4];
    VehicleTurn(h, q);
    CHECK(Near(HeadingApart(HeadingOfRotation(q), h), 0, 1e-4f));
  }
}

// A vehicle's ground: the real vehicle's size, its corners turned with it.
void AVehicleCoversItsGround() {
  const std::string root = "Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/";
  const VehicleSize tank = VehicleSizeOf(root + "CombatGround/Vehicle_Abrams_Team_SP");
  CHECK(Near(tank.length, 9.8f) && Near(tank.width, 3.7f));
  const VehicleSize heli = VehicleSizeOf(root + "TransportAir/Vehicle_UH60_Enemy_SP");
  CHECK(heli.length > 19 && heli.width > 16);   // the rotor
  const VehicleSize unknown = VehicleSizeOf(root + "CombatGround/Vehicle_T90_Enemy_SP");
  CHECK(unknown.length > 7 && unknown.width > 3);   // a tank by its folder
  CHECK(VehicleSizeOf("nothing").length > 0);
  // Heading 0 faces -z: the front corners at z = -l/2, the right ones at +x.
  const float middle[3] = {10, 0, 20};
  float c[8];
  VehicleFootprint(middle, 0, {4, 2}, c);
  CHECK(Near(c[0], 9) && Near(c[1], 18));    // front left
  CHECK(Near(c[2], 11) && Near(c[3], 18));   // front right
  CHECK(Near(c[4], 11) && Near(c[5], 22));   // back right
  CHECK(Near(c[6], 9) && Near(c[7], 22));    // back left
  // A quarter turn (h = pi/2 faces -x).
  VehicleFootprint(middle, 1.5707964f, {4, 2}, c);
  CHECK(Near(c[0], 8, 1e-4f) && Near(c[1], 21, 1e-4f));
  const float near_front[3] = {8.2f, 0, 20.5f};
  CHECK(OnVehicleFootprint(near_front, middle, 1.5707964f, {4, 2}, 0));
  CHECK(!OnVehicleFootprint(near_front, middle, 0, {4, 2}, 0));
  CHECK(OnVehicleFootprint(near_front, middle, 0, {4, 2}, 0.9f));   // 0.8 m off its left side
  CHECK(!OnVehicleFootprint(near_front, middle, 0, {4, 2}, 0.7f));
}

// Two vehicles meet when their ground comes within the clearance, turned as they are; one high over
// the other does not meet it. The F-16 made across the Marauder (live 2026-12-09) blew up.
void TwoVehiclesMeetWhereTheirGroundDoes() {
  const std::string root = "Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/";
  const VehicleSize jet = VehicleSizeOf(root + "Planes/Vehicle_F16_Team_SP");
  const VehicleSize car = VehicleSizeOf(root + "TransportGround/Vehicle_Marauder_Enemy_SP");
  const float f16[3] = {-957, 199.18f, 176};
  const float marauder[3] = {-957.6f, 199.39f, 172.3f};
  CHECK(VehiclesOverlap(f16, 1.5707964f, jet, marauder, 3.4907f, car));
  CHECK(VehiclesOverlap(marauder, 3.4907f, car, f16, 1.5707964f, jet));
  // Side by side, 1 m between them: clear. 0.3 m: within the clearance.
  const float a[3] = {0, 0, 0};
  const float b[3] = {3.0f, 0, 0};    // 2 m wide each: 1 m between
  const float c[3] = {2.3f, 0, 0};    // 0.3 m between
  CHECK(!VehiclesOverlap(a, 0, {5, 2}, b, 0, {5, 2}));
  CHECK(VehiclesOverlap(a, 0, {5, 2}, c, 0, {5, 2}));
  const float d[3] = {0, 0, -6};
  CHECK(!VehiclesOverlap(a, 0, {5, 2}, d, 0, {5, 2}));   // end to end, 1 m between
  // Turned: beside it 1.5 m off along it; turned across, its end reaches a's side.
  const float f[3] = {3.5f, 0, 0};
  CHECK(!VehiclesOverlap(a, 0, {5, 2}, f, 0, {5, 2}));
  CHECK(VehiclesOverlap(a, 0, {5, 2}, f, 1.5707964f, {5, 2}));
  // Diagonal corners apart: separated though their circles would touch.
  const float e[3] = {4.5f, 0, -4.5f};
  CHECK(!VehiclesOverlap(a, 0, {5, 2}, e, 0.7853982f, {5, 2}));
  // High over it.
  const float over[3] = {0, 12, 0};
  CHECK(!VehiclesOverlap(a, 0, {5, 2}, over, 0, {5, 2}));
}

// The keeper is given each vehicle where the film has it unless that is inside another's: the one that
// moved waits at its last place, the one that did not keeps its own; a new one inside another is not
// made until it is clear.
void TheOneDraggedIntoAnotherWaits() {
  const auto spot = [](int item, float x, float z) {
    VehicleSpot s;
    s.item = item;
    s.position[0] = x;
    s.position[2] = z;
    s.size = {6, 3};
    return s;
  };
  std::vector<VehicleWait> waiting;
  // Nothing given yet, two apart: both made where wanted.
  std::vector<VehicleSpot> given = ClearVehicleSpots({spot(1, 0, 0), spot(2, 10, 0)}, {}, &waiting);
  CHECK(given.size() == 2 && waiting.empty());
  // Two of one recording went over the same spot one after the other: each stands where its take begins. One of another
  // recording waits as any does.
  const auto of = [&](int item, float x, const char* recording) {
    VehicleSpot s = spot(item, x, 0);
    s.recording = recording;
    return s;
  };
  CHECK(ClearVehicleSpots({of(1, 0, "Recording 1"), of(2, 1, "Recording 1")}, {}, &waiting).size() == 2 && waiting.empty());
  CHECK(ClearVehicleSpots({of(1, 0, "Recording 1"), of(2, 1, "Recording 2")}, {}, &waiting).size() == 1 && waiting.size() == 1);
  CHECK(ClearVehicleSpots({of(1, 0, ""), of(2, 1, "")}, {}, &waiting).size() == 1 && waiting.size() == 1);
  // 2 dragged onto 1: 1 stays, 2 waits where it was.
  std::vector<VehicleSpot> now = ClearVehicleSpots({spot(1, 0, 0), spot(2, 1, 0)}, given, &waiting);
  CHECK(now.size() == 2);
  CHECK(waiting.size() == 1 && waiting[0].item == 2 && waiting[0].inside == 1 && waiting[0].held);
  for (const VehicleSpot& s : now) {
    if (s.item == 2) CHECK(Near(s.position[0], 10));
    if (s.item == 1) CHECK(Near(s.position[0], 0));
  }
  // 1 dragged onto 2 instead (2 listed second): still the one that moved waits.
  now = ClearVehicleSpots({spot(1, 9, 0), spot(2, 10, 0)}, given, &waiting);
  CHECK(waiting.size() == 1 && waiting[0].item == 1 && waiting[0].inside == 2 && waiting[0].held);
  for (const VehicleSpot& s : now) {
    if (s.item == 1) CHECK(Near(s.position[0], 0));
  }
  // Then 2 is dragged a little while 1 waits (review 2026-12-09): 1's place is still inside 2, so 1
  // goes on waiting at its last place and 2 goes where it was dragged. Before, 1 (listed first) took
  // its film place beside 2's old one, and 2, the one actually dragged, was not made at all. In either
  // order of the film.
  for (int order = 0; order < 2; ++order) {
    const std::vector<VehicleSpot> wanted = order == 0 ? std::vector<VehicleSpot>{spot(1, 9, 0), spot(2, 10.5f, 0)}
                                                       : std::vector<VehicleSpot>{spot(2, 10.5f, 0), spot(1, 9, 0)};
    const std::vector<VehicleSpot> later = ClearVehicleSpots(wanted, now, &waiting);
    CHECK(later.size() == 2);
    CHECK(waiting.size() == 1 && waiting[0].item == 1 && waiting[0].inside == 2 && waiting[0].held);
    for (const VehicleSpot& s : later) {
      if (s.item == 1) CHECK(Near(s.position[0], 0));
      if (s.item == 2) CHECK(Near(s.position[0], 10.5f));
    }
  }
  // 2 dragged away from the waiting 1: 1 gets its place a pass later, once 2 no longer stands where it
  // was (the keeper moves 2 in the pass that gives it its new place). In either order of the film.
  for (int order = 0; order < 2; ++order) {
    const std::vector<VehicleSpot> wanted = order == 0 ? std::vector<VehicleSpot>{spot(1, 9, 0), spot(2, 30, 0)}
                                                       : std::vector<VehicleSpot>{spot(2, 30, 0), spot(1, 9, 0)};
    std::vector<VehicleSpot> later = ClearVehicleSpots(wanted, now, &waiting);
    CHECK(later.size() == 2 && waiting.size() == 1 && waiting[0].item == 1 && waiting[0].held);
    for (const VehicleSpot& s : later) {
      if (s.item == 1) CHECK(Near(s.position[0], 0));
      if (s.item == 2) CHECK(Near(s.position[0], 30));
    }
    later = ClearVehicleSpots(wanted, later, &waiting);
    CHECK(later.size() == 2 && waiting.empty());
    for (const VehicleSpot& s : later) {
      if (s.item == 1) CHECK(Near(s.position[0], 9));
    }
  }
  // Two that swap places both wait where they were: neither is put where the other still stands.
  now = ClearVehicleSpots({spot(1, 10, 0), spot(2, 0, 0)}, given, &waiting);
  CHECK(now.size() == 2 && waiting.size() == 2 && waiting[0].held && waiting[1].held);
  for (const VehicleSpot& s : now) {
    if (s.item == 1) CHECK(Near(s.position[0], 0));
    if (s.item == 2) CHECK(Near(s.position[0], 10));
  }
  // A new one made inside 1: not made at all.
  now = ClearVehicleSpots({spot(1, 0, 0), spot(2, 10, 0), spot(3, 0.5f, 0)}, given, &waiting);
  CHECK(now.size() == 2);
  CHECK(waiting.size() == 1 && waiting[0].item == 3 && !waiting[0].held);
  // A film opened with two inside each other: the first is made, the second waits.
  now = ClearVehicleSpots({spot(1, 0, 0), spot(2, 1, 0)}, {}, &waiting);
  CHECK(now.size() == 1 && now[0].item == 1);
  CHECK(waiting.size() == 1 && waiting[0].item == 2 && !waiting[0].held);
}

// A new vehicle is named after its model, numbered from the second of a name on.
void ANewVehicleIsNamedAfterItsModel() {
  CHECK_EQ(NewVehicleName({}, "M1 Abrams"), "M1 Abrams");
  CHECK_EQ(NewVehicleName({"M1 Abrams"}, "M1 Abrams"), "M1 Abrams 2");
  CHECK_EQ(NewVehicleName({"M1 Abrams", "M1 Abrams 2", "CV90"}, "M1 Abrams"), "M1 Abrams 3");
  CHECK_EQ(NewVehicleName({"M1 Abrams 2"}, "M1 Abrams"), "M1 Abrams");
  CHECK_EQ(NewVehicleName({"CV90"}, ""), "Vehicle");
}

// The pointer takes a vehicle seen at its roof as well as one seen at its wheels, and not one behind
// the camera or off to the side.
void ThePointerReachesAVehicleUpToItsRoof() {
  const float base[3] = {0, 0, -20};   // 20 m ahead of a camera at the origin, 1.7 m above its ground
  const float origin[3] = {0, 1.7f, 0};
  float along = 0;
  // Straight ahead, level: passes the upright at 1.7 m.
  const float ahead[3] = {0, 0, -1};
  CHECK(Near(DistanceToUpright(origin, ahead, base, 2.6f, &along), 0, 1e-4f));
  CHECK(Near(along, 20, 1e-3f));
  // Looking down at its foot.
  float down[3] = {0, -1.7f, -20};
  const float length = std::sqrt(down[1] * down[1] + down[2] * down[2]);
  down[1] /= length;
  down[2] /= length;
  CHECK(Near(DistanceToUpright(origin, down, base, 2.6f, &along), 0, 1e-3f));
  // Over its roof, 3 m above the ground at it: 0.4 m over the 2.6 m upright.
  float over[3] = {0, 1.3f, -20};
  const float over_length = std::sqrt(over[1] * over[1] + over[2] * over[2]);
  over[1] /= over_length;
  over[2] /= over_length;
  const float above = DistanceToUpright(origin, over, base, 2.6f, &along);
  CHECK(above > 0.35f && above < 0.41f);
  // Five metres to its side.
  float side[3] = {5, 0, -20};
  const float side_length = std::sqrt(side[0] * side[0] + side[2] * side[2]);
  side[0] /= side_length;
  side[2] /= side_length;
  CHECK(DistanceToUpright(origin, side, base, 2.6f, &along) > 4.0f);
  // Behind the camera: only the camera's own place counts.
  const float back[3] = {0, 0, 1};
  CHECK(Near(DistanceToUpright(origin, back, base, 2.6f, &along), 20, 1e-3f));
  CHECK(Near(along, 0));
  // Straight down onto it from above.
  const float top[3] = {0, 10, -20};
  const float straight_down[3] = {0, -1, 0};
  CHECK(Near(DistanceToUpright(top, straight_down, base, 2.6f, &along), 0, 1e-4f));
  CHECK(Near(along, 7.4f, 1e-3f));
}

}  // namespace

// How each kind moves on a drive (core/drive_plan.h): by its group (tanks and cars on the ground,
// helicopters and jets in the air, guns never, the rest on the water), but for the models that go
// otherwise than their group: the RHIB on the water and the drone in the air, though both are "Other".
// A path the director cannot read is driven on the ground.
void EachKindMovesAsItDoes() {
  CHECK(MoverOf(kRoot + "CombatGround/Vehicle_Abrams_Team_SP") == VehicleMover::Ground);
  CHECK(MoverOf(kRoot + "CombatGround/Vehicle_Bradley_SP") == VehicleMover::Ground);
  CHECK(MoverOf(kRoot + "TransportGround/Vehicle_Marauder_SP") == VehicleMover::Ground);
  CHECK(MoverOf(kRoot + "Exotics/Vehicle_TheBeast_MarineOne_SP") == VehicleMover::Ground);   // a car, kept with the boat
  CHECK(MoverOf(kRoot + "CombatAir/Vehicle_AH64E_SP") == VehicleMover::Air);
  CHECK(MoverOf(kRoot + "TransportAir/Vehicle_UH60_Team_SP") == VehicleMover::Air);
  CHECK(MoverOf(kRoot + "Planes/Vehicle_F16_SP") == VehicleMover::Air);
  CHECK(MoverOf(kRoot + "Stationary/Vehicle_M2MG_SP") == VehicleMover::Fixed);
  CHECK(MoverOf(kRoot + "Stationary/Vehicle_BGM-71TOW_SP") == VehicleMover::Fixed);
  CHECK(MoverOf(kRoot + "Exotics/Vehicle_RHIB_SP") == VehicleMover::Water);
  CHECK(MoverOf(kRoot + "Exotics/Vehicle_Drone_SP") == VehicleMover::Air);
  // A model the director does not know goes by its folder's group: one of "Other" on the water.
  CHECK(MoverOf(kRoot + "Exotics/Vehicle_Hovercraft_SP") == VehicleMover::Water);
  CHECK(MoverOf(kRoot + "CombatGround/Vehicle_T90_SP") == VehicleMover::Ground);
  CHECK(MoverOf(kRoot + "Planes/Vehicle_Su57_SP") == VehicleMover::Air);
  CHECK(MoverOf("") == VehicleMover::Ground);
  CHECK(MoverOf("Game/Multiplayer/Vehicles/Vehicle_Abrams_MP") == VehicleMover::Ground);
  // The kind gives the same as its path.
  const VehicleKind boat = Parsed(kRoot + "Exotics/Vehicle_RHIB_SP");
  CHECK(MoverOf(boat) == VehicleMover::Water);
}

// The rotation a vehicle is given on a drive: upright, exactly the turn an upright one has always had
// (so nothing changes for a vehicle that does not tilt); its nose up with pitch, its right side down with
// bank; and its heading read back whatever it pitches and banks.
void AnAttitudeIsAHeadingAPitchAndABank() {
  const float headings[] = {0.0f, 0.5f, -1.25f, 3.0f, -3.1f, 1.5707964f};
  for (const float h : headings) {
    float level[4], turn[4];
    VehicleAttitude(h, 0, 0, level);
    HeadingRotation(h, turn);
    for (int i = 0; i < 4; ++i) CHECK(level[i] == turn[i]);
  }
  const auto rotate = [](const float q[4], const float v[3], float out[3]) {
    // v' = v + 2w (q x v) + 2 q x (q x v)
    const float t[3] = {2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]), 2 * (q[0] * v[1] - q[1] * v[0])};
    out[0] = v[0] + q[3] * t[0] + (q[1] * t[2] - q[2] * t[1]);
    out[1] = v[1] + q[3] * t[1] + (q[2] * t[0] - q[0] * t[2]);
    out[2] = v[2] + q[3] * t[2] + (q[0] * t[1] - q[1] * t[0]);
  };
  const float forward[3] = {0, 0, 1}, left[3] = {1, 0, 0};
  const float h = 0.8f, p = 0.3f, b = 0.4f;
  float q[4], f[3], l[3];
  VehicleAttitude(h, p, 0, q);
  rotate(q, forward, f);
  CHECK(Near(f[0], -std::sin(h) * std::cos(p)) && Near(f[1], std::sin(p)) && Near(f[2], -std::cos(h) * std::cos(p)));
  // Banked right: the left side goes up, the right down; the nose stays where it points.
  VehicleAttitude(h, p, b, q);
  rotate(q, left, l);
  CHECK(l[1] > 0.3f);
  float fb[3];
  rotate(q, forward, fb);
  CHECK(Near(fb[0], f[0]) && Near(fb[1], f[1]) && Near(fb[2], f[2]));
  VehicleAttitude(h, 0, -b, q);
  rotate(q, left, l);
  CHECK(l[1] < -0.3f);
  // The heading comes back through any pitch short of straight up and any bank, of q and -q alike.
  const float pitches[] = {-1.4f, -0.6f, -0.1f, 0.0f, 0.25f, 0.9f, 1.4f};
  const float banks[] = {-1.0f, -0.2f, 0.0f, 0.5f, 1.2f};
  for (const float hh : headings) {
    for (const float pp : pitches) {
      for (const float bb : banks) {
        float r[4];
        VehicleAttitude(hh, pp, bb, r);
        CHECK(HeadingApart(HeadingOfAttitude(r), hh) < 1e-4f);
        const float minus[4] = {-r[0], -r[1], -r[2], -r[3]};
        CHECK(HeadingApart(HeadingOfAttitude(minus), hh) < 1e-4f);
      }
    }
    float turn[4];
    HeadingRotation(hh, turn);
    CHECK(HeadingApart(HeadingOfAttitude(turn), HeadingOfRotation(turn)) < 1e-5f);
  }
  // Straight up it still has one.
  float up[4];
  VehicleAttitude(0.7f, 1.5707964f, 0, up);
  CHECK(std::isfinite(HeadingOfAttitude(up)) && HeadingApart(HeadingOfAttitude(up), 0.7f) < 1e-3f);
}

// A vehicle on a drive (VehicleSpot::moving) is always given where its track has it, and counts as
// there for the others: the bake keeps it clear of every still vehicle's place and of the other movers,
// so one standing in its way can only be one dragged there since, which waits.
void AMovingVehicleIsGivenItsPlace() {
  const auto spot = [](int item, float x, float z, bool moving) {
    VehicleSpot s;
    s.item = item;
    s.position[0] = x;
    s.position[2] = z;
    s.size = {6, 3};
    s.moving = moving;
    return s;
  };
  std::vector<VehicleWait> waiting;
  const std::vector<VehicleSpot> given = ClearVehicleSpots({spot(1, 0, 0, false), spot(2, 20, 0, true)}, {}, &waiting);
  CHECK(given.size() == 2 && waiting.empty());
  // The mover comes to where the still one stands: it is given its place all the same (listed first or
  // second), and the still one waits for it, held where it was only while that is clear.
  for (int order = 0; order < 2; ++order) {
    const std::vector<VehicleSpot> wanted = order == 0 ? std::vector<VehicleSpot>{spot(1, 0, 0, false), spot(2, 1, 0, true)}
                                                       : std::vector<VehicleSpot>{spot(2, 1, 0, true), spot(1, 0, 0, false)};
    const std::vector<VehicleSpot> now = ClearVehicleSpots(wanted, given, &waiting);
    bool mover = false, still = false;
    for (const VehicleSpot& s : now) {
      if (s.item == 2) mover = Near(s.position[0], 1);
      if (s.item == 1) still = true;
    }
    CHECK(mover && !still);
    CHECK(waiting.size() == 1 && waiting[0].item == 1 && waiting[0].inside == 2 && !waiting[0].held);
  }
  // A still one dragged into a mover's place waits where it was, as one dragged into a still one does.
  const std::vector<VehicleSpot> dragged = ClearVehicleSpots({spot(1, 19, 0, false), spot(2, 20, 0, true)}, given, &waiting);
  CHECK(dragged.size() == 2);
  CHECK(waiting.size() == 1 && waiting[0].item == 1 && waiting[0].inside == 2 && waiting[0].held);
  // Two movers are both given theirs (keeping them apart is the bake's).
  const std::vector<VehicleSpot> both = ClearVehicleSpots({spot(3, 0, 50, true), spot(4, 0, 51, true)}, {}, &waiting);
  CHECK(both.size() == 2 && waiting.empty());
}

namespace {

// The shelf has each group's models and the tabs as they are worked out of the kinds, and others once other kinds are set.
void TheShelfHasWhatIsWorkedOut() {
  const auto same = [](const VehicleShelf& shelf, const std::vector<VehicleKind>& kinds) {
    CHECK(shelf.empty() == kinds.empty());
    CHECK(shelf.tabs() == VehicleTabs(kinds));
    for (int group = 0; group < kVehicleGroups; ++group) {
      const std::vector<VehicleModel>& is = shelf.Of(static_cast<VehicleGroup>(group));
      const std::vector<VehicleModel> should = ModelsOf(kinds, static_cast<VehicleGroup>(group));
      CHECK_EQ(is.size(), should.size());
      for (size_t i = 0; i < is.size() && i < should.size(); ++i) {
        CHECK(is[i].model == should[i].model && is[i].title == should[i].title && is[i].group == should[i].group);
        CHECK_EQ(is[i].versions.size(), should[i].versions.size());
        for (size_t v = 0; v < is[i].versions.size() && v < should[i].versions.size(); ++v) {
          CHECK(is[i].versions[v].path == should[i].versions[v].path);
        }
      }
    }
  };
  VehicleShelf shelf;
  CHECK(shelf.empty() && shelf.Of(VehicleGroup::Cars).empty() && shelf.Of(static_cast<VehicleGroup>(kVehicleGroups)).empty());
  const std::vector<VehicleKind> war = {Parsed(kRoot + "CombatGround/Vehicle_Abrams_Team_SP", 1), Parsed(kRoot + "CombatGround/Vehicle_Abrams_SP", 2),
                                        Parsed(kRoot + "Exotics/Vehicle_TheBeast_SP", 3), Parsed(kRoot + "Planes/Vehicle_JAS39_Enemy_SP", 4)};
  shelf.Set(war);
  same(shelf, war);
  CHECK(shelf.Of(VehicleGroup::Tanks).size() == 1 && shelf.Of(VehicleGroup::Tanks)[0].versions.size() == 2);
  const std::vector<VehicleKind> city = ParseVehicleList("Planes|duster|Duster|||8.61|10.60\nSports|banshee|Banshee||\n");
  CHECK_EQ(city.size(), 2u);
  shelf.Set(city);
  same(shelf, city);
  CHECK(shelf.Of(VehicleGroup::Tanks).empty() && shelf.Of(VehicleGroup::Planes).size() == 1);
  shelf.Set({});
  same(shelf, {});
}

}  // namespace

int main() {
  TheShelfHasWhatIsWorkedOut();
  EachKindMovesAsItDoes();
  AnAttitudeIsAHeadingAPitchAndABank();
  AMovingVehicleIsGivenItsPlace();
  ThePointerReachesAVehicleUpToItsRoof();
  ANewVehicleIsNamedAfterItsModel();
  ARecordNamesItsModelAndVersion();
  AVersionReadsInWords();
  OnlyTheCampaignsVehiclesAreOffered();
  AnUnknownModelGoesByItsFolder();
  ALabelSaysModelAndVersion();
  ATabListsItsModelsWithTheirVersions();
  EveryGroupHasNames();
  TheCitysListGivesItsKinds();
  ACityPathNamesTheModelAndThePreset();
  TheCityHasItsOwnTabs();
  TheBusThatIsNeverMadeIsAnother();
  ACityVehicleHasItsMoverAndItsSize();
  TheCarriedListReads();
  ThePolicesHelicopterFlies();
  EachStaysWhereItIsListed();
  ItsTurnFacesTheHeading();
  AVehicleCoversItsGround();
  TwoVehiclesMeetWhereTheirGroundDoes();
  TheOneDraggedIntoAnotherWaits();
  return test::Finish("vehicle_kinds_tests");
}
