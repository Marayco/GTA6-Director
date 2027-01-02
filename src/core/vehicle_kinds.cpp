#include "core/vehicle_kinds.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>

#include "core/cast.h"
#include "core/model_key.h"

namespace gta6d {
namespace {

// The campaign's vehicle records sit under this folder, in folders by use (CombatGround, Planes...).
constexpr const char* kCampaignFolder = "/Vehicles/CustomazationAssets/";

// How a model goes on a drive when not as its group does (MoverOf).
enum class Goes { ByGroup, Water, Air };

struct Model {
  const char* token;   // as the record's name has it, after "Vehicle_"
  const char* title;
  VehicleGroup group;
  float length;        // metres, published figures of the real vehicle (VehicleSize)
  float width;
  Goes goes = Goes::ByGroup;
};
// The campaign's models (the Prologue's catalog, read live 2026-12-09), by what they are rather than
// the folder the game keeps them in: The Beast is among its "Exotics" with the boat. Lengths with the
// gun forward and the rotors turning; widths of a helicopter its rotor's.
constexpr Model kModels[] = {
    {"AAV7A1", "AAV-7A1", VehicleGroup::Tanks, 7.9f, 3.3f},
    {"Abrams", "M1 Abrams", VehicleGroup::Tanks, 9.8f, 3.7f},
    {"Bradley", "M2 Bradley", VehicleGroup::Tanks, 6.6f, 3.6f},
    {"CV90", "CV90", VehicleGroup::Tanks, 7.0f, 3.2f},
    {"Cheetah", "Cheetah", VehicleGroup::Tanks, 7.7f, 3.7f},
    {"Gepard", "Gepard", VehicleGroup::Tanks, 7.7f, 3.7f},
    {"Leopard", "Leopard 2", VehicleGroup::Tanks, 10.0f, 3.8f},
    {"AH64E", "AH-64E Apache", VehicleGroup::Helicopters, 17.7f, 14.6f},
    {"AH6M", "AH-6M Little Bird", VehicleGroup::Helicopters, 9.9f, 8.3f},
    {"MH6M", "MH-6M Little Bird", VehicleGroup::Helicopters, 9.9f, 8.3f},
    {"Eurocopter", "Eurocopter", VehicleGroup::Helicopters, 13.0f, 11.0f},
    {"MH47", "MH-47 Chinook", VehicleGroup::Helicopters, 30.1f, 18.3f},
    {"UH60", "UH-60 Black Hawk", VehicleGroup::Helicopters, 19.8f, 16.4f},
    {"F16", "F-16", VehicleGroup::Jets, 15.1f, 10.0f},
    {"JAS39", "JAS 39 Gripen", VehicleGroup::Jets, 14.1f, 8.4f},
    {"Flyer60", "Flyer 60", VehicleGroup::Cars, 5.3f, 2.0f},
    {"Marauder", "Marauder", VehicleGroup::Cars, 6.5f, 2.7f},
    {"QuadBike", "Quad bike", VehicleGroup::Cars, 2.1f, 1.2f},
    {"TheBeast", "The Beast", VehicleGroup::Cars, 5.5f, 2.0f},
    {"Vector", "Vector", VehicleGroup::Cars, 4.8f, 2.0f},
    {"BGM-71TOW", "TOW launcher", VehicleGroup::Guns, 2.0f, 1.5f},
    {"GDF009", "GDF-009", VehicleGroup::Guns, 7.8f, 4.0f},
    {"M2MG", "M2 machine gun", VehicleGroup::Guns, 1.7f, 1.0f},
    {"RHIB", "RHIB boat", VehicleGroup::Other, 11.0f, 3.4f, Goes::Water},
    {"Drone", "Drone", VehicleGroup::Other, 1.0f, 1.0f, Goes::Air},
};

// A model's size when it is not in kModels: its group's typical one.
VehicleSize SizeOfGroup(VehicleGroup group) {
  switch (group) {
    case VehicleGroup::Tanks: return {8.0f, 3.6f};
    case VehicleGroup::Helicopters: return {16.0f, 14.0f};
    case VehicleGroup::Jets: return {15.0f, 10.0f};
    case VehicleGroup::Cars: return {5.5f, 2.4f};
    case VehicleGroup::Guns: return {3.0f, 2.0f};
    case VehicleGroup::Trucks: return {5.6f, 2.2f};
    case VehicleGroup::Service: return {5.5f, 2.2f};
    case VehicleGroup::Bikes: return {2.2f, 0.9f};
    case VehicleGroup::Boats: return {8.0f, 2.8f};
    case VehicleGroup::Planes: return {15.0f, 14.0f};
    case VehicleGroup::Other: break;
  }
  return {6.0f, 3.0f};
}

// --- the city's vehicles -------------------------------------------------------------------------

constexpr const char* kCityRoot = "Vehicles/";

// The game's own categories, in the picker's tabs.
struct Category {
  const char* name;
  VehicleGroup group;
};
constexpr Category kCategories[] = {
    {"Coupes & Sedans", VehicleGroup::Cars},      {"Muscle", VehicleGroup::Cars},
    {"Sports", VehicleGroup::Cars},               {"Sports Classics", VehicleGroup::Cars},
    {"Super", VehicleGroup::Cars},                {"SUVs & Pickups", VehicleGroup::Trucks},
    {"Off-Road", VehicleGroup::Trucks},           {"Vans & Buses", VehicleGroup::Trucks},
    {"Industrial & Utility", VehicleGroup::Trucks}, {"Emergency & Military", VehicleGroup::Service},
    {"Motorcycles & Bicycles", VehicleGroup::Bikes}, {"Boats", VehicleGroup::Boats},
    {"Helicopters", VehicleGroup::Helicopters},   {"Planes", VehicleGroup::Planes},
    {"Trailers & Trains", VehicleGroup::Other},
};

bool IsCityPath(const std::string& path) { return path.rfind(kCityRoot, 0) == 0; }

// The models that are something else than the category the game has them in says (GoesAs): all of them are among "Emergency &
// Military". The Crake's name does not say it: it has the parts that helicopters alone have.
struct Listed {
  const char* model;
  VehicleGroup is;
};
constexpr Listed kAmongTheCars[] = {
    {"cargobob", VehicleGroup::Helicopters}, {"crake", VehicleGroup::Helicopters}, {"polmav", VehicleGroup::Helicopters},
    {"valkyrie", VehicleGroup::Helicopters}, {"lazer", VehicleGroup::Planes},      {"coastguard", VehicleGroup::Boats},
};

// The city's helicopters and planes are a little smaller than the war's.
VehicleSize SizeOfCityGroup(VehicleGroup group) {
  switch (group) {
    case VehicleGroup::Cars: return {4.8f, 2.0f};
    case VehicleGroup::Helicopters: return {13.0f, 11.0f};
    case VehicleGroup::Other: return {10.0f, 2.6f};
    default: break;
  }
  return SizeOfGroup(group);
}

bool ParsePreset(const std::string& text, uint32_t* out) {
  if (text.size() < 3 || text.size() > 10 || text[0] != '0' || (text[1] != 'x' && text[1] != 'X')) return false;
  char* end = nullptr;
  const unsigned long long value = std::strtoull(text.c_str() + 2, &end, 16);
  if (!end || *end != 0 || value == 0 || value > 0xFFFFFFFFull) return false;
  *out = static_cast<uint32_t>(value);
  return true;
}

// The words of a version, in the order the record's name has them. Mission tags ("M05") say only
// where the game uses it and are left out.
struct Word {
  const char* token;
  const char* text;
};
constexpr Word kWords[] = {
    {"Enemy", "Enemy"},
    {"Team", "Team"},
    {"Squad", "Squad"},
    {"Player", "Player"},
    {"NoTurret", "no turret"},
    {"PersistentWreck", "wreck"},
    {"LightsOn", "lights on"},
    {"Cine", "cinematic"},
    {"MarineOne", "Marine One"},
    {"NightRaid", "night raid"},
    {"CarChase", "car chase"},
    {"Exotic", ""},
};

bool IsMissionTag(const std::string& token) {
  return token.size() == 3 && token[0] == 'M' && std::isdigit(static_cast<unsigned char>(token[1])) &&
         std::isdigit(static_cast<unsigned char>(token[2]));
}

std::vector<std::string> Split(const std::string& text, char by) {
  std::vector<std::string> out;
  size_t from = 0;
  while (true) {
    const size_t at = text.find(by, from);
    out.push_back(text.substr(from, at == std::string::npos ? std::string::npos : at - from));
    if (at == std::string::npos) break;
    from = at + 1;
  }
  return out;
}

std::string LastPart(const std::string& path) {
  const size_t slash = path.find_last_of('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

// Where a kind goes when its model is not in kModels: by the folder the game keeps it in.
VehicleGroup GroupOfFolder(const std::string& path) {
  const auto in = [&](const char* folder) { return path.find(folder) != std::string::npos; };
  if (in("/CombatGround/")) return VehicleGroup::Tanks;
  if (in("/CombatAir/") || in("/TransportAir/")) return VehicleGroup::Helicopters;
  if (in("/Planes/")) return VehicleGroup::Jets;
  if (in("/TransportGround/")) return VehicleGroup::Cars;
  if (in("/Stationary/")) return VehicleGroup::Guns;
  return VehicleGroup::Other;
}

}  // namespace

const char* VehicleGroupTitle(VehicleGroup group) {
  switch (group) {
    case VehicleGroup::Trucks: return "Trucks, vans and utility";
    case VehicleGroup::Service: return "Emergency and military";
    case VehicleGroup::Bikes: return "Bikes";
    case VehicleGroup::Boats: return "Boats";
    case VehicleGroup::Planes: return "Planes";
    case VehicleGroup::Tanks: return "Tanks";
    case VehicleGroup::Helicopters: return "Helicopters";
    case VehicleGroup::Jets: return "Jets";
    case VehicleGroup::Cars: return "Cars";
    case VehicleGroup::Guns: return "Guns";
    case VehicleGroup::Other: return "Other";
  }
  return "Other";
}

const char* VehicleGroupTab(VehicleGroup group) {
  switch (group) {
    case VehicleGroup::Helicopters: return "Helis";
    case VehicleGroup::Trucks: return "Trucks";
    case VehicleGroup::Service: return "Service";
    default: break;
  }
  return VehicleGroupTitle(group);
}

std::vector<VehicleGroup> VehicleTabs(const std::vector<VehicleKind>& kinds) {
  const bool city = std::any_of(kinds.begin(), kinds.end(), [](const VehicleKind& kind) { return IsCityPath(kind.path); });
  if (city) {
    return {VehicleGroup::Cars,  VehicleGroup::Trucks,      VehicleGroup::Service, VehicleGroup::Bikes,
            VehicleGroup::Boats, VehicleGroup::Helicopters, VehicleGroup::Planes,  VehicleGroup::Other};
  }
  return {VehicleGroup::Tanks, VehicleGroup::Helicopters, VehicleGroup::Jets,
          VehicleGroup::Cars,  VehicleGroup::Guns,        VehicleGroup::Other};
}

namespace {

constexpr char kNeverMade[] = "bus", kMadeForIt[] = "bus2";

// "Vehicles/<category>/<model>/<title>[/<version>/0x<preset>]".
bool ParseCityKind(const std::string& path, VehicleKind* out, uint32_t* preset) {
  const std::vector<std::string> parts = Split(path, '/');
  if (parts.size() != 4 && parts.size() != 6) return false;
  for (const std::string& part : parts) {
    if (part.empty()) return false;
  }
  if (parts[0] + "/" != kCityRoot) return false;
  VehicleKind kind;
  bool known = false;
  for (const Category& category : kCategories) {
    if (parts[1] != category.name) continue;
    kind.group = category.group;
    known = true;
  }
  if (!known) return false;
  uint32_t put = 0;
  if (parts.size() == 6 && !ParsePreset(parts[5], &put)) return false;
  kind.path = path;
  kind.id = Joaat(path);
  kind.model = ModelToMake(parts[2]);
  kind.title = parts[3];
  kind.version = parts.size() == 6 ? parts[4] : "Standard";
  *out = kind;
  if (preset) *preset = put;
  return true;
}

}  // namespace

std::string ModelToMake(const std::string& model) {
  return model.size() + 1 == sizeof kNeverMade && ModelKey(model) == ModelKey(kNeverMade) ? kMadeForIt : model;
}

uint64_t ModelToMake(uint64_t key) { return key == ModelKey(kNeverMade) ? ModelKey(kMadeForIt) : key; }

std::vector<VehicleKind> ParseVehicleList(std::string_view text) {
  std::vector<VehicleKind> kinds;
  size_t from = 0;
  while (from < text.size()) {
    size_t end = text.find('\n', from);
    if (end == std::string_view::npos) end = text.size();
    std::string line(text.substr(from, end - from));
    from = end + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    const std::vector<std::string> cells = Split(line, '|');
    if ((cells.size() != 5 && cells.size() != 7) || cells[3].empty() != cells[4].empty()) continue;
    if (ModelToMake(cells[1]) != cells[1]) continue;
    std::string path = std::string(kCityRoot) + cells[0] + "/" + cells[1] + "/" + cells[2];
    if (!cells[3].empty()) path += "/" + cells[3] + "/" + cells[4];
    VehicleKind kind;
    if (!ParseCityKind(path, &kind, nullptr)) continue;
    const bool listed = std::any_of(kinds.begin(), kinds.end(), [&](const VehicleKind& k) { return k.path == kind.path; });
    if (!listed) kinds.push_back(std::move(kind));
  }
  return kinds;
}

namespace {

std::shared_mutex g_sizes_lock;
std::unordered_map<std::string, VehicleSize> g_city_sizes;   // by model

bool Metres(const std::string& text, float* out) {
  char* end = nullptr;
  const double value = std::strtod(text.c_str(), &end);
  if (text.empty() || !end || *end != 0 || !(value > 0.05 && value < 200.0)) return false;
  *out = static_cast<float>(value);
  return true;
}

}  // namespace

std::vector<VehicleModelSize> ParseVehicleSizes(std::string_view text) {
  std::vector<VehicleModelSize> sizes;
  size_t from = 0;
  while (from < text.size()) {
    size_t end = text.find('\n', from);
    if (end == std::string_view::npos) end = text.size();
    std::string line(text.substr(from, end - from));
    from = end + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    const std::vector<std::string> cells = Split(line, '|');
    VehicleModelSize one;
    if (cells.size() != 7 || cells[1].empty() || !Metres(cells[5], &one.size.length) || !Metres(cells[6], &one.size.width)) continue;
    one.model = cells[1];
    const bool listed = std::any_of(sizes.begin(), sizes.end(), [&](const VehicleModelSize& s) { return s.model == one.model; });
    if (!listed) sizes.push_back(std::move(one));
  }
  return sizes;
}

void KnowVehicleSizes(const std::vector<VehicleModelSize>& sizes) {
  std::unique_lock<std::shared_mutex> lock(g_sizes_lock);
  g_city_sizes.clear();
  for (const VehicleModelSize& one : sizes) g_city_sizes[one.model] = one.size;
}

bool CityVehicle(const std::string& path, std::string* model, uint32_t* preset) {
  VehicleKind kind;
  uint32_t put = 0;
  if (!IsCityPath(path) || !ParseCityKind(path, &kind, &put)) return false;
  if (model) *model = kind.model;
  if (preset) *preset = put;
  return true;
}

bool IsOfModel(const std::string& path, uint64_t key) {
  std::string model;
  return CityVehicle(path, &model, nullptr) && ModelKey(model) == ModelToMake(key);
}

bool ParseVehicleKind(const std::string& path, VehicleKind* out) {
  if (IsCityPath(path)) return ParseCityKind(path, out, nullptr);
  if (path.find(kCampaignFolder) == std::string::npos) return false;
  std::string name = LastPart(path);
  if (name.rfind("Vehicle_", 0) != 0) return false;
  name = name.substr(std::strlen("Vehicle_"));
  const std::vector<std::string> tokens = Split(name, '_');
  if (tokens.empty() || tokens[0].empty()) return false;
  VehicleKind kind;
  kind.path = path;
  kind.model = tokens[0];
  kind.title = tokens[0];
  kind.group = GroupOfFolder(path);
  for (const Model& model : kModels) {
    if (kind.model == model.token) {
      kind.title = model.title;
      kind.group = model.group;
    }
  }
  std::string version;
  for (size_t i = 1; i < tokens.size(); ++i) {
    const std::string& token = tokens[i];
    if (token.empty() || token == "SP" || IsMissionTag(token)) continue;
    std::string text = token;
    for (const Word& word : kWords) {
      if (token == word.token) text = word.text;
    }
    if (text.empty()) continue;
    if (!version.empty()) version += ", ";
    version += text;
  }
  if (version.empty()) {
    version = "Standard";
  } else {
    version[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(version[0])));
  }
  kind.version = version;
  *out = kind;
  return true;
}

std::string VehicleLabel(const std::string& path) {
  VehicleKind kind;
  if (!ParseVehicleKind(path, &kind)) return LastPart(path);
  return kind.version == "Standard" ? kind.title : kind.title + " (" + kind.version + ")";
}

std::vector<VehicleModel> ModelsOf(const std::vector<VehicleKind>& kinds, VehicleGroup group) {
  std::vector<VehicleModel> models;
  for (const VehicleKind& kind : kinds) {
    if (kind.group != group) continue;
    auto found = std::find_if(models.begin(), models.end(), [&](const VehicleModel& m) { return m.model == kind.model; });
    if (found == models.end()) {
      VehicleModel model;
      model.model = kind.model;
      model.title = kind.title;
      model.group = kind.group;
      models.push_back(model);
      found = models.end() - 1;
    }
    const bool known = std::any_of(found->versions.begin(), found->versions.end(),
                                   [&](const VehicleKind& v) { return v.id == kind.id; });
    if (!known) found->versions.push_back(kind);
  }
  for (VehicleModel& model : models) {
    std::stable_sort(model.versions.begin(), model.versions.end(), [](const VehicleKind& a, const VehicleKind& b) {
      const bool a_plain = a.version == "Standard", b_plain = b.version == "Standard";
      if (a_plain != b_plain) return a_plain;
      return a.version < b.version;
    });
  }
  std::sort(models.begin(), models.end(), [](const VehicleModel& a, const VehicleModel& b) { return a.title < b.title; });
  return models;
}

void VehicleShelf::Set(std::vector<VehicleKind> kinds) {
  kinds_ = std::move(kinds);
  tabs_ = VehicleTabs(kinds_);
  for (size_t group = 0; group < models_.size(); ++group) models_[group] = ModelsOf(kinds_, static_cast<VehicleGroup>(group));
}

const std::vector<VehicleModel>& VehicleShelf::Of(VehicleGroup group) const {
  static const std::vector<VehicleModel> none;
  const size_t at = static_cast<size_t>(group);
  return at < models_.size() ? models_[at] : none;
}

std::string NewVehicleName(const std::vector<std::string>& taken, const std::string& title) {
  const std::string base = title.empty() ? std::string("Vehicle") : title;
  const auto used = [&](const std::string& name) { return std::find(taken.begin(), taken.end(), name) != taken.end(); };
  if (!used(base)) return base;
  for (int number = 2;; ++number) {
    const std::string name = base + " " + std::to_string(number);
    if (!used(name)) return name;
  }
}

float DistanceToUpright(const float origin[3], const float direction[3], const float base[3], float height, float* along) {
  // The nearest points of the two lines, taken in turn onto the ray and the upright: both are convex,
  // so a few rounds come to the nearest pair.
  const float w[3] = {origin[0] - base[0], origin[1] - base[1], origin[2] - base[2]};
  const float dy = direction[1];
  const float wd = w[0] * direction[0] + w[1] * direction[1] + w[2] * direction[2];
  const float lean = 1.0f - dy * dy;   // 0 for a line of sight straight up or down
  float s = lean > 1e-6f ? (dy * w[1] - wd) / lean : 0.0f;
  float t = 0;
  for (int round = 0; round < 6; ++round) {
    s = std::max(0.0f, s);
    t = std::min(std::max(w[1] + s * dy, 0.0f), std::max(0.0f, height));
    s = std::max(0.0f, t * dy - wd);
  }
  t = std::min(std::max(w[1] + s * dy, 0.0f), std::max(0.0f, height));
  const float gap[3] = {origin[0] + s * direction[0] - base[0], origin[1] + s * direction[1] - base[1] - t,
                        origin[2] + s * direction[2] - base[2]};
  if (along) *along = s;
  return std::sqrt(gap[0] * gap[0] + gap[1] * gap[1] + gap[2] * gap[2]);
}

void VehicleTurn(float heading, float out[4]) { HeadingRotation(heading, out); }

VehicleGroup GoesAs(const VehicleKind& kind) {
  if (!IsCityPath(kind.path)) return kind.group;
  for (const Listed& one : kAmongTheCars) {
    if (kind.model == one.model) return one.is;
  }
  return kind.group;
}

bool ListedAmongCars(const std::string& path) {
  VehicleKind kind;
  return ParseVehicleKind(path, &kind) && GoesAs(kind) != kind.group;
}

VehicleMover MoverOf(const VehicleKind& kind) {
  if (IsCityPath(kind.path)) {
    switch (GoesAs(kind)) {
      case VehicleGroup::Boats: return VehicleMover::Water;
      case VehicleGroup::Helicopters:
      case VehicleGroup::Planes: return VehicleMover::Air;
      default: return VehicleMover::Ground;
    }
  }
  for (const Model& model : kModels) {
    if (kind.model != model.token) continue;
    if (model.goes == Goes::Water) return VehicleMover::Water;
    if (model.goes == Goes::Air) return VehicleMover::Air;
  }
  switch (kind.group) {
    case VehicleGroup::Tanks:
    case VehicleGroup::Cars: return VehicleMover::Ground;
    case VehicleGroup::Helicopters:
    case VehicleGroup::Jets: return VehicleMover::Air;
    case VehicleGroup::Guns: return VehicleMover::Fixed;
    case VehicleGroup::Other: return VehicleMover::Water;
    case VehicleGroup::Boats: return VehicleMover::Water;
    case VehicleGroup::Planes: return VehicleMover::Air;
    case VehicleGroup::Trucks:
    case VehicleGroup::Service:
    case VehicleGroup::Bikes: return VehicleMover::Ground;
  }
  return VehicleMover::Ground;
}

VehicleMover MoverOf(const std::string& path) {
  VehicleKind kind;
  if (!ParseVehicleKind(path, &kind)) return VehicleMover::Ground;
  return MoverOf(kind);
}

bool SwimsOrFlies(const std::string& path) {
  const VehicleMover goes = MoverOf(path);
  return goes == VehicleMover::Water || goes == VehicleMover::Air;
}

bool CityDrivenKind(const std::string& path) {
  VehicleKind kind;
  if (!ParseVehicleKind(path, &kind)) return false;
  return MoverOf(kind) != VehicleMover::Fixed;
}

bool LeansToTurn(const std::string& path) {
  VehicleKind kind;
  if (!ParseVehicleKind(path, &kind) || kind.group != VehicleGroup::Bikes) return false;
  // Four-wheeled mobility scooters and wheelchairs are listed under Motorcycles & Bicycles,
  // but stay upright instead of leaning into turns.
  return kind.model != "wheelchair" && kind.model != "mobilityscooter";
}

bool IsCityDrone(const std::string& path) {
  VehicleKind kind;
  if (!IsCityPath(path) || !ParseVehicleKind(path, &kind) || kind.group != VehicleGroup::Planes) return false;
  return VehicleSizeOf(path).length < kCityDroneLongest;
}

void VehicleAttitude(float heading, float pitch, float bank, float out[4]) {
  if (pitch == 0 && bank == 0) {
    HeadingRotation(heading, out);   // exactly the upright turn
    return;
  }
  // The turn about the vertical (HeadingRotation's: heading + pi), then the nose up about its left axis
  // (a turn of -pitch: its forward (0, 0, 1) goes to (0, sin p, cos p)), then the right side down about
  // its forward axis (its left (1, 0, 0) goes to (cos b, sin b, 0)).
  const double yaw = (static_cast<double>(heading) + 3.14159265358979323846) / 2, up = -static_cast<double>(pitch) / 2,
               roll = static_cast<double>(bank) / 2;
  const double y[4] = {0, std::sin(yaw), 0, std::cos(yaw)};
  const double x[4] = {std::sin(up), 0, 0, std::cos(up)};
  const double z[4] = {0, 0, std::sin(roll), std::cos(roll)};
  // Hamilton products (x y z w): a then b.
  const auto times = [](const double a[4], const double b[4], double r[4]) {
    r[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    r[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    r[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    r[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
  };
  double yx[4], q[4];
  times(y, x, yx);
  times(yx, z, q);
  for (int i = 0; i < 4; ++i) out[i] = static_cast<float>(q[i]);
}

void AngleOfAttitude(const float rotation[4], float* heading, float* pitch, float* bank) {
  const double x = rotation[0], y = rotation[1], z = rotation[2], w = rotation[3];
  // Its forward (0, 0, 1), its left (1, 0, 0) and how far up its up (0, 1, 0) points, in the world.
  const double forward[3] = {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)};
  const double left[3] = {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)};
  const double up = 1 - 2 * (x * x + z * z);
  *pitch = static_cast<float>(std::asin(std::clamp(forward[1], -1.0, 1.0)));
  if (std::hypot(forward[0], forward[2]) < 1e-4) {
    *bank = 0;
    *heading = static_cast<float>(std::atan2(left[2], -left[0]));
    return;
  }
  *heading = static_cast<float>(std::atan2(-forward[0], -forward[2]));
  *bank = static_cast<float>(std::atan2(left[1], up));
}

namespace {

constexpr double kFullTurn = 6.283185307179586;

// Angles further apart than this are not blended one by one (radians).
constexpr double kAnglesApart = 0.5;

void RotationOf(const float angles[3], double out[4]) {
  float q[4];
  VehicleAttitude(angles[2], angles[0], angles[1], q);
  const double length = std::sqrt(static_cast<double>(q[0]) * q[0] + static_cast<double>(q[1]) * q[1] +
                                  static_cast<double>(q[2]) * q[2] + static_cast<double>(q[3]) * q[3]);
  for (int i = 0; i < 4; ++i) out[i] = q[i] / length;
}

}  // namespace

void TurnBetween(const float from[3], const float to[3], float turn[3]) {
  double a[4], b[4];
  RotationOf(from, a);
  RotationOf(to, b);
  // b * conj(a), about the world's axes.
  double d[4] = {-b[3] * a[0] + b[0] * a[3] - b[1] * a[2] + b[2] * a[1], -b[3] * a[1] + b[0] * a[2] + b[1] * a[3] - b[2] * a[0],
                 -b[3] * a[2] - b[0] * a[1] + b[1] * a[0] + b[2] * a[3], b[3] * a[3] + b[0] * a[0] + b[1] * a[1] + b[2] * a[2]};
  if (d[3] < 0) {
    for (double& part : d) part = -part;
  }
  const double sine = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
  const double by = sine > 1e-9 ? 2 * std::atan2(sine, d[3]) / sine : 2;
  // The game's x, y and z are the world's x, -z and y.
  turn[0] = static_cast<float>(d[0] * by);
  turn[1] = static_cast<float>(-d[2] * by);
  turn[2] = static_cast<float>(d[1] * by);
}

void TurnedBy(const float from[3], const float turn[3], float out[3]) {
  const double angle = std::sqrt(static_cast<double>(turn[0]) * turn[0] + static_cast<double>(turn[1]) * turn[1] +
                                 static_cast<double>(turn[2]) * turn[2]);
  if (angle < 1e-9) {
    for (int i = 0; i < 3; ++i) out[i] = from[i];
    return;
  }
  const double by = std::sin(angle / 2) / angle;
  const double a[4] = {turn[0] * by, turn[2] * by, -turn[1] * by, std::cos(angle / 2)};
  double b[4];
  RotationOf(from, b);
  const float q[4] = {static_cast<float>(a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1]),
                      static_cast<float>(a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0]),
                      static_cast<float>(a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3]),
                      static_cast<float>(a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2])};
  AngleOfAttitude(q, &out[2], &out[0], &out[1]);
}

void AttitudeBetween(const float from[3], const float to[3], double share, float out[3]) {
  double apart[3];
  bool near_by = true;
  for (int i = 0; i < 3; ++i) {
    apart[i] = std::remainder(static_cast<double>(to[i]) - from[i], kFullTurn);
    near_by = near_by && std::fabs(apart[i]) < kAnglesApart;
  }
  if (near_by) {
    for (int i = 0; i < 3; ++i) out[i] = static_cast<float>(std::remainder(from[i] + apart[i] * share, kFullTurn));
    return;
  }
  float turn[3];
  TurnBetween(from, to, turn);
  for (float& part : turn) part = static_cast<float>(part * share);
  TurnedBy(from, turn, out);
}

bool Tumbles(const float angles[3]) {
  const auto tips = [](float angle) { return std::fabs(std::remainder(static_cast<double>(angle), kFullTurn)) > 0.7; };
  return tips(angles[0]) || tips(angles[1]);   // 40 degrees: no road is as steep
}

float HeadingOfAttitude(const float q[4]) {
  // Its forward and left axes, in a form that does not need q to be of length 1.
  const double x = q[0], y = q[1], z = q[2], w = q[3];
  const double fx = 2 * (x * z + w * y), fz = w * w - x * x - y * y + z * z;
  const double scale = x * x + y * y + z * z + w * w;
  if (fx * fx + fz * fz > 1e-8 * scale * scale) return static_cast<float>(std::atan2(-fx, -fz));
  // Straight up or down: the way its left side gives (left is (-cos h, 0, sin h) for an upright turn).
  const double lx = w * w + x * x - y * y - z * z, lz = 2 * (x * z - w * y);
  return static_cast<float>(std::atan2(lz, -lx));
}

VehicleSize VehicleSizeOf(const std::string& path) {
  VehicleKind kind;
  if (!ParseVehicleKind(path, &kind)) return SizeOfGroup(VehicleGroup::Other);
  if (IsCityPath(path)) {
    std::shared_lock<std::shared_mutex> lock(g_sizes_lock);
    const auto known = g_city_sizes.find(kind.model);
    return known == g_city_sizes.end() ? SizeOfCityGroup(GoesAs(kind)) : known->second;
  }
  for (const Model& model : kModels) {
    if (kind.model == model.token) return {model.length, model.width};
  }
  return SizeOfGroup(kind.group);
}

void VehicleFootprint(const float position[3], float heading, VehicleSize size, float corners[8]) {
  // Forward (-sin h, -cos h) on x z, right (cos h, -sin h).
  const float fx = -std::sin(heading), fz = -std::cos(heading);
  const float rx = std::cos(heading), rz = -std::sin(heading);
  const float l = size.length * 0.5f, w = size.width * 0.5f;
  const float along[4] = {l, l, -l, -l};
  const float side[4] = {-w, w, w, -w};
  for (int i = 0; i < 4; ++i) {
    corners[i * 2] = position[0] + fx * along[i] + rx * side[i];
    corners[i * 2 + 1] = position[2] + fz * along[i] + rz * side[i];
  }
}

bool VehiclesOverlap(const float a[3], float a_heading, VehicleSize a_size, const float b[3], float b_heading,
                     VehicleSize b_size, float clearance) {
  if (std::fabs(a[1] - b[1]) > kVehicleApartInHeight) return false;
  // Each grown by half the clearance, then the separating axes of two rectangles: their four sides.
  a_size.length += clearance;
  a_size.width += clearance;
  b_size.length += clearance;
  b_size.width += clearance;
  float ca[8], cb[8];
  VehicleFootprint(a, a_heading, a_size, ca);
  VehicleFootprint(b, b_heading, b_size, cb);
  const float axes[4][2] = {{-std::sin(a_heading), -std::cos(a_heading)},
                            {std::cos(a_heading), -std::sin(a_heading)},
                            {-std::sin(b_heading), -std::cos(b_heading)},
                            {std::cos(b_heading), -std::sin(b_heading)}};
  for (const auto& axis : axes) {
    float a_min = 1e30f, a_max = -1e30f, b_min = 1e30f, b_max = -1e30f;
    for (int i = 0; i < 4; ++i) {
      const float pa = ca[i * 2] * axis[0] + ca[i * 2 + 1] * axis[1];
      const float pb = cb[i * 2] * axis[0] + cb[i * 2 + 1] * axis[1];
      a_min = std::min(a_min, pa);
      a_max = std::max(a_max, pa);
      b_min = std::min(b_min, pb);
      b_max = std::max(b_max, pb);
    }
    if (a_max <= b_min || b_max <= a_min) return false;
  }
  return true;
}

bool OnVehicleFootprint(const float point[3], const float position[3], float heading, VehicleSize size, float margin) {
  const float dx = point[0] - position[0], dz = point[2] - position[2];
  const float along = dx * -std::sin(heading) + dz * -std::cos(heading);
  const float side = dx * std::cos(heading) + dz * -std::sin(heading);
  return std::fabs(along) <= size.length * 0.5f + margin && std::fabs(side) <= size.width * 0.5f + margin;
}

float VehicleHit(VehicleSize size, const float position[3], float heading, const float origin[3], const float direction[3]) {
  constexpr float kReach = 2.4f;    // metres around its upright middle
  constexpr float kMargin = 0.3f;   // and around its ground
  float along = 0;
  bool hit = DistanceToUpright(origin, direction, position, kVehicleUpright, &along) <= kReach;
  if (direction[1] < -1e-4f) {
    const float t = (position[1] - origin[1]) / direction[1];
    const float ground[3] = {origin[0] + direction[0] * t, position[1], origin[2] + direction[2] * t};
    if (t > 0 && OnVehicleFootprint(ground, position, heading, size, kMargin)) {
      if (!hit || t < along) along = t;
      hit = true;
    }
  }
  return hit ? along : -1.0f;
}

std::vector<VehicleSpot> ClearVehicleSpots(const std::vector<VehicleSpot>& wanted, const std::vector<VehicleSpot>& given,
                                           std::vector<VehicleWait>* waiting) {
  if (waiting) waiting->clear();
  const auto given_of = [&](int item) -> const VehicleSpot* {
    for (const VehicleSpot& spot : given) {
      if (spot.item == item) return &spot;
    }
    return nullptr;
  };
  const auto same = [](const VehicleSpot& a, const VehicleSpot& b) {
    return a.position[0] == b.position[0] && a.position[1] == b.position[1] && a.position[2] == b.position[2] &&
           a.heading == b.heading && a.size.length == b.size.length && a.size.width == b.size.width;
  };
  std::vector<VehicleSpot> out;
  const auto overlap = [](const VehicleSpot& a, const VehicleSpot& b) {
    if (!a.recording.empty() && a.recording == b.recording) return false;
    return VehiclesOverlap(a.position, a.heading, a.size, b.position, b.heading, b.size);
  };
  const auto meets = [&](const VehicleSpot& spot) {
    for (const VehicleSpot& other : out) {
      if (overlap(spot, other)) return other.item;
    }
    return 0;
  };
  // Those on a drive first, where their tracks have them: the bake keeps them clear of each other and of
  // every still vehicle's place, so what stands in their way was dragged there and waits.
  for (const VehicleSpot& spot : wanted) {
    if (spot.moving) out.push_back(spot);
  }
  // Then those that stand where they were given, as they are (two given overlapping, as a film opened
  // that way, are sorted out in the second round like the rest).
  std::vector<const VehicleSpot*> moved;
  for (const VehicleSpot& spot : wanted) {
    if (spot.moving) continue;
    const VehicleSpot* last = given_of(spot.item);
    if (last && same(*last, spot) && meets(spot) == 0) {
      out.push_back(spot);
    } else {
      moved.push_back(&spot);
    }
  }
  // Then the rest in the film's order. The places the others among them were given last count as taken,
  // as their vehicles stand there until the keeper moves them. So one that waits (its place inside
  // another's, it counts as moved at every pass) never takes the place of one that was dragged: that
  // one, met where it stood, would have had neither its new place nor its old one (review 2026-12-09).
  // One that waits for a vehicle dragged away gets its place a pass later, and two that swap places
  // both wait.
  for (size_t i = 0; i < moved.size(); ++i) {
    const VehicleSpot* spot = moved[i];
    int inside = meets(*spot);
    for (size_t j = 0; j < moved.size() && inside == 0; ++j) {
      if (j == i) continue;
      const VehicleSpot* stands = given_of(moved[j]->item);
      if (stands && overlap(*spot, *stands)) inside = stands->item;
    }
    if (inside == 0) {
      out.push_back(*spot);
      continue;
    }
    VehicleWait wait;
    wait.item = spot->item;
    wait.inside = inside;
    const VehicleSpot* last = given_of(spot->item);
    if (last && meets(*last) == 0) {
      out.push_back(*last);
      wait.held = true;
    }
    if (waiting) waiting->push_back(wait);
  }
  return out;
}

}  // namespace gta6d
