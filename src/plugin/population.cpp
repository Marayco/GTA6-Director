#include "plugin/population.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <windows.h>

#include "core/city_back.h"
#include "core/city_double.h"
#include "core/city_sweep.h"
#include "core/games_car.h"
#include "core/gunplay.h"
#include "core/leads.h"
#include "core/model_key.h"
#include "core/parked_cars.h"
#include "core/ride.h"
#include "core/stand_step.h"
#include "core/traffic_cap.h"
#include "plugin/actors.h"
#include "plugin/around.h"
#include "plugin/fly.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/games_cars.h"
#include "plugin/hunt.h"
#include "plugin/keys.h"
#include "plugin/log.h"
#include "plugin/pools.h"
#include "plugin/props.h"
#include "plugin/script_gate.h"
#include "plugin/script_tick.h"
#include "plugin/spawn.h"
#include "plugin/vehicles.h"

namespace gta6d::population {
namespace {

using game::Entity;

// How far from the person's character or the camera a sweep reaches, metres (matches record.cpp's 250 m vehicle reach).
constexpr float kReach = 260.0f;
constexpr double kEverySeconds = 1.0;
constexpr double kClearEverySeconds = 0.25;
// As plugin/actors.cpp and plugin/hunt.cpp call them.
constexpr uint64_t kSetBlockingOfNonTemporaryEvents = 0x9268240B607556B2ull;   // (ped, bool)
constexpr uint64_t kSetBlockingOfNonTemporaryEventsForAmbientPedsThisFrame = 0xBB7A09AC66EE0B5Dull;   // (bool)
constexpr uint64_t kClearPedTasks = 0xE9500D321E10C3EDull;                     // (ped, false, false)
constexpr uint64_t kClearPedTasksImmediately = 0x834CDF67555CB075ull;          // (ped, false, false)
// A vehicle of the street that goes faster than this has its engine running, metres a second.
constexpr float kRolls = 0.5f;

std::atomic<bool> g_parked{false};   // the parked cars go too
// When the last step was, GetTickCount64: it works while the director's camera is on.
std::atomic<uint64_t> g_stepped{0};
std::mutex g_mutex;
State g_state;
CityWish g_wish;   // under g_mutex
double g_next = 0;
bool g_first = true;   // no sweep was finished yet since the camera came on or the wish changed
CityHeld g_does = CityHeld::kNo;   // what the last step went by. On the script thread only, as what follows.
bool g_street = false;             // ... and the film showed a recorded street then (CityWish::street)
bool g_mission = false;            // a script of the game's had the person's character as the last sweep went on
bool g_camera = false;             // the director's camera is on
uint64_t g_frames = 0, g_step_frame = 0;   // the game's frames so far, and at the last step
// Without a step for so many frames the camera is gone, whatever else was said.
constexpr uint64_t kNoStepFrames = 600;
constexpr double kLookAgainSeconds = 0.25;   // for one whose place is taken
// What was cleared away from where, so that nothing is taken out twice (core/parked_cars.h). On the script thread only.
ParkedCars g_parked_cars;

// Why one is out of sight.
enum class Why {
  kCity,
  kParked,
  kInTheWay,
  kSeat,       // in a vehicle of the film's whose seats are its people's
  kRecorded,   // the film plays its own in this one's place (TheRecorded)
  kInAnActor,  // a person or an animal that stood in one of the film's (core/city_double.h)
  kHome,       // the film had it, and it is where it was before that (ComesHome)
};

struct Hidden {
  Entity entity;
  uint64_t model = 0;
  uint32_t population = 0;
  uint32_t how = 0;   // LeftHidden's
  Why why = Why::kCity;
  float place[3] = {};
  float velocity[3] = {}, spin[3] = {};   // a vehicle's
  bool driven = false;  // a vehicle with somebody at its wheel
  bool again = false;   // one like it was taken from its place before, which stays remembered
  Entity with;          // a rider's vehicle: they are back together
  int seat = -1;        // the seat they were taken from for one of the film's (core/ride.h), and are put back on
  double due = -1;      // since when nothing hides it any more, with the camera off (core/city_back.h); below 0 not
  double looked = -1;   // when its place was last looked at; below 0 not since it was due
  bool animal = false;  // Why::kInAnActor's
  double clear = -1;    // ... since when none of the film's is near it, or it has the one it stood in no more; below 0: one is
  FilmsStay in;         // Why::kInTheWay's: the film's vehicle it stood in (vehicles::Keeps)
  float over = -1;      // a vehicle's: how far it stood over the ground (core/games_car.h GroundIsLoaded)
  double no_ground = -1;   // ... and since when it waits for that, by g_ran; below 0: it does not
  bool disarmed = false;   // quiet & unarmed ambient ped, or silent vehicle: skipped by CalmHiddenSome
  uint64_t calm_frame = 0; // g_frames when last checked by CalmHiddenSome
};
struct CityKeyHash {
  size_t operator()(const CityKey& k) const noexcept {
    uint64_t h = k.first ^ (k.second * 0x9E3779B97F4A7C15ull);
    h ^= h >> 30;
    h *= 0xBF58476D1CE4E5B9ull;
    h ^= h >> 27;
    h *= 0x94D049BB133111EBull;
    return static_cast<size_t>(h ^ (h >> 31));
  }
};
std::vector<Hidden> g_hidden;   // changed on the script thread only, and under g_mutex
std::unordered_map<CityKey, size_t, CityKeyHash> g_hidden_index;   // script thread only: Entity -> index in g_hidden

bool Same(const Entity& a, const Entity& b) { return a.a == b.a && a.b == b.b; }
CityKey KeyOf(const Entity& entity) { return {entity.a, entity.b}; }
Entity EntityOf(const CityKey& key) {
  Entity entity;
  entity.a = key.first;
  entity.b = key.second;
  return entity;
}

void RebuildHiddenIndex() {
  g_hidden_index.clear();
  g_hidden_index.reserve(g_hidden.size());
  for (size_t i = 0; i < g_hidden.size(); ++i) g_hidden_index[KeyOf(g_hidden[i].entity)] = i;
}

std::mutex g_recorded_mutex;
std::vector<Recorded> g_recorded;
std::atomic<bool> g_has_recorded{false};
std::atomic<bool> g_has_script_recorded{false};
bool WasRecorded(const Entity& car, uint64_t model) {
  if (!g_has_recorded.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_recorded_mutex);
  return std::any_of(g_recorded.begin(), g_recorded.end(), [&](const Recorded& one) { return Same(one.entity, car) && one.model == model; });
}
// ... of those a script of the game has.
std::vector<Recorded> TheScripts() {
  if (!g_has_script_recorded.load(std::memory_order_acquire)) return {};
  std::vector<Recorded> out;
  std::lock_guard<std::mutex> lock(g_recorded_mutex);
  std::copy_if(g_recorded.begin(), g_recorded.end(), std::back_inserter(out), [](const Recorded& one) { return one.scripts; });
  return out;
}
bool IsTheScripts(const Entity& car, uint64_t model) {
  if (!g_has_script_recorded.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_recorded_mutex);
  return std::any_of(g_recorded.begin(), g_recorded.end(), [&](const Recorded& one) { return one.scripts && Same(one.entity, car) && one.model == model; });
}

// The wish changed: with g_mutex held.
template <typename Change>
void Wish(Change change) {
  const CityHeld before = HowHeld(g_wish);
  change();
  const CityHeld now = HowHeld(g_wish);
  if (now == before) return;
  const std::string by = HeldBy(g_wish);
  log::Line("population: the city's people and traffic are %s%s", HeldSaid(now), by.empty() ? "" : (" (" + by + ")").c_str());
}

const Hidden* HiddenOne(const Entity& entity) {
  const auto it = g_hidden_index.find(KeyOf(entity));
  return it != g_hidden_index.end() && it->second < g_hidden.size() ? &g_hidden[it->second] : nullptr;
}
bool IsHidden(const Entity& entity) { return HiddenOne(entity) != nullptr; }

// How many vehicles are hidden at this place already.
int HiddenHere(const float at[3]) {
  return static_cast<int>(std::count_if(g_hidden.begin(), g_hidden.end(), [&](const Hidden& one) {
    return (one.how & LeftHidden::kVehicle) && std::hypot(one.place[0] - at[0], one.place[1] - at[1], one.place[2] - at[2]) < 1.5f;
  }));
}
// A hidden car is not solid: were its place free to the game, another would be parked there each time. The next one
// stays then, and fills it.
constexpr int kMostHiddenAPlace = 3;

// Everybody in the vehicle: a bus has more seats than the film gives its people.
std::vector<Entity> RidersOf(const Entity& car, uint64_t model) {
  std::vector<Entity> riders;
  const int seats = std::max(kMostSeats, game::PlacesOn(model));
  for (int seat = 0; seat < seats; ++seat) {
    const Entity rider = game::InSeat(car, seat - 1);
    if (rider.valid()) riders.push_back(rider);
  }
  return riders;
}

// A hidden person sees and hears nothing of the film, and one with a gun in its hand puts it away and ends its fight: it is
// held and cannot be hurt, but its task goes on, and it would shoot at the film's people where nobody sees it. Asked again
// periodically every tick so hidden fighters and script/police peds cannot re-draw and fire between sweeps.
void Calm(Hidden* one) {
  if ((one->how & LeftHidden::kVehicle) || !game::Exists(one->entity) || game::Down(one->entity)) {
    if (!(one->how & LeftHidden::kVehicle)) one->disarmed = true;
    return;
  }
  const bool nobodys = script_gate::Nobodys(one->entity);
  const bool held_or_rides = (one->how & (LeftHidden::kHeld | LeftHidden::kRides)) != 0;
  if (nobodys && held_or_rides && !(one->how & LeftHidden::kQuiet)) {
    natives::Call(kSetBlockingOfNonTemporaryEvents, natives::Args().E(one->entity).B(true));
    std::lock_guard<std::mutex> lock(g_mutex);
    one->how |= LeftHidden::kQuiet;
  }
  const uint32_t gun = game::HeldWeapon(one->entity);
  const bool shooting = game::Shooting(one->entity);
  if (!shooting && (gun == 0 || gun == kUnarmedWeapon)) {
    if (nobodys && held_or_rides) one->disarmed = true;
    return;
  }
  one->disarmed = false;
  if (nobodys && held_or_rides) {
    // On foot, immediate clear ends an active combat/shooting task that soft clear lets run on.
    const uint64_t clear = (one->how & LeftHidden::kRides) ? kClearPedTasks : kClearPedTasksImmediately;
    natives::Call(clear, natives::Args().E(one->entity).B(false).B(false));
  }
  game::HoldWeapon(one->entity, kUnarmedWeapon);
  static int said = 0;
  if (said++ < 40) log::Line("population: a hidden one had 0x%08X in its hand%s: it is put away", gun, nobodys ? "" : " (script-owned)");
}

// Fast per-tick round-robin disarm check across hidden peds so fighters cannot fire between slow sweeps.
// Skipped when the world stands (paused), and already-disarmed ambient peds / silent vehicles are skipped.
size_t g_calm_cursor = 0;
void CalmHiddenSome() {
  constexpr size_t kPerTick = 16;
  constexpr uint64_t kScriptRecheckFrames = 30;
  const size_t n = g_hidden.size();
  if (n == 0 || !WorldWentOn(game_clock::LastRan())) return;
  size_t checked = 0;
  size_t scanned = 0;
  while (scanned < n && checked < kPerTick) {
    const size_t idx = (g_calm_cursor + scanned) % n;
    ++scanned;
    Hidden& one = g_hidden[idx];
    if (one.disarmed) continue;
    if (one.calm_frame != 0 && g_frames - one.calm_frame < kScriptRecheckFrames) continue;
    one.calm_frame = g_frames;
    ++checked;
    if (one.how & LeftHidden::kVehicle) {
      if (game::Exists(one.entity) && game::RadioOn(one.entity)) game::SetRadio(one.entity, false);
      one.disarmed = true;
    } else {
      Calm(&one);
    }
  }
  g_calm_cursor = (g_calm_cursor + scanned) % n;
}

// Not drawn, met by nothing and held; not to be hurt either, but for what a script of the game has (core/city_back.h HowItIsBack).
void HideWhole(const Hidden& one) {
  if (!(one.how & LeftHidden::kScripts)) return game::Ghost(one.entity, true);
  game::Show(one.entity, false);
  game::Collides(one.entity, false);
  game::Freeze(one.entity, true);
}

// One the game has out of sight for its own reasons is left as it is. A vehicle is hidden with those in it (`how` of a rider:
// kRides, or 0 for one of a script's).
bool Hide(const Entity& entity, uint32_t how, Why why, const Entity& with = Entity{}, bool again = false) {
  if (IsHidden(entity) || !game::Shown(entity)) return false;
  Hidden one;
  one.entity = entity;
  one.model = game::ModelOf(entity);
  one.population = game::PopulationOf(entity);
  one.how = how;
  one.why = why;
  one.with = with;
  one.again = again;
  if (one.model == 0 || !game::Where(entity, one.place, nullptr)) return false;
  if (how & LeftHidden::kVehicle) {
    one.driven = game::InSeat(entity, -1).valid();
    if (game::RadioOn(entity)) one.how |= LeftHidden::kRadio;
  }
  if (how & LeftHidden::kHeld) {
    if (!game::Solid(entity)) one.how |= LeftHidden::kNotSolid;
    if ((how & LeftHidden::kScripts) && game::IsFrozen(entity)) one.how |= LeftHidden::kFixed;
    if (float at[3] = {}; (how & LeftHidden::kScripts) && game::Origin(entity, at)) one.over = games_cars::GroundBelow(at);
    if (how & LeftHidden::kVehicle) {
      if (!game::Velocity(entity, one.velocity) || !game::Spin(entity, one.spin)) {
        std::fill_n(one.velocity, 3, 0.0f);
        std::fill_n(one.spin, 3, 0.0f);
      }
      if (std::hypot(one.velocity[0], one.velocity[1], one.velocity[2]) > kRolls) one.how |= LeftHidden::kEngine;
    }
  }
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_hidden_index[KeyOf(one.entity)] = g_hidden.size();
    g_hidden.push_back(one);
  }
  if (one.how & LeftHidden::kHeld) HideWhole(one);
  else game::Show(entity, false);
  if (one.how & LeftHidden::kVehicle) {
    game::SetRadio(entity, false);
    g_hidden.back().disarmed = true;
  }
  if (one.how & LeftHidden::kRides) game::Invincible(entity, true);
  if (one.how & LeftHidden::kEngine) game::Engine(entity, false);
  Calm(&g_hidden.back());
  return true;
}

void AddOnce(std::vector<Entity>* list, std::unordered_set<CityKey, CityKeyHash>* set, const Entity& entity) {
  if (!entity.valid()) return;
  if (set->insert(KeyOf(entity)).second && list) list->push_back(entity);
}

bool HasKey(const std::unordered_set<CityKey, CityKeyHash>& set, const Entity& entity) {
  return set.find(KeyOf(entity)) != set.end();
}

// Metres from the camera; below 0 for one that is out of reach of both the camera and the person's character.
float Away(const Entity& entity, const float me[3], const float eye[3]) {
  float at[3] = {};
  if (!game::Where(entity, at, nullptr)) return -1;
  const auto from = [&](const float c[3]) { return std::hypot(at[0] - c[0], at[1] - c[1], at[2] - c[2]); };
  const float away = from(eye);
  return away <= kReach || from(me) <= kReach ? away : -1;
}

// The models of the kinds whose path `is` is true of.
template <typename Is>
std::vector<uint64_t> ModelsThat(const Is& is) {
  std::vector<uint64_t> models;
  for (const VehicleKind& kind : vehicles::Kinds()) {
    if (!is(kind.path)) continue;
    std::string name;
    uint32_t preset = 0;
    if (CityVehicle(kind.path, &name, &preset)) models.push_back(ModelKey(name));
  }
  std::sort(models.begin(), models.end());
  return models;
}

// The models of the kinds whose path begins with one of these.
std::vector<uint64_t> ModelsUnder(std::initializer_list<const char*> beginnings) {
  return ModelsThat([&](const std::string& path) {
    return std::any_of(beginnings.begin(), beginnings.end(), [&](const char* one) { return path.rfind(one, 0) == 0; });
  });
}

// Trains, their carriages and trailers stay: the game runs them on their own.
bool Train(uint64_t model) {
  static std::vector<uint64_t> trains;
  if (trains.empty()) trains = ModelsUnder({"Vehicles/Trailers"});
  return std::binary_search(trains.begin(), trains.end(), model);
}

// What lies at a jetty or stands on an airfield is no parked car: it belongs to the place. By the list's folders alone: what the police
// and the army have is not among them, as it is in BoatOrAircraftModel.
bool BoatOrAircraft(uint64_t model) {
  static std::vector<uint64_t> models;
  if (models.empty()) models = ModelsUnder({"Vehicles/Boats", "Vehicles/Planes", "Vehicles/Helicopters"});
  return std::binary_search(models.begin(), models.end(), model);
}

// What stands in one of the film's vehicles, once each: one that stays is found in every sweep.
void SayInTheWay(const Entity& car, uint64_t model, uint32_t population, uint64_t vehicle, bool touches, bool goes) {
  static Entity said;
  if (Same(said, car) && !goes) return;
  said = car;
  log::Line("population: %016llX of the city's (population %u) stands in vehicle %llu (%s): it %s", static_cast<unsigned long long>(model), population,
            static_cast<unsigned long long>(vehicle), touches ? "they touch" : "by their boxes", goes ? "goes" : "stays");
}

// The film's people and animals who are in the scene now, on their feet, and who of them stands. Read again every few frames, when
// somebody asks.
const std::vector<FilmsPlace>& FilmsPlaces() {
  constexpr uint64_t kKeptFrames = 8;
  static std::vector<FilmsPlace> places;
  static uint64_t read = 0;
  static double looked = 0;
  if (read != 0 && g_frames - read < kKeptFrames) return places;
  read = std::max<uint64_t>(1, g_frames);
  const std::vector<FilmsPlace> before = std::exchange(places, {});
  for (const actors::Actor& actor : actors::List()) {
    float at[3] = {};
    if (!actor.there || !TakesAPlace(actor.visible, actor.left_out, actor.ghost) || game::VehicleOf(actor.ped).valid()) continue;
    if (!game::Where(actor.ped, at, nullptr)) continue;
    places.push_back({{at[0], at[1] - actor.feet_below, at[2]}, !game::Human(actor.ped), actor.id});
  }
  const double now = game_clock::FrameSeconds();
  TellWhoStands(before, now - std::exchange(looked, now), &places);
  return places;
}
bool FeetOf(const Entity& ped, bool animal, float feet[3]) {
  if (!game::Where(ped, feet, nullptr)) return false;
  feet[1] -= animal ? 0.5f * actors::kMiddleOverFeet : actors::kMiddleOverFeet;
  return true;
}

// One with nobody at its wheel that stood in none of the film's as it was looked at.
struct Stood {
  Entity entity;
  SolidBox box;
};
std::vector<Stood> g_stood;   // the last sweep's

// A sweep on its way: over as many steps as it takes (core/city_sweep.h).
struct Round {
  CityRound of;
  uint64_t asked = 0;      // SweepSoon's
  CityHeld held = CityHeld::kNo;
  bool parked = false;
  bool free = true;        // nobody of a script's was found; what is deleted goes by it
  bool mission = false;    // a script of the game's has the person's character
  bool street = false;     // the film shows a recorded street (CityWish::street)
  size_t owners = 0;       // of so many it is known
  bool owners_known = false;
  int came_back = 0;
  int people_gone = 0, cars_gone = 0, people_hidden = 0, cars_hidden = 0;
  size_t were_hidden = 0, looked_again = 0;   // when it began, and so many of them were asked for being drawn
  int drawn_again = 0;                        // those that were, hidden once more
  std::vector<Stood> stood;
};
std::unique_ptr<Round> g_round;   // on the script thread only

// What a step of it goes by.
struct Around {
  Entity player;
  Entity sits_in;   // the vehicle the person's character is in
  float me[3] = {}, eye[3] = {};
  std::vector<Entity> kept_people;   // for StartFromTheLists iteration
  std::unordered_set<CityKey, CityKeyHash> kept_people_set, kept_vehicles_set;   // O(1) membership checks
};

bool LookAround(Around* around) {
  const Entity player = game::Player();
  if (!game::Exists(player) || !game::Where(player, around->me, nullptr)) return false;
  around->player = player;
  const fly::State camera = fly::Get();
  std::copy_n(camera.flying ? camera.position : around->me, 3, around->eye);
  std::vector<Entity>& people = around->kept_people;
  auto& people_set = around->kept_people_set;
  auto& vehicles_set = around->kept_vehicles_set;
  AddOnce(&people, &people_set, player);
  for (const actors::Actor& actor : actors::List()) AddOnce(&people, &people_set, actor.ped);
  for (const Entity& stand_in : props::StandIns()) AddOnce(&people, &people_set, stand_in);   // what floor cash is fastened to
  for (const Entity& made : spawn::Unclaimed()) {   // made, not yet taken by who asked: people, and vehicles
    AddOnce(&people, &people_set, made);
    AddOnce(nullptr, &vehicles_set, made);
  }
  around->sits_in = game::VehicleOf(player);
  AddOnce(nullptr, &vehicles_set, around->sits_in);
  AddOnce(nullptr, &vehicles_set, game::LastVehicle());
  for (const vehicles::Vehicle& vehicle : vehicles::List()) AddOnce(nullptr, &vehicles_set, vehicle.entity);
  return true;
}

// Everybody near from the game's own stores. False where they cannot be read (plugin/pools.h).
bool CollectFromTheStores(Round* round, const Around& around) {
  if (!pools::Known(around.player)) return false;
  static std::vector<pools::Near> near_it;
  const float apart_dist = std::hypot(around.me[0] - around.eye[0], around.me[1] - around.eye[1], around.me[2] - around.eye[2]);
  const bool apart = apart_dist > 1.0f;
  // Unify dual-origin (eye, me) sweeps into a single pass per store when camera and player are within 120 m
  // (bounding sphere around midpoint covers both kReach spheres in 1 lock instead of 2).
  constexpr float kUnifyWithin = 120.0f;
  const bool unified = apart && apart_dist <= kUnifyWithin;
  const float mid[3] = {
      0.5f * (around.eye[0] + around.me[0]),
      0.5f * (around.eye[1] + around.me[1]),
      0.5f * (around.eye[2] + around.me[2]),
  };
  const float unified_reach = kReach + 0.5f * apart_dist;
  for (const pools::Kind kind : {pools::Kind::Vehicles, pools::Kind::People}) {
    const bool vehicle = kind == pools::Kind::Vehicles;
    if (!apart || unified) {
      const float* center = unified ? mid : around.eye;
      const float reach = unified ? unified_reach : kReach;
      if (!pools::Around(kind, center, reach, &near_it, nullptr, pools::kMostAtAll)) return false;
      for (const pools::Near& one : near_it) {
        if (!round->of.Met(KeyOf(one.entity))) round->of.Add(KeyOf(one.entity), vehicle, one.away);
      }
      continue;
    }
    for (const float* place : {around.eye, around.me}) {
      if (!pools::Around(kind, place, kReach, &near_it, nullptr, pools::kMostAtAll)) return false;
      for (const pools::Near& one : near_it) {
        // Those near the character alone are out of the camera's reach.
        if (!round->of.Met(KeyOf(one.entity))) round->of.Add(KeyOf(one.entity), vehicle, one.away + (place == around.me ? kReach : 0));
      }
    }
  }
  return true;
}

// ... else through the game's lists of who is near whom: those of the person's character, of the film's actors and of
// everybody hidden, then of the people found in them.
void StartFromTheLists(Round* round, const Around& around) {
  for (const Entity& one : around.kept_people) round->of.Source(KeyOf(one), false);
  for (const Hidden& one : g_hidden) {
    if (!(one.how & LeftHidden::kVehicle)) round->of.Source(KeyOf(one.entity), false);
  }
}
void SearchAList(Round* round, const Around& around, const Entity& source, CityBudget* budget) {
  budget->Spend(4);
  if (!game::Exists(source)) return;
  std::vector<Entity> found;
  for (const bool cars : {false, true}) {
    if (!game::Nearby(source, cars, &found)) continue;
    for (const Entity& one : found) {
      if (HasKey(cars ? around.kept_vehicles_set : around.kept_people_set, one) || round->of.Met(KeyOf(one))) continue;
      budget->Spend(2);
      const float away = Away(one, around.me, around.eye);
      if (away < 0) continue;
      round->of.Add(KeyOf(one), cars, away);
      // A driver's own lists reach further along the road: traffic queued at a crossing out of the person's list (filled
      // with parked cars) was found that way.
      const Entity next = cars ? game::InSeat(one, -1) : one;
      if (next.valid() && !HasKey(around.kept_people_set, next)) round->of.Source(KeyOf(next), !IsHidden(next));
    }
  }
}

CityCar CityCarOf(const Around& around, const Entity& car, uint64_t model) {
  CityCar one;
  one.films = vehicles::Owns(car);
  one.sits_in = around.sits_in.valid() && Same(car, around.sits_in);
  one.persons = HasKey(around.kept_vehicles_set, car);
  one.driven = game::InSeat(car, -1).valid();
  one.recorded = WasRecorded(car, model);
  one.scripts = one.recorded && IsTheScripts(car, model);
  return one;
}

// A vehicle with one of the street's at its wheel goes, with its people.
void LookAtVehicle(Round* round, const Around& around, Entity car, CityBudget* budget) {
  budget->Spend(1);
  if (vehicles::Owns(car) || IsHidden(car) || !game::Exists(car)) return;
  const uint64_t model = game::ModelOf(car);
  const CityCar whose = CityCarOf(around, car, model);
  if (StaysThePersons(whose)) return;
  budget->Spend(20);
  const bool free = round->free;
  const uint32_t kind = game::PopulationOf(car);
  if (Train(model)) {
    if (StandsTwice(whose) && Hide(car, LeftHidden::kVehicle, Why::kRecorded)) {
      ++round->cars_hidden;
      log::Line("population: %016llX (train/trailer), which the film plays its own for, is hidden", static_cast<unsigned long long>(model));
    }
    return;
  }
  const bool scripts = !script_gate::Nobodys(car);
  // Never one the person's character has sat in: the game makes it again and again (core/parked_cars.h).
  float at[3] = {}, heading = 0;
  if (!game::Where(car, at, &heading)) return;
  const bool sat_in = vehicles::SatIn(car, model, at);
  const Entity driver = game::InSeat(car, -1);
  const bool belongs = BoatOrAircraft(model);
  // Nothing of the city's stands in one of the film's vehicles. A car of the traffic that runs into one is traffic, unless it is
  // deep in it.
  bool touches = false;
  uint64_t met = 0;
  if (!driver.valid() || belongs || round->held == CityHeld::kNo) {
    SolidBox box;
    float floor = 0;
    if (!vehicles::BoxOf(model, &box.size.length, &box.size.width, &floor)) box.size = {};
    std::copy_n(at, 3, box.ground);
    box.ground[1] -= floor;
    box.heading = heading;
    met = vehicles::Meets(car, box, driver.valid() && !belongs, &touches);
    if (!driver.valid() && met == 0) round->stood.push_back({car, box});
  }
  ParkedCar one;
  one.model = model;
  for (int i = 0; i < 3; ++i) one.place[i] = at[i];
  one.population = kind;
  one.belongs = belongs;
  one.in_the_way = met != 0;
  one.sat_in = sat_in;
  one.under = std::min(around.me[1], around.eye[1]) - at[1];
  if (StandsTwice(whose)) {
    if (Hide(car, LeftHidden::kVehicle | (scripts ? 0u : LeftHidden::kHeld), Why::kRecorded)) {
      ++round->cars_hidden;
      log::Line("population: %016llX, which the film plays its own for, is hidden where the recording left it", static_cast<unsigned long long>(model));
    }
    return;
  }
  if (!driver.valid()) {
    if (!round->parked && met == 0) return;
    one.someone = !RidersOf(car, model).empty();
    const ParkedStays stays = g_parked_cars.Ask(one);
    // The game parks another where one was taken out or left with its street: that one is hidden, and never deleted.
    const bool came_back = stays == ParkedStays::kCameBack;
    if (came_back && !game::Shown(car)) return;   // not drawn yet: it is looked at again in the next sweep
    const CityAct act = WithAHuntKept(WhatBecomesOfAParked(round->held, round->parked, kind, scripts, free, came_back), hunt::Get().kept());
    const bool goes = (stays == ParkedStays::kGoes || came_back) && act != CityAct::kStays;
    if (met != 0) SayInTheWay(car, model, kind, met, touches, goes);
    if (!goes) {
      if (stays == ParkedStays::kGoes) g_parked_cars.PutBack(one.model, one.place);
      return;
    }
    if (act == CityAct::kHide && met == 0 && HiddenHere(at) >= kMostHiddenAPlace) {
      if (stays == ParkedStays::kGoes) g_parked_cars.PutBack(one.model, one.place);
      return;
    }
    if (act == CityAct::kTakeOut) {
      game::DeleteVehicle(&car);
      ++round->cars_gone;
    } else if (Hide(car, LeftHidden::kVehicle | LeftHidden::kHeld, met != 0 ? Why::kInTheWay : Why::kParked, Entity{}, came_back)) {
      ++round->cars_hidden;
      if (met != 0) g_hidden.back().in = vehicles::StayOf(met);
    } else {
      return;
    }
    if (met != 0) vehicles::LandAgain(met);
    return;
  }
  if (sat_in) return;
  if ((round->held == CityHeld::kNo && met == 0) || HasKey(around.kept_people_set, driver) || game::IsPlayer(driver)) return;
  // One that stands in a film's vehicle is hidden whatever is held; a script's stays.
  const CityHeld held = round->held == CityHeld::kNo ? CityHeld::kHidden : round->held;
  CityAct act = WithAHuntKept(WhatBecomes(held, kind, scripts, free, round->mission, round->street), hunt::Get().kept());
  bool carries_ours = false;
  const std::vector<Entity> riders = RidersOf(car, model);
  for (const Entity& rider : riders) {
    if (HasKey(around.kept_people_set, rider) || game::IsPlayer(rider) || IsLeadModel(game::ModelOf(rider))) carries_ours = true;
    const uint32_t theirs = game::PopulationOf(rider);
    if (KeepsTheMissions(round->held, theirs, round->mission, round->street)) carries_ours = true;   // it stays with its rider
    if (!StreetsOwn(theirs) || !script_gate::Nobodys(rider)) act = act == CityAct::kStays ? act : CityAct::kNotDrawn;
  }
  if (carries_ours || act == CityAct::kStays || (round->held == CityHeld::kNo && act == CityAct::kNotDrawn)) return;
  budget->Spend(10 * static_cast<int>(riders.size() + 1));
  if (met != 0) SayInTheWay(car, model, kind, met, touches, act != CityAct::kNotDrawn);
  const Why why = round->held == CityHeld::kNo ? Why::kInTheWay : Why::kCity;
  if (act == CityAct::kTakeOut) {
    for (Entity rider : riders) {
      game::DeletePed(&rider);
      ++round->people_gone;
    }
    game::DeleteVehicle(&car);
    ++round->cars_gone;
  } else {
    const bool whole = act == CityAct::kHide;
    if (!Hide(car, LeftHidden::kVehicle | (whole ? LeftHidden::kHeld : 0), why)) return;
    ++round->cars_hidden;
    if (met != 0) g_hidden.back().in = vehicles::StayOf(met);
    for (const Entity& rider : riders) round->people_hidden += Hide(rider, whole ? LeftHidden::kRides : 0, why, car) ? 1 : 0;
  }
  if (met != 0 && act != CityAct::kNotDrawn) vehicles::LandAgain(met);
}

// One of the game's own, on foot, who stands in one of the film's: hidden while that one is in the scene.
void LookAtADouble(Round* round, const Entity& ped, bool animal, CityBudget* budget) {
  const std::vector<FilmsPlace>& films = FilmsPlaces();
  float feet[3] = {}, velocity[3] = {};
  if (films.empty() || !FeetOf(ped, animal, feet) || !NearTheFilms(feet, animal, films, kInOne)) return;
  budget->Spend(10);
  if (!game::Velocity(ped, velocity) || !StandsInTheFilms(feet, std::hypot(velocity[0], velocity[1], velocity[2]), animal, films)) return;
  const uint32_t kind = game::PopulationOf(ped);
  const CityAct act = WhatBecomesOfADouble(kind, !script_gate::Nobodys(ped), round->mission);
  if (act == CityAct::kStays || !Hide(ped, act == CityAct::kHide ? LeftHidden::kHeld : 0, Why::kInAnActor)) return;
  ++round->people_hidden;
  std::lock_guard<std::mutex> lock(g_mutex);
  g_hidden.back().animal = animal;
  log::Line("population: %016llX of the city's (population %u) stands in one of the film's at %.1f %.1f %.1f: it is hidden",
            static_cast<unsigned long long>(g_hidden.back().model), kind, feet[0], feet[1], feet[2]);
}

// People on foot go, and who is in a hidden vehicle and was on none of the seats asked for; those in a vehicle that stays
// (parked with someone in it, a mission's) stay. While the city is left to the game only those go who stand in one of the film's.
void LookAtPerson(Round* round, const Around& around, Entity ped, CityBudget* budget) {
  budget->Spend(1);
  if (round->held == CityHeld::kNo && g_hidden.empty() && FilmsPlaces().empty()) return;
  if (HasKey(around.kept_people_set, ped) || IsHidden(ped) || !game::Exists(ped)) return;
  budget->Spend(8);
  if (game::IsPlayer(ped) || IsLeadModel(game::ModelOf(ped))) return;
  if (const Entity car = game::VehicleOf(ped); car.valid()) {
    const Hidden* with = HiddenOne(car);
    if (!with) return;
    const CityAct vehicle = with->how & LeftHidden::kHeld ? CityAct::kHide : CityAct::kNotDrawn;
    const CityAct act = WhatBecomesOfARider(vehicle, game::PopulationOf(ped), !script_gate::Nobodys(ped));
    if (act != CityAct::kStays && Hide(ped, act == CityAct::kHide ? LeftHidden::kRides : 0, with->why, car)) ++round->people_hidden;
    return;
  }
  const bool animal = !game::Human(ped);
  if (round->held == CityHeld::kNo || animal) return LookAtADouble(round, ped, animal, budget);   // animals stay else: no traffic
  const CityAct act = WithAHuntKept(WhatBecomes(round->held, game::PopulationOf(ped), !script_gate::Nobodys(ped), round->free, round->mission,
                                                round->street),
                                    hunt::Get().kept());
  if (act == CityAct::kStays) return;
  budget->Spend(8);
  if (act == CityAct::kTakeOut) {
    game::DeletePed(&ped);
    ++round->people_gone;
  } else if (Hide(ped, act == CityAct::kHide ? LeftHidden::kHeld : 0, Why::kCity)) {
    ++round->people_hidden;
  }
}

// One of those hidden that the game draws again is hidden once more, as it was; what a script of the game has by now is only
// not drawn, and what is the film's or the person's by now is left alone.
void LookAgain(Round* round, const Around& around, Hidden& one, CityBudget* budget) {
  const bool vehicle = (one.how & LeftHidden::kVehicle) != 0;
  budget->Spend(vehicle ? 1 : one.disarmed ? 2 : 7);
  const bool shown = game::Shown(one.entity);
  if (shown || !one.disarmed) {
    if (shown) {
      one.disarmed = false;
      one.calm_frame = 0;
    }
    Calm(&one);
    if (vehicle && game::Exists(one.entity)) {
      if (game::RadioOn(one.entity)) game::SetRadio(one.entity, false);
      one.disarmed = true;
    }
  }
  if (!shown) return;
  budget->Spend(8);
  if (!game::Exists(one.entity) || game::ModelOf(one.entity) != one.model || vehicles::Owns(one.entity)) return;
  const bool scripts = (one.how & LeftHidden::kScripts) != 0;
  if (vehicle ? !scripts && StaysThePersons(CityCarOf(around, one.entity, one.model)) : HasKey(around.kept_people_set, one.entity)) return;
  if ((one.how & LeftHidden::kHeld) && (scripts || script_gate::Nobodys(one.entity))) HideWhole(one);
  else game::Show(one.entity, false);
  ++round->drawn_again;
}

void BeginRound(uint64_t asked, const Around& around) {
  g_round = std::make_unique<Round>();
  g_round->asked = asked;
  g_round->held = g_does;
  g_round->parked = g_parked.load();
  g_round->street = g_street;
  g_round->came_back = g_parked_cars.came_back();
  g_round->were_hidden = g_hidden.size();
  g_parked_cars.BeginSweep();
  if (CollectFromTheStores(g_round.get(), around)) g_round->of.Collected();
  else StartFromTheLists(g_round.get(), around);
}

void EndRound(double now) {
  Round round = std::move(*g_round);
  g_round.reset();
  g_stood = std::move(round.stood);
  g_first = false;
  g_next = now + kEverySeconds;
  if (g_parked_cars.came_back() != round.came_back) {
    log::Line("population: %d parked cars taken out were there again: they are only hidden", g_parked_cars.came_back());
  }
  if (round.drawn_again > 0) log::Line("population: %d of those hidden were drawn by the game again: they are hidden once more", round.drawn_again);
  std::lock_guard<std::mutex> lock(g_mutex);
  g_hidden.erase(std::remove_if(g_hidden.begin(), g_hidden.end(), [](const Hidden& one) { return !game::Exists(one.entity); }), g_hidden.end());
  RebuildHiddenIndex();
  g_state.answered = round.asked;
  g_state.put_out += static_cast<uint64_t>(round.people_hidden + round.cars_hidden);
  ++g_state.sweeps;
  g_state.people_gone += static_cast<uint64_t>(round.people_gone);
  g_state.vehicles_gone += static_cast<uint64_t>(round.cars_gone);
  g_state.last_people = round.people_gone;
  g_state.last_vehicles = round.cars_gone;
  g_state.last_seen = static_cast<int>(round.of.found().size());
  if (round.people_gone + round.cars_gone > 0) {
    log::Line("population: %d people and %d vehicles of the city's taken out (%d looked at, %.0f s)", round.people_gone, round.cars_gone,
              g_state.last_seen, now);
  }
  if (round.people_hidden + round.cars_hidden > 0) {
    log::Line("population: %d people and %d vehicles of the city's hidden (%zu now, %d looked at%s)", round.people_hidden, round.cars_hidden,
              g_hidden.size(), g_state.last_seen, round.free ? "" : ", a script of the game is at work");
  }
}

// One step of the sweep that is on its way.
void GoOn(double now, const Around& around) {
  Round* const round = g_round.get();
  const auto began = std::chrono::steady_clock::now();
  CityBudget budget(g_first);
  const auto more = [&] { return budget.More(std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count()); };
  while (!round->of.collected()) {
    CityKey source;
    if (!more()) return;
    if (round->of.NextSource(&source)) SearchAList(round, around, EntityOf(source), &budget);
    else round->of.Collected();
  }
  // Nothing is deleted unless it is certain that no script of the game is at work here: a mission has the person's character
  // (measured), a cutscene has nobody for a character, and what a script has around it may be waited for.
  round->free = round->free && script_gate::Nobodys(around.player);
  const int32_t owner = script_gate::OwnerOf(around.player);
  round->mission = g_mission = owner > 0 && owner != script_gate::ThisThread();
  if (!round->owners_known) {
    if (round->held == CityHeld::kOut || round->parked) {
      const std::vector<CityRound::Found>& found = round->of.found();
      for (; round->free && round->owners < found.size(); ++round->owners) {
        if (!more()) return;
        budget.Spend(2);
        const Entity one = EntityOf(found[round->owners].who);
        const bool ours = HasKey(found[round->owners].vehicle ? around.kept_vehicles_set : around.kept_people_set, one) || vehicles::Owns(one);
        round->free = ours || !game::Exists(one) || script_gate::Nobodys(one);
      }
    }
    round->owners_known = true;
  }
  for (; round->looked_again < std::min(round->were_hidden, g_hidden.size()); ++round->looked_again) {
    if (!more()) return;
    LookAgain(round, around, g_hidden[round->looked_again], &budget);
  }
  CityRound::Found one;
  while (more()) {
    if (!round->of.Next(&one)) return EndRound(now);
    if (one.vehicle) LookAtVehicle(round, around, EntityOf(one.who), &budget);
    else LookAtPerson(round, around, EntityOf(one.who), &budget);
  }
}

// One of the film's comes to stand in a parked one between two sweeps: made, brought there by a jump, or at the end of its drive.
// By their boxes alone in each frame, and the game is asked about one that is met, once until the next sweep has looked at it.
void LookAtWhoIsMet() {
  static std::vector<FilmsFooting> films;
  if (g_stood.empty()) return;
  vehicles::Footings(&films);
  std::vector<Entity> met;
  g_stood.erase(std::remove_if(g_stood.begin(), g_stood.end(), [&](const Stood& one) {
    if (std::none_of(films.begin(), films.end(), [&](const FilmsFooting& its) { return StandsInAFilms(one.box, its, false); })) return false;
    if (!IsHidden(one.entity)) met.push_back(one.entity);
    return true;
  }), g_stood.end());
  Around around;
  if (met.empty() || !LookAround(&around)) return;
  Round look;
  look.held = g_does;
  look.parked = g_parked.load();
  look.free = false;   // it is not known: nothing is deleted
  look.mission = g_mission;
  look.street = g_street;
  CityBudget budget;
  for (const Entity& one : met) LookAtVehicle(&look, around, one, &budget);
  std::lock_guard<std::mutex> lock(g_mutex);
  g_state.put_out += static_cast<uint64_t>(look.people_hidden + look.cars_hidden);
}

// --- back again ----------------------------------------------------------------------------------------------------

// The film's vehicles that were the game's, by when the film's people last sat in them (SeatsOfTheFilm), in frames.
std::map<CityKey, uint64_t> g_seats_asked;
constexpr uint64_t kSeatsKeptFrames = 60;

double Seconds() { return static_cast<double>(GetTickCount64()) / 1000.0; }

// One who stood in one of the film's is there again once none was near for so long: a jump of the playhead takes the film's away
// for a moment.
constexpr double kClearFor = 1.0;   // seconds
// How it is with those now. Who was hidden with the street and stands in one as that is left to the game stays hidden for it.
void LookAtTheDoubles(double now) {
  if (!g_camera) return;
  for (Hidden& one : g_hidden) {
    if (one.why == Why::kInTheWay) {
      if (vehicles::Keeps(one.in)) one.clear = -1;
      else if (one.clear < 0) one.clear = now;
      continue;
    }
    const bool on_foot = !(one.how & (LeftHidden::kVehicle | LeftHidden::kRides)) && !one.with.valid();
    const bool stays = one.why == Why::kCity && g_does == CityHeld::kNo && on_foot && (one.how & LeftHidden::kHeld);
    float feet[3] = {};
    if ((one.why != Why::kInAnActor && !stays) || !FeetOf(one.entity, one.animal, feet)) continue;
    if (stays) {
      if (!NearTheFilms(feet, false, FilmsPlaces(), kInOne)) continue;
      std::lock_guard<std::mutex> lock(g_mutex);
      one.why = Why::kInAnActor;
    }
    if (!ClearOfTheFilms(feet, one.animal, FilmsPlaces())) one.clear = -1;
    else if (one.clear < 0) one.clear = now;
  }
}

// ... of the street's: a vehicle with one of a mission's cast in it goes by them, as it did when it was hidden.
bool BackWithTheStreet(const Hidden& one) {
  const auto back = [](const Hidden& who) { return BackInThePicture(g_does, who.population, g_mission, g_street); };
  return back(one) || ((one.how & LeftHidden::kVehicle) && std::any_of(g_hidden.begin(), g_hidden.end(), [&](const Hidden& rider) {
    return rider.with.valid() && Same(rider.with, one.entity) && back(rider);
  }));
}

// Nothing hides it any more.
bool Due(const Hidden& one) {
  if (!g_camera) return true;
  switch (one.why) {
    case Why::kCity: return BackWithTheStreet(one);
    case Why::kParked: return !g_parked.load();
    case Why::kSeat: {
      const auto asked = g_seats_asked.find(KeyOf(one.with));
      const bool sits = asked != g_seats_asked.end() && g_frames - asked->second < kSeatsKeptFrames;
      return !vehicles::Owns(one.with) || (!sits && g_does == CityHeld::kNo);
    }
    case Why::kRecorded: {
      CityCar car;
      car.recorded = true;
      car.scripts = (one.how & LeftHidden::kScripts) != 0;
      car.films = vehicles::Owns(one.entity);
      car.sits_in = car.scripts && Same(one.entity, game::VehicleOf(game::Player()));
      return !WasRecorded(one.entity, one.model) && !WaitsForItsDriver(car);
    }
    case Why::kInAnActor: return (one.animal || g_does == CityHeld::kNo) && one.clear >= 0 && Seconds() - one.clear >= kClearFor;
    case Why::kHome: return false;   // there is nobody to drive it yet
    case Why::kInTheWay:   // once it is clear of the film's (IsFree); not between two passes of the one it stood in, or it would come and go
      return (one.driven ? g_does == CityHeld::kNo : !g_parked.load()) && one.clear >= 0 && Seconds() - one.clear >= kClearFor;
  }
  return false;
}

// Whether its place is to be looked at: a rider's is its vehicle's.
bool Ready(const Hidden& one) { return one.with.valid() && one.why != Why::kSeat ? !IsHidden(one.with) : Due(one); }

// Where somebody is about to be put, who is not there yet: nothing comes back there (KeepClear). Under g_mutex.
float g_clear[3] = {};
double g_clear_until = -1;

// A vehicle's box, or a person's, where the game has it. False when the game does not say.
bool BoxOf(const Entity& entity, bool vehicle, float clearance, SolidBox* box) {
  float at[3] = {}, floor = actors::kMiddleOverFeet;
  if (!game::Where(entity, at, &box->heading)) return false;
  box->size = {kPersonAcross, kPersonAcross};
  if (vehicle && !vehicles::BoxOf(game::ModelOf(entity), &box->size.length, &box->size.width, &floor)) return false;
  for (int i = 0; i < 3; ++i) box->ground[i] = at[i];
  box->ground[1] -= floor;
  box->clearance = clearance;
  return true;
}

// What is solid around now: the film's, the person's character, and the game's own that are not hidden.
struct Solids {
  std::vector<SolidBox> vehicles, people;
};
void AddSolid(Solids* solids, const Entity& entity, bool vehicle, float clearance) {
  if (!game::Exists(entity) || !game::Solid(entity)) return;
  if (!vehicle && game::VehicleOf(entity).valid()) return;
  SolidBox box;
  if (BoxOf(entity, vehicle, clearance, &box)) (vehicle ? solids->vehicles : solids->people).push_back(box);
}
// The game parks its own closer than their boxes are apart.
constexpr float kGamesOwnCloser = -0.3f;
Solids SolidsAround(const std::vector<Entity>& hidden) {
  Solids solids;
  const Entity player = game::Player();
  std::unordered_set<CityKey, CityKeyHash> had_vehicles, had_people;
  if (player.valid()) had_people.insert(KeyOf(player));
  AddSolid(&solids, player, false, 0);
  for (const vehicles::Vehicle& vehicle : vehicles::List()) {
    if (vehicle.entity.valid()) had_vehicles.insert(KeyOf(vehicle.entity));
    if (vehicle.there) AddSolid(&solids, vehicle.entity, true, 0);
  }
  for (const actors::Actor& actor : actors::List()) {
    if (actor.ped.valid()) had_people.insert(KeyOf(actor.ped));
    if (actor.there) AddSolid(&solids, actor.ped, false, 0);
  }
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (Seconds() < g_clear_until) {
      SolidBox box;
      std::copy_n(g_clear, 3, box.ground);
      box.size = {kPersonAcross, kPersonAcross};
      box.clearance = 0.5f;
      solids.people.push_back(box);
    }
  }
  const auto add = [&](const Entity& one, bool vehicle) {
    auto& had = vehicle ? had_vehicles : had_people;
    if (!one.valid() || IsHidden(one) || !had.insert(KeyOf(one)).second) return;
    // A trailer stands in what pulls it.
    if (vehicle && Train(game::ModelOf(one))) return;
    AddSolid(&solids, one, vehicle, kGamesOwnCloser);
  };
  add(game::VehicleOf(player), true);
  add(game::LastVehicle(), true);
  // Of the game's own those near one that is hidden; of many the whole reach of a sweep around the first.
  constexpr size_t kFew = 3;
  constexpr float kNearOne = 45.0f;
  const size_t places = hidden.size() > kFew ? 1 : hidden.size();
  const float within = hidden.size() > kFew ? 2 * kReach : kNearOne;
  const bool stores = pools::Known(player);
  for (const bool vehicle : {true, false}) {
    std::vector<pools::Near> near_it;
    bool read = stores;
    for (size_t i = 0; i < places; ++i) {
      float place[3] = {};
      if (!read || !game::Where(hidden[i], place, nullptr)) continue;
      read = pools::Around(vehicle ? pools::Kind::Vehicles : pools::Kind::People, place, within, &near_it, nullptr, pools::kMostAtAll);
      for (const pools::Near& one : near_it) add(one.entity, vehicle);
    }
    std::vector<Entity> listed;
    if (!read && game::Nearby(player, vehicle, &listed)) {
      for (const Entity& one : listed) add(one, vehicle);
    }
  }
  return solids;
}

// Whether a thing stands on a vehicle's place, one of the film's for instance, or a vehicle that was on no list. Lines through it.
bool AThingStandsIn(const Entity& car, const SolidBox& box, float over) {
  const float forward[2] = {-std::sin(box.heading), -std::cos(box.heading)}, right[2] = {std::cos(box.heading), -std::sin(box.heading)};
  const float half = box.size.length * 0.45f, side = box.size.width * 0.35f;
  const auto line = [&](float along0, float side0, float along1, float side1) {
    const float from[3] = {box.ground[0] + forward[0] * along0 + right[0] * side0, box.ground[1] + over, box.ground[2] + forward[1] * along0 + right[1] * side0};
    const float to[3] = {box.ground[0] + forward[0] * along1 + right[0] * side1, box.ground[1] + over, box.ground[2] + forward[1] * along1 + right[1] * side1};
    Entity met;
    const RayHit hit = around::Line(from, to, &met);
    return hit.hit && met.valid() && !Same(met, car) && !(hit.vehicle && Train(game::ModelOf(met)));
  };
  return line(-half, 0, half, 0) || line(half, side, -half, side) || line(-half, -side, half, -side) || line(half * 0.6f, -side, half * 0.6f, side) ||
         line(-half * 0.6f, side, -half * 0.6f, -side);
}

bool IsFree(const Hidden& one, const SolidBox& box, const Solids& solids) {
  if (g_camera && (one.how & LeftHidden::kVehicle)) {
    std::vector<SolidBox> marks;
    for (const vehicles::Vehicle& vehicle : vehicles::List()) {
      SolidBox mark;
      std::copy_n(vehicle.mark, 3, mark.ground);
      mark.heading = vehicle.heading;
      mark.size = {vehicle.length, vehicle.width};
      marks.push_back(mark);
    }
    if (InTheWayOf(box, marks)) return false;
  }
  if (!PlaceIsFree(box, solids.vehicles)) return false;
  if (!(one.how & LeftHidden::kVehicle)) return true;
  return PlaceIsFree(box, solids.people) && !AThingStandsIn(one.entity, box, 0.8f);
}

// Seconds of the game's ticks so far (core/games_car.h TickCounts).
double g_ran = 0;

// The ground is not loaded under one the film had, or under a script's that nobody else drives, and it stays out of sight: let go it
// would fall through the map. `person`: they sit in it. That one is due, with the camera off.
bool HeldOverNothing(Hidden* one, bool person, bool leaving) {
  float at[3] = {};
  if (one->why != Why::kHome && !((one->how & LeftHidden::kScripts) && (person || !game::InSeat(one->entity, -1).valid()))) return false;
  if (BoatOrAircraftModel(one->model) || !game::Exists(one->entity) || !game::Origin(one->entity, at)) return false;
  if (one->no_ground < 0) one->no_ground = g_ran;
  switch (WhileOverNothing(GroundIsLoaded(one->over, games_cars::GroundBelow(at)), leaving, person, g_ran - one->no_ground)) {
    case OverNothing::kLetGo: return false;
    case OverNothing::kWaits: break;
    case OverNothing::kBack:
      if (!games_cars::TurnBack(one->entity, &one->over)) return false;   // nowhere else to go
      std::fill_n(one->velocity, 3, 0.0f);
      std::fill_n(one->spin, 3, 0.0f);
      game::Where(one->entity, one->place, nullptr);
      one->no_ground = g_ran;
      if (leaving) return false;
      break;
  }
  if (person) {
    game::LoadCollisionAt(at);
    game::HoldControl(0, Joaat("input_veh_exit"));   // out of it they would fall
  }
  return true;
}

// A free place close by, on the same ground and with no wall between.
bool FreePlaceNearby(const Hidden& one, const SolidBox& from, const Solids& solids, SolidBox* to) {
  constexpr int kMostAsked = 24;
  constexpr float kAsHigh = 0.7f;
  int asked = 0;
  for (SolidBox place : PlacesNearby(from)) {
    if (!PlaceIsFree(place, solids.vehicles) || !PlaceIsFree(place, solids.people)) continue;
    if (++asked > kMostAsked) return false;
    float ground = 0, hit[3] = {};
    if (!game::Ground(place.ground, &ground, from.ground[1] + 1.5f) || std::fabs(ground - from.ground[1]) > kAsHigh) continue;
    place.ground[1] = ground;
    const float here[3] = {from.ground[0], from.ground[1] + 0.8f, from.ground[2]}, there[3] = {place.ground[0], ground + 0.8f, place.ground[2]};
    if (game::Probe(here, there, hit, one.entity, game::kProbeFixed)) continue;
    const float along = place.size.length * 0.5f, x = -std::sin(place.heading) * along, z = -std::cos(place.heading) * along;
    const float front[3] = {there[0] + x, there[1], there[2] + z}, back[3] = {there[0] - x, there[1], there[2] - z};
    if (game::Probe(there, front, hit, one.entity, game::kProbeFixed) || game::Probe(there, back, hit, one.entity, game::kProbeFixed)) continue;
    if ((one.how & LeftHidden::kVehicle) && AThingStandsIn(one.entity, place, 0.8f)) continue;
    *to = place;
    return true;
  }
  return false;
}

// As it was before it was hidden. False when it is gone, or another one's by now.
bool Undo(const Hidden& one) {
  if (!game::Exists(one.entity) || game::ModelOf(one.entity) != one.model) return false;
  if (one.how & LeftHidden::kHeld) {
    const ThereAgain back = HowItIsBack(one.how);
    if (back.can_be_hurt) {
      game::Ghost(one.entity, false);
    } else {
      game::Show(one.entity, true);
      game::Collides(one.entity, true);
      game::Freeze(one.entity, back.held);
    }
    if (!back.solid) game::Collides(one.entity, false);
  } else {
    game::Show(one.entity, true);
  }
  if (one.how & LeftHidden::kRides) game::Invincible(one.entity, false);
  if (one.how & LeftHidden::kQuiet) natives::Call(kSetBlockingOfNonTemporaryEvents, natives::Args().E(one.entity).B(false));
  if (one.how & LeftHidden::kEngine) game::Engine(one.entity, true);
  if ((one.how & LeftHidden::kVehicle) && (one.how & LeftHidden::kRadio)) game::SetRadio(one.entity, true);
  return true;
}

// Those that are due come back, a vehicle where nothing solid stands, for up to `seconds`; `leaving`: all of them, there is
// no later.
void Return(double now, double seconds, bool leaving) {
  const auto began = std::chrono::steady_clock::now();
  const auto more = [&] { return leaving || std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count() < seconds; };
  const Entity player = game::Player();
  const Entity player_car = game::VehicleOf(player);
  const Entity last_car = game::LastVehicle();
  const auto urgent_car = [&](const Hidden& one) {
    if ((one.how & LeftHidden::kVehicle) == 0 || one.why == Why::kHome) return false;
    CityCar car;
    car.films = vehicles::Owns(one.entity);
    car.sits_in = Same(one.entity, player_car);
    car.persons = Same(one.entity, last_car) || vehicles::SatIn(one.entity, one.model, one.place);
    car.recorded = one.why == Why::kRecorded;
    car.scripts = g_camera && (one.how & LeftHidden::kScripts) != 0;
    return BackAtOnce(car);
  };
  std::vector<Entity> looks;
  LookAtTheDoubles(now);
  for (Hidden& one : g_hidden) {
    const bool urgent = urgent_car(one);
    const bool due = urgent || Ready(one);
    if (!due) one.looked = -1;
    if (!due || g_camera) one.due = -1;
    else if (one.due < 0) one.due = now;
    const bool held = due && !g_camera && HeldOverNothing(&one, Same(one.entity, player_car), leaving);
    if (held) one.looked = now;
    else one.no_ground = -1;
    if (due && !held && (leaving || urgent || one.looked < 0 || now - one.looked >= kLookAgainSeconds)) looks.push_back(one.entity);
  }
  if (looks.empty()) return;
  std::unique_ptr<Solids> solids;
  std::unordered_set<CityKey, CityKeyHash> done;
  int there = 0, gone = 0, beside = 0;
  bool looked = false;
  // Riders after their vehicle.
  for (const bool riders : {false, true}) {
    for (Hidden& one : g_hidden) {
      const bool rides = one.with.valid() || (one.how & LeftHidden::kRides) != 0;
      const bool urgent = !rides && urgent_car(one);
      if (rides != riders || one.no_ground >= 0 || !(urgent || Ready(one) || (one.with.valid() && HasKey(done, one.with)))) continue;
      if (!leaving && !urgent && one.looked >= 0 && now - one.looked < kLookAgainSeconds) continue;
      if (!rides) {
        if (looked && !more()) break;   // its turn comes with the next tick
        looked = true;
      }
      const bool vehicle = (one.how & LeftHidden::kVehicle) != 0;
      SolidBox box, to;
      bool sits = false;
      // What it had to wait for with the person in it was the ground (HeldOverNothing).
      bool at_rest = vehicle && (LeftByItsDriver(one.driven, game::InSeat(one.entity, -1).valid()) ||
                                 (urgent && !GoesOnAtItsSpeed(true, one.due < 0 ? 0 : now - one.due, false)));
      if (one.seat >= 0 && game::Exists(one.with)) {
        // Back on their seat, once nobody of the film's is on it; at the end of the wait beside the door.
        CityWait wait;
        wait.due = true;
        wait.free = sits = !game::InSeat(one.with, one.seat - 1).valid();
        wait.camera = g_camera;
        wait.leaving = leaving;
        wait.waited = one.due < 0 ? 0 : now - one.due;
        one.looked = now;
        if (WhenBack(wait) == CityBack::kWaits) continue;
      }
      if (!rides && !urgent && (one.how & LeftHidden::kHeld) && game::Exists(one.entity) && BoxOf(one.entity, vehicle, kGamesOwnCloser, &box)) {
        CityWait wait;
        wait.waited = one.due < 0 ? 0 : now - one.due;
        const bool home = one.why == Why::kHome, theirs = home && Same(one.entity, player_car);
        if (!solids) solids = std::make_unique<Solids>(SolidsAround(looks));
        wait.due = true;
        wait.free = IsFree(one, box, *solids);
        wait.camera = g_camera;
        wait.leaving = leaving || theirs;   // they sit in it: on a free place close by at once
        const CityBack back = WhenBack(wait);
        at_rest = home ? !GoesOnAtItsSpeed(game::InSeat(one.entity, -1).valid(), wait.waited, back == CityBack::kNearby)
                       : at_rest || one.looked >= 0 || back == CityBack::kNearby;
        one.looked = now;
        if (back == CityBack::kWaits) continue;
        if (back == CityBack::kNearby) {
          if (FreePlaceNearby(one, box, *solids, &to)) {
            float at[3] = {};
            game::Origin(one.entity, at);
            const float place[3] = {to.ground[0], to.ground[1] + (at[1] - box.ground[1]) + 0.05f, to.ground[2]};
            game::PutOrigin(one.entity, place, to.heading);
            box = to;
            ++beside;
          } else if (!LastOfTheWait(wait)) {
            continue;
          }
        }
        (vehicle ? solids->vehicles : solids->people).push_back(box);
      }
      if (vehicle && one.why != Why::kCity && one.why != Why::kRecorded && one.why != Why::kHome && !one.again) g_parked_cars.PutBack(one.model, one.place);
      done.insert(KeyOf(one.entity));
      if (!Undo(one)) {
        ++gone;
        continue;
      }
      if (sits) game::Seat(one.entity, one.with, one.seat - 1);
      if (one.why == Why::kHome) games_cars::Release(one.entity);
      ++there;
      // One that had to wait does not set off at the speed of long ago.
      if (vehicle && (one.how & LeftHidden::kHeld) && !at_rest) {
        game::SetVelocity(one.entity, one.velocity);
        game::SpinAsRead(one.entity, one.spin);
      }
    }
  }
  if (done.empty()) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  g_hidden.erase(std::remove_if(g_hidden.begin(), g_hidden.end(), [&](const Hidden& one) { return HasKey(done, one.entity); }), g_hidden.end());
  RebuildHiddenIndex();
  log::Line("population: %d of the city's are back as they were, %d of them on a free place close by, %d are gone; %zu are hidden still", there, beside, gone,
            g_hidden.size());
}

// Once a plugin: a limit of 0 that an older one left in this game (core/traffic_cap.h).
void HealTheTraffic() {
  constexpr uint64_t kLookFrames = 60;
  static bool done = false;
  if (done || g_frames % kLookFrames != 1) return;
  float cap = 1;
  if (game::TrafficCap(&cap)) {
    const CapHeal heal = HealTrafficCap(cap, !script_gate::Nobodys(game::Player()));
    if (heal == CapHeal::kWaits) return;
    if (heal == CapHeal::kBack) {
      game::ClearTrafficCap();
      log::Line("population: the game's traffic limit was 0, set back");
    }
  }
  done = true;
}

void BackStep(float seconds) {
  ++g_frames;
  g_ran += TickCounts(seconds);
  HealTheTraffic();
  if (g_frames % (10 * kSeatsKeptFrames) == 0) {
    // One nobody sat in for that long counts as one that was never asked about (Due).
    for (auto asked = g_seats_asked.begin(); asked != g_seats_asked.end();) {
      asked = g_frames - asked->second < kSeatsKeptFrames ? std::next(asked) : g_seats_asked.erase(asked);
    }
  }
  if (g_hidden.empty()) return;
  if (g_camera && g_frames - g_step_frame > kNoStepFrames) {
    log::Line("population: the director's camera went without a word");
    g_camera = false;
    g_round.reset();
  }
  Return(Seconds(), CityBudget::kSeconds, false);
}

}  // namespace

void Init() { script_tick::AddFrame(&BackStep, "the city's people back"); }

void OfTheFilm(int people, bool street) {
  std::lock_guard<std::mutex> lock(g_mutex);
  Wish([&] {
    g_wish.film = people;
    g_wish.street = street;
  });
}

void TheRecorded(const std::vector<Recorded>& cars) {
  std::lock_guard<std::mutex> lock(g_recorded_mutex);
  g_recorded = cars;
  g_has_recorded.store(!g_recorded.empty(), std::memory_order_release);
  g_has_script_recorded.store(
      std::any_of(g_recorded.begin(), g_recorded.end(), [](const Recorded& one) { return one.scripts; }),
      std::memory_order_release);
}

void ForThisFilm(int people) {
  std::lock_guard<std::mutex> lock(g_mutex);
  Wish([&] { g_wish.here = people; });
}

void ClearParked(bool cleared) {
  if (g_parked.exchange(cleared) != cleared) log::Line("population: the parked cars around are %s", cleared ? "cleared away" : "left there");
}

std::atomic<bool> g_wish_read{false};

void Choose(bool held) {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    Wish([&] { g_wish.setting = held; });
  }
  Settings next = keys::Get();
  if (next.hold_people == held) return;
  next.hold_people = held;
  std::string error;
  if (!keys::Set(next, &error)) log::Line("population: the choice is not kept: %s", error.c_str());
}

State Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  State state = g_state;
  state.how = HowHeld(g_wish);
  state.held = state.how != CityHeld::kNo;
  state.by = HeldBy(g_wish);
  state.hidden = g_hidden.size();
  state.parked_cleared = g_parked.load();
  const uint64_t stepped = g_stepped.load();
  state.working = (state.held || state.parked_cleared) && stepped != 0 && GetTickCount64() - stepped < 500;
  return state;
}

std::atomic<uint64_t> g_asked{0};
uint64_t SweepSoon() { return g_asked.fetch_add(1) + 1; }

std::string Note(double elapsed) {
  constexpr double kFillsAgain = 8;   // seconds it is said for
  const uint64_t stepped = g_stepped.load();
  // Those that were hidden are there at once.
  if (Get().how != CityHeld::kOut || stepped == 0 || elapsed > kFillsAgain) return {};
  const double since = static_cast<double>(GetTickCount64() - stepped) / 1000;
  return since < kFillsAgain + 4 ? "The game's people and traffic are coming back" : std::string();
}

// A vehicle of a script's that the film plays its own for is gone before that comes, not with the next sweep.
void HideTheScripts() {
  if (!g_has_script_recorded.load(std::memory_order_acquire)) return;
  for (const Recorded& one : TheScripts()) {
    if (IsHidden(one.entity) || !game::Exists(one.entity) || game::ModelOf(one.entity) != one.model || vehicles::Owns(one.entity)) continue;
    const uint32_t engine = game::EngineRuns(one.entity) ? LeftHidden::kEngine : 0;
    if (!Hide(one.entity, LeftHidden::kVehicle | LeftHidden::kHeld | LeftHidden::kScripts | engine, Why::kRecorded)) continue;
    log::Line("population: %016llX, a script's of the game that the film plays its own for, is hidden where the recording left it",
              static_cast<unsigned long long>(one.model));
  }
}

void Step(double now_seconds, bool film_standing) {
  // The person's last choice (Settings::hold_people), taken once as the plugin comes.
  const bool read_setting = !g_wish_read.exchange(true);
  const bool hold_setting = read_setting && keys::Get().hold_people;
  CityHeld how = CityHeld::kNo;
  bool street = false;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (hold_setting) Wish([] { g_wish.setting = true; });
    how = HowHeld(g_wish);
    street = g_wish.street;
  }
  const bool parked = g_parked.load();
  g_camera = true;
  g_step_frame = g_frames;
  if (how != g_does) {
    g_first = true;
    g_does = how;   // those it hid come back (Due)
    g_next = 0;
  }
  if (street != g_street) {
    g_street = street;   // a mission's cast goes by it
    g_next = 0;
  }
  if (g_round && (g_round->held != how || g_round->parked != parked || g_round->street != street)) g_round.reset();
  const bool clears = how != CityHeld::kNo || parked;
  if (clears) g_stepped.store(GetTickCount64());
  if (how != CityHeld::kNo) {
    game::PopulationThisFrame(0.0f, 0.0f, NoParkedCarsEither(parked));
    natives::Call(kSetBlockingOfNonTemporaryEventsForAmbientPedsThisFrame, natives::Args().B(true));
  } else if (film_standing) {
    // Even with Game people enabled, suppress fresh ambient spawns while scrubbing/paused so random cars do not appear mid-scrub.
    game::PopulationThisFrame(0.0f, 0.0f, false);
  }
  HideTheScripts();
  CalmHiddenSome();
  LookAtWhoIsMet();
  const double sweep_every = clears ? kClearEverySeconds : kEverySeconds;
  static uint64_t answers = 0;   // the last ask a sweep was begun for
  const uint64_t asked = g_asked.load();
  if (asked != answers) g_round.reset();
  else if (!g_round && now_seconds < g_next && now_seconds > g_next - 2 * sweep_every) return;
  Around around;
  // The film's vehicles are kept clear in any city (vehicles::Meets), and its people (core/city_double.h).
  if ((!clears && vehicles::List().empty() && actors::List().empty()) || !LookAround(&around)) {
    g_round.reset();
    answers = asked;
    g_next = now_seconds + sweep_every;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_state.answered = asked;
    return;
  }
  if (!g_round) {
    answers = asked;
    g_next = now_seconds + sweep_every;
    BeginRound(asked, around);
  }
  GoOn(now_seconds, around);
}

void GiveBack() {
  g_camera = false;
  g_stood.clear();
  g_round.reset();
  g_next = 0;   // the camera may come on again at once
  g_first = true;
  constexpr double kAtOnceSeconds = 0.008;   // the others in the next ticks (BackStep)
  Return(Seconds(), kAtOnceSeconds, false);
}

bool LeavesTheSeat(const natives::Entity& ped) {
  if (!game::Exists(ped) || game::IsPlayer(ped)) return false;
  return MakesRoom(game::PopulationOf(ped), !script_gate::Nobodys(ped), IsLeadModel(game::ModelOf(ped)), script_gate::Nobodys(game::Player()));
}

void HideOffTheSeat(const natives::Entity& ped, const natives::Entity& car, int seat) {
  g_seats_asked[KeyOf(car)] = g_frames;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto idx_it = g_hidden_index.find(KeyOf(ped));
    Hidden* had = nullptr;
    if (idx_it != g_hidden_index.end() && idx_it->second < g_hidden.size()) {
      had = &g_hidden[idx_it->second];
    } else {
      Hidden one;
      one.entity = ped;
      one.model = game::ModelOf(ped);
      g_hidden_index[KeyOf(ped)] = g_hidden.size();
      g_hidden.push_back(one);
      had = &g_hidden.back();
      ++g_state.put_out;
    }
    had->how = LeftHidden::kHeld | (had->how & LeftHidden::kQuiet);
    had->why = Why::kSeat;
    had->with = car;
    had->seat = seat;
    had->disarmed = false;
    had->calm_frame = 0;
  }
  game::Ghost(ped, true);
  log::Line("population: one of the game's own on seat %d of a vehicle that is the film's now is hidden while the film's people sit there", seat);
}

void SeatsOfTheFilm(const natives::Entity& car) {
  if (!g_camera) return;
  g_seats_asked[KeyOf(car)] = g_frames;
  const std::vector<actors::Actor> cast = actors::List();
  for (const Entity& rider : RidersOf(car, game::ModelOf(car))) {
    if (std::any_of(cast.begin(), cast.end(), [&](const actors::Actor& actor) { return Same(actor.ped, rider); })) continue;
    // The other lead is the director's own to hide.
    if (IsHidden(rider) || IsLeadModel(game::ModelOf(rider)) || !LeavesTheSeat(rider)) continue;
    Hide(rider, LeftHidden::kRides, Why::kSeat, car);
  }
}

void ComesHome(const natives::Entity& car, const GamesCarHome& home) {
  const bool engine = home.engine;
  Hidden one;
  one.entity = car;
  one.model = game::ModelOf(car);
  one.population = game::PopulationOf(car);
  one.how = LeftHidden::kVehicle | LeftHidden::kHeld | (engine ? LeftHidden::kEngine : 0);
  one.why = Why::kHome;
  game::Where(car, one.place, nullptr);
  std::copy_n(home.velocity, 3, one.velocity);
  std::copy_n(home.spin, 3, one.spin);
  one.over = home.over;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto idx_it = g_hidden_index.find(KeyOf(car));
    if (idx_it == g_hidden_index.end() || idx_it->second >= g_hidden.size()) {
      g_hidden_index[KeyOf(car)] = g_hidden.size();
      g_hidden.push_back(one);
    } else {
      g_hidden[idx_it->second] = one;
    }
  }
  game::Ghost(car, true);
  if (engine) game::Engine(car, false);
}

bool SeatIsTheirs(const natives::Entity& car, int seat) {
  std::lock_guard<std::mutex> lock(g_mutex);
  return std::any_of(g_hidden.begin(), g_hidden.end(), [&](const Hidden& one) { return one.seat == seat && Same(one.with, car); });
}

bool TrainOrTrailer(uint64_t model) { return Train(model); }
bool BoatOrAircraftModel(uint64_t model) {
  static std::vector<uint64_t> models;
  if (models.empty()) models = ModelsThat(SwimsOrFlies);
  return std::binary_search(models.begin(), models.end(), model);
}

bool HiddenNow(const natives::Entity& entity) { return IsHidden(entity); }

void KeepClear(const float place[3]) {
  constexpr double kSeconds = 20;   // whoever is to be there is by then
  std::lock_guard<std::mutex> lock(g_mutex);
  std::copy_n(place, 3, g_clear);
  g_clear_until = Seconds() + kSeconds;
}

void TakeOver(const std::vector<LeftHidden>& left) {
  for (const LeftHidden& one : left) {
    Hidden hidden;
    hidden.entity = EntityOf({one.a, one.b});
    hidden.model = one.model;
    hidden.how = one.how;
    if (IsHidden(hidden.entity)) continue;
    if (one.how & LeftHidden::kRides) hidden.with = game::VehicleOf(hidden.entity);
    std::lock_guard<std::mutex> lock(g_mutex);
    g_hidden_index[KeyOf(hidden.entity)] = g_hidden.size();
    g_hidden.push_back(hidden);
  }
}

void LeaveNow() {
  const auto all = [] {
    g_camera = false;
    g_round.reset();
    Return(Seconds(), 0, true);
  };
  std::string ignored;
  if (!script_tick::Run(all, script_tick::kLeavingWaitMs, &ignored)) script_tick::Post(all);
}

std::vector<LeftHidden> StillHidden() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<LeftHidden> still;
  for (const Hidden& one : g_hidden) still.push_back({one.entity.a, one.entity.b, one.model, one.how});
  return still;
}

}  // namespace gta6d::population
