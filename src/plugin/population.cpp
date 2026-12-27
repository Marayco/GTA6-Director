#include "plugin/population.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <initializer_list>
#include <mutex>
#include <string>
#include <vector>

#include <windows.h>

#include "core/leads.h"
#include "core/model_key.h"
#include "core/parked_cars.h"
#include "plugin/actors.h"
#include "plugin/fly.h"
#include "plugin/game.h"
#include "plugin/keys.h"
#include "plugin/log.h"
#include "plugin/props.h"
#include "plugin/spawn.h"
#include "plugin/vehicles.h"

namespace gta6d::population {
namespace {

using game::Entity;

// How far from the person's character or the camera a sweep reaches, metres (Kerosene's: 100).
constexpr float kReach = 120.0f;
// How many of the people found (on foot or at a wheel) have their own lists read too: the game's lists are
// short (about 16 entries), so a wide area is found through the people in it, as Kerosene's gather does.
constexpr int kHops = 24;
// The game counts a mission's people and vehicles as population 7 (Kerosene's src/world.cpp).
constexpr uint32_t kMission = 7;
constexpr double kEverySeconds = 1.0;

std::atomic<bool> g_held{false};
std::atomic<bool> g_parked{false};   // the parked cars go too
// When the last step was, GetTickCount64: it works while the director's camera is on.
std::atomic<uint64_t> g_stepped{0};
std::mutex g_mutex;
State g_state;
double g_next = 0;
// What was cleared away from where, so that nothing is taken out twice (core/parked_cars.h). On the script thread only.
ParkedCars g_parked_cars;

bool Same(const Entity& a, const Entity& b) { return a.a == b.a && a.b == b.b; }

void AddOnce(std::vector<Entity>* list, const Entity& entity) {
  if (!entity.valid()) return;
  for (const Entity& had : *list) {
    if (Same(had, entity)) return;
  }
  list->push_back(entity);
}

bool Within(const Entity& entity, const float a[3], const float b[3]) {
  float at[3] = {};
  if (!game::Where(entity, at, nullptr)) return false;
  const auto close_to = [&](const float c[3]) {
    return std::hypot(at[0] - c[0], at[1] - c[1], at[2] - c[2]) <= kReach;
  };
  return close_to(a) || close_to(b);
}

// The models of the kinds whose path begins with one of these.
std::vector<uint64_t> ModelsUnder(std::initializer_list<const char*> beginnings) {
  std::vector<uint64_t> models;
  for (const VehicleKind& kind : vehicles::Kinds()) {
    if (std::none_of(beginnings.begin(), beginnings.end(), [&](const char* one) { return kind.path.rfind(one, 0) == 0; })) continue;
    std::string name;
    uint32_t preset = 0;
    if (CityVehicle(kind.path, &name, &preset)) models.push_back(ModelKey(name));
  }
  std::sort(models.begin(), models.end());
  return models;
}

// Trains, their carriages and trailers stay: the game runs them on their own.
bool Train(uint64_t model) {
  static std::vector<uint64_t> trains;
  if (trains.empty()) trains = ModelsUnder({"Vehicles/Trailers"});
  return std::binary_search(trains.begin(), trains.end(), model);
}

// What lies at a jetty or stands on an airfield is no parked car: it belongs to the place.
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
            static_cast<unsigned long long>(vehicle), touches ? "they touch" : "that was pushed off its mark", goes ? "goes" : "stays");
}

void Sweep(double now) {
  const Entity player = game::Player();
  if (!game::Exists(player)) return;
  float me[3] = {};
  if (!game::Where(player, me, nullptr)) return;
  const fly::State camera = fly::Get();
  const float* eye = camera.flying ? camera.position : me;

  // What is the person's or the film's, never taken.
  std::vector<Entity> kept_people{player};
  for (const actors::Actor& actor : actors::List()) AddOnce(&kept_people, actor.ped);
  for (const Entity& stand_in : props::StandIns()) AddOnce(&kept_people, stand_in);   // what floor cash is fastened to
  for (const Entity& made : spawn::Unclaimed()) AddOnce(&kept_people, made);  // made, not yet taken by who asked
  std::vector<Entity> kept_vehicles;
  AddOnce(&kept_vehicles, game::VehicleOf(player));
  AddOnce(&kept_vehicles, game::LastVehicle());
  for (const vehicles::Vehicle& vehicle : vehicles::List()) AddOnce(&kept_vehicles, vehicle.entity);
  const auto kept = [](const std::vector<Entity>& list, const Entity& entity) {
    for (const Entity& one : list) {
      if (Same(one, entity)) return true;
    }
    return false;
  };

  // The people and vehicles around: the lists of the person's character and of the film's actors, then
  // of the people found in them.
  std::vector<Entity> people, cars, sources = kept_people;
  std::vector<Entity> found;
  for (size_t i = 0; i < sources.size() && i < static_cast<size_t>(kHops) + kept_people.size(); ++i) {
    if (!game::Exists(sources[i])) continue;
    if (game::Nearby(sources[i], false, &found)) {
      for (const Entity& ped : found) {
        if (kept(kept_people, ped) || !Within(ped, me, eye)) continue;
        const size_t before = people.size();
        AddOnce(&people, ped);
        if (people.size() > before) sources.push_back(ped);
      }
    }
    if (game::Nearby(sources[i], true, &found)) {
      for (const Entity& car : found) {
        if (kept(kept_vehicles, car) || vehicles::Owns(car) || !Within(car, me, eye)) continue;
        const size_t before = cars.size();
        AddOnce(&cars, car);
        // Its driver's own lists reach further along the road: traffic queued at a crossing out of the
        // person's list (filled with parked cars) was found that way.
        const Entity driver = cars.size() > before ? game::InSeat(car, -1) : Entity{};
        if (driver.valid() && !kept(kept_people, driver)) AddOnce(&sources, driver);
      }
    }
  }

  int people_gone = 0, cars_gone = 0;
  const bool held = g_held.load(), parked = g_parked.load();
  const int came_back = g_parked_cars.came_back();
  g_parked_cars.BeginSweep();
  // A vehicle with one of the street's at its wheel goes, with its people.
  for (Entity car : cars) {
    if (!game::Exists(car)) continue;
    const uint64_t model = game::ModelOf(car);
    const uint32_t kind = game::PopulationOf(car);
    if (kind == kMission || Train(model)) continue;
    // Never one the person's character has sat in: the game makes it again and again (core/parked_cars.h).
    float at[3] = {}, heading = 0;
    if (!game::Where(car, at, &heading)) continue;
    const bool sat_in = vehicles::SatIn(car, model, at);
    const Entity driver = game::InSeat(car, -1);
    const bool belongs = BoatOrAircraft(model);
    // Nothing of the city's stands in one of the film's vehicles. A car of the traffic that runs into one is traffic.
    bool touches = false;
    const uint64_t met = !driver.valid() || belongs ? vehicles::Meets(car, model, at, heading, &touches) : 0;
    ParkedCar one;
    one.model = model;
    for (int i = 0; i < 3; ++i) one.place[i] = at[i];
    one.population = kind;
    one.belongs = belongs;
    one.in_the_way = met != 0;
    one.sat_in = sat_in;
    one.under = std::min(me[1], eye[1]) - at[1];
    if (!driver.valid()) {
      if (!parked && met == 0) continue;
      for (int seat = 0; seat < 3; ++seat) one.someone = one.someone || game::InSeat(car, seat).valid();
      const ParkedStays stays = g_parked_cars.Ask(one);
      if (met != 0) SayInTheWay(car, model, kind, met, touches, stays == ParkedStays::kGoes);
      if (stays != ParkedStays::kGoes) continue;
      game::DeleteVehicle(&car);
      if (met != 0) vehicles::LandAgain(met);
      ++cars_gone;
      continue;
    }
    if (sat_in) continue;
    if ((!held && met == 0) || kept(kept_people, driver) || game::IsPlayer(driver) || game::PopulationOf(driver) == kMission) continue;
    bool carries_ours = false;
    std::vector<Entity> riders;
    for (int seat = -1; seat < 3; ++seat) {
      const Entity rider = game::InSeat(car, seat);
      if (!rider.valid()) continue;
      if (kept(kept_people, rider) || game::IsPlayer(rider) || game::PopulationOf(rider) == kMission || IsLeadModel(game::ModelOf(rider))) {
        carries_ours = true;
      }
      riders.push_back(rider);
    }
    if (carries_ours) continue;
    // In a city that is not held back it is remembered as a parked one is: one the airfield puts there again stays.
    if (!held && g_parked_cars.Ask(one) != ParkedStays::kGoes) {
      SayInTheWay(car, model, kind, met, touches, false);
      continue;
    }
    for (Entity rider : riders) {
      game::DeletePed(&rider);
      ++people_gone;
    }
    if (met != 0) SayInTheWay(car, model, kind, met, touches, true);
    game::DeleteVehicle(&car);
    if (met != 0) vehicles::LandAgain(met);
    ++cars_gone;
  }
  // People on foot go; those in a vehicle that stays (parked with someone in it, a mission's) stay.
  for (Entity ped : people) {
    if (!held) break;
    if (!game::Exists(ped) || game::IsPlayer(ped) || game::PopulationOf(ped) == kMission || IsLeadModel(game::ModelOf(ped))) continue;
    if (game::VehicleOf(ped).valid() || !game::Human(ped)) continue;   // animals stay: no traffic
    game::DeletePed(&ped);
    ++people_gone;
  }

  if (g_parked_cars.came_back() != came_back) {
    log::Line("population: %d parked cars taken out were there again: they are left there", g_parked_cars.came_back());
  }

  std::lock_guard<std::mutex> lock(g_mutex);
  ++g_state.sweeps;
  g_state.people_gone += static_cast<uint64_t>(people_gone);
  g_state.vehicles_gone += static_cast<uint64_t>(cars_gone);
  g_state.last_people = people_gone;
  g_state.last_vehicles = cars_gone;
  g_state.last_seen = static_cast<int>(people.size() + cars.size());
  if (people_gone + cars_gone > 0) {
    log::Line("population: %d people and %d vehicles of the city's taken out (%d looked at, %.0f s)", people_gone, cars_gone,
              g_state.last_seen, now);
  }
}

}  // namespace

void Hold(bool held, const std::string& by) {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_state.by = by;
  }
  if (g_held.exchange(held) != held) {
    log::Line("population: the city's people and traffic %s (%s)", held ? "held back" : "left to the game", by.c_str());
  }
}

void ClearParked(bool cleared) {
  if (g_parked.exchange(cleared) != cleared) log::Line("population: the parked cars around are %s", cleared ? "cleared away" : "left there");
}

std::atomic<bool> g_wish_read{false};

void Choose(bool held) {
  Hold(held, "the person's choice in World > Game people");
  Settings next = keys::Get();
  if (next.hold_people == held) return;
  next.hold_people = held;
  std::string error;
  if (!keys::Set(next, &error)) log::Line("population: the choice is not kept: %s", error.c_str());
}

State Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  State state = g_state;
  state.held = g_held.load();
  state.parked_cleared = g_parked.load();
  const uint64_t stepped = g_stepped.load();
  state.working = (state.held || state.parked_cleared) && stepped != 0 && GetTickCount64() - stepped < 500;
  return state;
}

std::atomic<bool> g_sweep_soon{false};
void SweepSoon() { g_sweep_soon.store(true); }

std::string Note(double elapsed) {
  constexpr double kFillsAgain = 8;   // seconds it is said for
  const uint64_t stepped = g_stepped.load();
  if (!g_held.load() || stepped == 0 || elapsed > kFillsAgain) return {};
  const double since = static_cast<double>(GetTickCount64() - stepped) / 1000;
  return since < kFillsAgain + 4 ? "The game's people and traffic are coming back" : std::string();
}

void Step(double now_seconds) {
  // The person's last choice (Settings::hold_people), taken once as the plugin comes.
  if (!g_wish_read.exchange(true) && keys::Get().hold_people) {
    Hold(true, "as the person last left World > Game people");
  }
  const bool clears = g_held.load() || g_parked.load();
  if (clears) g_stepped.store(GetTickCount64());
  if (g_held.load()) game::PopulationThisFrame(0.0f, 0.0f);
  if (!g_sweep_soon.exchange(false) && now_seconds < g_next && now_seconds > g_next - 2 * kEverySeconds) return;
  g_next = now_seconds + kEverySeconds;
  if (!clears && vehicles::List().empty()) return;   // the film's vehicles are kept clear in any city (vehicles::Meets)
  Sweep(now_seconds);
}

}  // namespace gta6d::population
