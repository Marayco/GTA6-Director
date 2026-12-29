#pragma once

// The kinds of vehicle the director offers, from the paths of the game's vehicle records (plugin/
// vehicles.h): "Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/CombatGround/
// Vehicle_Abrams_Team_SP" is the M1 Abrams in its Team version. The picker shows them in tabs, each tab's models
// with their versions under them.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

// The last five are the city's (GTA VI), whose kinds come from a list (ParseVehicleList below).
enum class VehicleGroup { Tanks, Helicopters, Jets, Cars, Guns, Other, Trucks, Service, Bikes, Boats, Planes };
inline constexpr int kVehicleGroups = 11;
const char* VehicleGroupTitle(VehicleGroup group);   // "Helicopters"
const char* VehicleGroupTab(VehicleGroup group);     // "Helis": short enough for a tab

struct VehicleKind {
  uint32_t id = 0;            // its key in the game's catalog: what a spawner is given
  std::string path;
  std::string model;          // "Abrams"
  std::string title;          // "M1 Abrams"
  std::string version;        // "Team", "Player, no turret"; "Standard" for the plain one
  VehicleGroup group = VehicleGroup::Other;
  int preview = -1;           // its preview cell in FrameInput::vehicle_previews (core/portrait.h); -1 when none
};

// The kind a record's path names. False for a path that is not a vehicle of the campaign's own (the
// multiplayer game's kits share the catalog: not offered, never tried).
bool ParseVehicleKind(const std::string& path, VehicleKind* out);
// "M1 Abrams" for its plain version, "M1 Abrams (Team)" for another; a path that does not parse
// gives its last part.
std::string VehicleLabel(const std::string& path);

struct VehicleModel {
  std::string model;
  std::string title;
  VehicleGroup group = VehicleGroup::Other;
  std::vector<VehicleKind> versions;   // the plain one first, then by name
};
// The models of `group` among `kinds`, by title. A kind listed twice (one key) is shown once.
std::vector<VehicleModel> ModelsOf(const std::vector<VehicleKind>& kinds, VehicleGroup group);
// The picker's tabs for these kinds, in their order: the city's eight when one of the kinds is a
// city vehicle, else the six of the war game. A tab with nothing in it is still one of them.
std::vector<VehicleGroup> VehicleTabs(const std::vector<VehicleKind>& kinds);
// The kinds as they were last read, with their tabs and each group's models: worked out when they are set, for the picker
// asks for them many times a frame.
class VehicleShelf {
 public:
  void Set(std::vector<VehicleKind> kinds);
  bool empty() const { return kinds_.empty(); }
  const std::vector<VehicleGroup>& tabs() const { return tabs_; }               // VehicleTabs
  const std::vector<VehicleModel>& Of(VehicleGroup group) const;                // ModelsOf; good until the next Set

 private:
  std::vector<VehicleKind> kinds_;
  std::vector<VehicleGroup> tabs_;
  std::array<std::vector<VehicleModel>, static_cast<size_t>(kVehicleGroups)> models_;
};

// The city's vehicles (GTA VI). The game makes a vehicle from its model's name, and a version of
// it (a police car, a taxi, a wrapped one) by a preset put on the new vehicle. The kinds are a list,
// one a line (data/vehicles.txt):
//
//     <category>|<model>|<title>|<version>|0x<preset>[|<length>|<width>]
//
// with the version and the preset empty for the model as it comes, and the model's box in metres
// when the list has it (ParseVehicleSizes below). A kind's path, which is what a film's vehicle
// keeps, says all of it: "Vehicles/<category>/<model>/<title>" and, for a version,
// "Vehicles/<category>/<model>/<title>/<version>/0x<preset>". Its id is a hash of the path. The
// categories are the game's own; the picker has them in fewer tabs (cars, trucks, service...).
// Lines that are empty, begin with '#' or cannot be read are left out, and a path listed twice.
std::vector<VehicleKind> ParseVehicleList(std::string_view text);
// The game knows the model `bus` and never gets one ready, however long it is asked for. The one it drives about with is
// `bus2`: that is made in place of it, for a film or a recording that names it, and the list leaves it out. Any other model is
// made as it is.
std::string ModelToMake(const std::string& model);
uint64_t ModelToMake(uint64_t key);   // the same by core/model_key.h
// The model's name (ModelToMake) and the preset (0 for none) a city vehicle's path names. False for any other path.
bool CityVehicle(const std::string& path, std::string* model, uint32_t* preset);
// Whether a city vehicle's path is one of this model (core/model_key.h), in whichever version of it.
bool IsOfModel(const std::string& path, uint64_t key);

// How a kind goes on a drive (core/drive_plan.h): on the ground (it rides the ground's profile and
// pitches with it), on the water (it keeps to its points' height), in the air (it flies at its points'
// heights and leans and banks), or not at all (a gun stays where it is put). By its group (tanks and cars
// on the ground, helicopters and jets in the air, guns fixed, the rest on the water), but for the models
// the director knows to go otherwise (the RHIB on the water and the drone in the air, both "Other"). A
// path that does not parse is driven on the ground. The city's: boats on the water, helicopters and
// planes in the air (GoesAs), everything else (its trailers and trains too, which are its "Other") on the ground.
enum class VehicleMover { Ground, Water, Air, Fixed };
VehicleMover MoverOf(const VehicleKind& kind);
VehicleMover MoverOf(const std::string& path);
// What a kind goes as: its group, but for the police's and the army's helicopters, jet and boats. The game keeps those in one
// folder with their cars ("Emergency & Military"), and so does the picker (VehicleKind::group). All that asks how a vehicle
// goes asks this, all that asks where it is listed the group.
VehicleGroup GoesAs(const VehicleKind& kind);
// Whether a path is one of those. The directors up to 0.2.9 took them for cars (core/drive.h Drive::as_a_car).
bool ListedAmongCars(const std::string& path);
// Whether it is a boat or an aircraft, wherever the list has it.
bool SwimsOrFlies(const std::string& path);
// Whether the game takes a vehicle of this kind along a drawn drive: one on wheels, a boat, a helicopter or a
// plane, which its physics carry by the speed it is given each tick as they carry a car. Not a gun.
bool CityDrivenKind(const std::string& path);
// Whether a kind is one of the motorcycles and bicycles: they lean into their bends and rear up.
bool LeansToTurn(const std::string& path);
// Whether a city vehicle is one of the drones its list has among the planes (the DZY 80 and 200): a plane
// shorter than kCityDroneLongest, by the list's sizes (KnowVehicleSizes). It flies as a drone does.
inline constexpr float kCityDroneLongest = 3.0f;
bool IsCityDrone(const std::string& path);

// A name for a new vehicle of the film: `title`, then "title 2", "title 3"... past those `taken`.
std::string NewVehicleName(const std::vector<std::string>& taken, const std::string& title);

// How much ground a vehicle covers, in metres: its length (front to back, the gun and the rotors
// included) and its width (a helicopter's turning rotor). Published figures of the real vehicles,
// not read from the game; a model not known by its group's typical size. A guide for the ring in the
// picture and for keeping two of the film's vehicles out of each other (live 2026-12-09: an F-16 made
// across a Marauder blew up, and the blast set the yard on fire).
struct VehicleSize {
  float length = 0;
  float width = 0;
};
VehicleSize VehicleSizeOf(const std::string& path);
// The boxes the list of the city's vehicles gives (ParseVehicleList's lines with a length and a
// width), by model. Given to KnowVehicleSizes once, when the list is read, VehicleSizeOf answers
// with them for the city's kinds; a model without one has its group's typical size.
struct VehicleModelSize {
  std::string model;
  VehicleSize size;
};
std::vector<VehicleModelSize> ParseVehicleSizes(std::string_view text);
void KnowVehicleSizes(const std::vector<VehicleModelSize>& sizes);
// Its four corners on the ground (x z, front left, front right, back right, back left), around the
// middle at `position`, turned to `heading` (radians).
void VehicleFootprint(const float position[3], float heading, VehicleSize size, float corners[8]);
// Whether two vehicles' ground would come within `clearance` metres of each other. Ones far apart in
// height (a helicopter over a tank, a car on a bridge) do not meet.
inline constexpr float kVehicleClearance = 0.5f;
inline constexpr float kVehicleApartInHeight = 4.0f;
bool VehiclesOverlap(const float a[3], float a_heading, VehicleSize a_size, const float b[3], float b_heading,
                     VehicleSize b_size, float clearance = kVehicleClearance);
// Whether the point (x z) on the ground is on the vehicle's ground, `margin` metres around it.
bool OnVehicleFootprint(const float point[3], const float position[3], float heading, VehicleSize size, float margin);

// The places the keeper is given for the film's vehicles. Each where the film has it, unless that is
// inside another's: then where it was given last (`given`; that place was clear), else nowhere yet.
// The vehicles that did not move keep their places first, so the one dragged into another is the one
// that waits; and where each of the others that moved was given last counts as taken until the next
// pass (it stands there until the keeper moves it), so one that already waits never takes the place
// of one that was dragged. `waiting` gets each that is not where the film has it, with the item it
// would meet.
//
// A vehicle on a drive (`moving`, at its track's pose for this moment) is always given its place and
// counts as standing there for the others: the bake of the drives (core/drive_plan.h BakeDrives) keeps a
// mover clear of every still vehicle's place and of the other movers, so a still one in its way can only
// be one dragged there, and that one waits.
struct VehicleSpot {
  int item = 0;
  float position[3] = {0, 0, 0};
  float heading = 0;   // radians
  VehicleSize size;
  bool moving = false;
  std::string recording;   // the one it drives as in (core/recording.h); two of the same never keep each other waiting
};
struct VehicleWait {
  int item = 0;
  int inside = 0;      // the item it would stand inside
  bool held = false;   // it stays at the place it was given last; false: not made until it is clear
};
std::vector<VehicleSpot> ClearVehicleSpots(const std::vector<VehicleSpot>& wanted, const std::vector<VehicleSpot>& given,
                                           std::vector<VehicleWait>* waiting);

// How near the line of sight from `origin` along `direction` (of length 1; only ahead of the origin)
// comes to the upright from `base` up to `height` metres: a vehicle seen at its roof is as near the
// pointer as one seen at its wheels. `along`: how far along the line that is.
float DistanceToUpright(const float origin[3], const float direction[3], const float base[3], float height, float* along);
// How far along that line of sight a press means the vehicle at `position`, turned to `heading` (radians): one near its
// upright middle, or on its ground. Below 0 for none.
inline constexpr float kVehicleUpright = 2.6f;   // metres that middle reaches up
float VehicleHit(VehicleSize size, const float position[3], float heading, const float origin[3], const float direction[3]);

// Where a vehicle's origin rests above the ground it stands on (measured live 2026-12-09: 0.07 to
// 0.1 m for an Abrams, a CV90 and a UH-60 settled by the game).
inline constexpr float kVehicleRest = 0.08f;

// The turn its motion machine keeps (x y z w), as an actor's (core/cast HeadingRotation).
void VehicleTurn(float heading, float out[4]);
// The same turn leaning on a drive (x y z w): `heading` as VehicleTurn's, then its nose up by `pitch` and
// its right side down by `bank` (radians). Its local axes are left, up and forward (+Z): it looks along
// (-sin h cos p, sin p, -cos h cos p). Exactly VehicleTurn's at no pitch and no bank.
void VehicleAttitude(float heading, float pitch, float bank, float out[4]);
// The angles of such a turn. With its nose straight up or down heading and bank are one: then all of it is the heading.
void AngleOfAttitude(const float rotation[4], float* heading, float* pitch, float* bank);

// A vehicle that rolls over goes from one set of angles to a quite different one within a frame (a half turn of heading
// and of bank as its nose passes the vertical), so what lies between two attitudes, and what takes one to the other, is
// worked out from the turns themselves. The angles here are a vehicle's as the game gives them: rise, lean, heading.

// `share` of the way (0 to 1) from one to the other.
void AttitudeBetween(const float from[3], const float to[3], double share, float out[3]);
// The turn from one to the other, the short way: about the game's axes (its z up), its length the angle (radians).
void TurnBetween(const float from[3], const float to[3], float turn[3]);
// Turned on from there by such a turn.
void TurnedBy(const float from[3], const float turn[3], float out[3]);
// It leans or rises so far that its springs and tyres have no say in it: it rolls over, stands on its nose, lies.
bool Tumbles(const float angles[3]);
// The heading of a turn, upright or leaning (q and -q alike): the way its nose points along the ground,
// whatever it pitches and banks; straight up or down, the way its left side gives. For an upright turn,
// core/cast HeadingOfRotation's.
float HeadingOfAttitude(const float q[4]);

}  // namespace gta6d
