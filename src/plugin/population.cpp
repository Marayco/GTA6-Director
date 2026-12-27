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
#include "plugin/script_gate.h"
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
constexpr double kEverySeconds = 1.0;
// A vehicle of the street that goes faster than this has its engine running, metres a second.
constexpr float kRolls = 0.5f;

std::atomic<bool> g_parked{false};   // the parked cars go too
// When the last step was, GetTickCount64: it works while the director's camera is on.
std::atomic<uint64_t> g_stepped{0};
std::mutex g_mutex;
State g_state;
CityWish g_wish;   // under g_mutex
double g_next = 0;
CityHeld g_does = CityHeld::kNo;   // what the last step went by. On the script thread only.
// What was cleared away from where, so that nothing is taken out twice (core/parked_cars.h). On the script thread only.
ParkedCars g_parked_cars;

// Why one is out of sight.
enum class Why { kCity, kParked, kInTheWay };

struct Hidden {
  Entity entity;
  uint64_t model = 0;
  uint32_t how = 0;   // LeftHidden's
  Why why = Why::kCity;
  float place[3] = {};
  float velocity[3] = {}, spin[3] = {};   // a vehicle's
};
std::vector<Hidden> g_hidden;   // changed on the script thread only, and under g_mutex

bool Same(const Entity& a, const Entity& b) { return a.a == b.a && a.b == b.b; }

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

bool IsHidden(const Entity& entity) {
  return std::any_of(g_hidden.begin(), g_hidden.end(), [&](const Hidden& one) { return Same(one.entity, entity); });
}

// One the game has out of sight for its own reasons is left as it is. A vehicle is hidden with those in it (`how` of a rider:
// kRides, or 0 for one of a script's).
bool Hide(const Entity& entity, uint32_t how, Why why) {
  if (IsHidden(entity) || !game::Shown(entity)) return false;
  Hidden one;
  one.entity = entity;
  one.model = game::ModelOf(entity);
  one.how = how;
  one.why = why;
  if (one.model == 0 || !game::Where(entity, one.place, nullptr)) return false;
  if (how & LeftHidden::kHeld) {
    if (!game::Solid(entity)) one.how |= LeftHidden::kNotSolid;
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
    g_hidden.push_back(one);
  }
  if (one.how & LeftHidden::kHeld) game::Ghost(entity, true);
  else game::Show(entity, false);
  if (one.how & LeftHidden::kRides) game::Invincible(entity, true);
  if (one.how & LeftHidden::kEngine) game::Engine(entity, false);
  return true;
}

// Those hidden for `why` are as they were; all of them for none. One that is gone meanwhile, or another one's by now, is
// only forgotten.
void GiveBackFor(const Why* why) {
  std::vector<Hidden> back;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (std::none_of(g_hidden.begin(), g_hidden.end(), [&](const Hidden& one) { return !why || one.why == *why; })) return;
    const auto stays = std::stable_partition(g_hidden.begin(), g_hidden.end(), [&](const Hidden& one) { return why && one.why != *why; });
    back.assign(stays, g_hidden.end());
    g_hidden.erase(stays, g_hidden.end());
  }
  int there = 0;
  for (const Hidden& one : back) {
    if (one.why != Why::kCity) g_parked_cars.PutBack(one.model, one.place);
    if (!BringBack({one.entity.a, one.entity.b, one.model, one.how})) continue;
    ++there;
    if ((one.how & LeftHidden::kVehicle) && (one.how & LeftHidden::kHeld)) {
      game::SetVelocity(one.entity, one.velocity);
      game::SpinAsRead(one.entity, one.spin);
    }
  }
  log::Line("population: %d of the city's are back as they were, %zu are gone", there, back.size() - static_cast<size_t>(there));
}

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

  int people_gone = 0, cars_gone = 0, people_hidden = 0, cars_hidden = 0;
  const bool parked = g_parked.load();
  const CityHeld held = g_does;
  // Nothing is deleted unless it is certain that no script of the game is at work here: a mission has the person's character
  // (measured), a cutscene has nobody for a character, and what a script has around it may be waited for.
  bool free = script_gate::Nobodys(player);
  if (free && (held == CityHeld::kOut || parked || !vehicles::List().empty())) {
    const auto nobodys = [](const Entity& one) { return !game::Exists(one) || script_gate::Nobodys(one); };
    free = std::all_of(people.begin(), people.end(), nobodys) && std::all_of(cars.begin(), cars.end(), nobodys);
  }
  const int came_back = g_parked_cars.came_back();
  g_parked_cars.BeginSweep();
  // A vehicle with one of the street's at its wheel goes, with its people.
  for (Entity car : cars) {
    if (!game::Exists(car) || IsHidden(car)) continue;
    const uint64_t model = game::ModelOf(car);
    const uint32_t kind = game::PopulationOf(car);
    if (Train(model)) continue;
    const bool scripts = !script_gate::Nobodys(car);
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
      // A script's stays while one is at work; else only an aircraft or a boat of the place can be one, and is hidden.
      const bool goes = stays == ParkedStays::kGoes && (free || (!scripts && StreetsOwn(kind)));
      if (met != 0) SayInTheWay(car, model, kind, met, touches, goes);
      if (!goes) {
        if (stays == ParkedStays::kGoes) g_parked_cars.PutBack(one.model, one.place);
        continue;
      }
      if (free && !scripts && StreetsOwn(kind)) {
        game::DeleteVehicle(&car);
        ++cars_gone;
      } else if (Hide(car, LeftHidden::kVehicle | LeftHidden::kHeld, met != 0 ? Why::kInTheWay : Why::kParked)) {
        ++cars_hidden;
      }
      if (met != 0) vehicles::LandAgain(met);
      continue;
    }
    if (sat_in) continue;
    if ((held == CityHeld::kNo && met == 0) || kept(kept_people, driver) || game::IsPlayer(driver)) continue;
    // One that stands in a film's vehicle is hidden whatever is held; a script's stays.
    CityAct act = held == CityHeld::kNo ? WhatBecomes(CityHeld::kHidden, kind, scripts, free) : WhatBecomes(held, kind, scripts, free);
    bool carries_ours = false;
    std::vector<Entity> riders;
    for (int seat = -1; seat < 3; ++seat) {
      const Entity rider = game::InSeat(car, seat);
      if (!rider.valid()) continue;
      if (kept(kept_people, rider) || game::IsPlayer(rider) || IsLeadModel(game::ModelOf(rider))) carries_ours = true;
      if (!StreetsOwn(game::PopulationOf(rider)) || !script_gate::Nobodys(rider)) act = act == CityAct::kStays ? act : CityAct::kNotDrawn;
      riders.push_back(rider);
    }
    if (carries_ours || act == CityAct::kStays || (held == CityHeld::kNo && act == CityAct::kNotDrawn)) continue;
    if (met != 0) SayInTheWay(car, model, kind, met, touches, act != CityAct::kNotDrawn);
    const Why why = held == CityHeld::kNo ? Why::kInTheWay : Why::kCity;
    if (act == CityAct::kTakeOut) {
      for (Entity rider : riders) {
        game::DeletePed(&rider);
        ++people_gone;
      }
      game::DeleteVehicle(&car);
      ++cars_gone;
    } else {
      const bool whole = act == CityAct::kHide;
      if (!Hide(car, LeftHidden::kVehicle | (whole ? LeftHidden::kHeld : 0), why)) continue;
      ++cars_hidden;
      for (const Entity& rider : riders) people_hidden += Hide(rider, whole ? LeftHidden::kRides : 0, why) ? 1 : 0;
    }
    if (met != 0 && act != CityAct::kNotDrawn) vehicles::LandAgain(met);
  }
  // People on foot go; those in a vehicle that stays (parked with someone in it, a mission's) stay.
  for (Entity ped : people) {
    if (held == CityHeld::kNo) break;
    if (!game::Exists(ped) || IsHidden(ped) || game::IsPlayer(ped) || IsLeadModel(game::ModelOf(ped))) continue;
    if (game::VehicleOf(ped).valid() || !game::Human(ped)) continue;   // animals stay: no traffic
    const CityAct act = WhatBecomes(held, game::PopulationOf(ped), !script_gate::Nobodys(ped), free);
    if (act == CityAct::kStays) continue;
    if (act == CityAct::kTakeOut) {
      game::DeletePed(&ped);
      ++people_gone;
    } else if (Hide(ped, act == CityAct::kHide ? LeftHidden::kHeld : 0, Why::kCity)) {
      ++people_hidden;
    }
  }

  if (g_parked_cars.came_back() != came_back) {
    log::Line("population: %d parked cars taken out were there again: they are left there", g_parked_cars.came_back());
  }

  std::lock_guard<std::mutex> lock(g_mutex);
  g_hidden.erase(std::remove_if(g_hidden.begin(), g_hidden.end(), [](const Hidden& one) { return !game::Exists(one.entity); }), g_hidden.end());
  g_state.put_out += static_cast<uint64_t>(people_hidden + cars_hidden);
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
  if (people_hidden + cars_hidden > 0) {
    log::Line("population: %d people and %d vehicles of the city's hidden (%zu now, %d looked at%s)", people_hidden, cars_hidden, g_hidden.size(),
              g_state.last_seen, free ? "" : ", a script of the game is at work");
  }
}

}  // namespace

void OfTheFilm(int people, bool street) {
  std::lock_guard<std::mutex> lock(g_mutex);
  Wish([&] {
    g_wish.film = people;
    g_wish.street = street;
  });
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

std::atomic<bool> g_sweep_soon{false};
void SweepSoon() { g_sweep_soon.store(true); }

std::string Note(double elapsed) {
  constexpr double kFillsAgain = 8;   // seconds it is said for
  const uint64_t stepped = g_stepped.load();
  // Those that were hidden are there at once.
  if (Get().how != CityHeld::kOut || stepped == 0 || elapsed > kFillsAgain) return {};
  const double since = static_cast<double>(GetTickCount64() - stepped) / 1000;
  return since < kFillsAgain + 4 ? "The game's people and traffic are coming back" : std::string();
}

void Step(double now_seconds) {
  // The person's last choice (Settings::hold_people), taken once as the plugin comes.
  if (!g_wish_read.exchange(true) && keys::Get().hold_people) {
    std::lock_guard<std::mutex> lock(g_mutex);
    Wish([] { g_wish.setting = true; });
  }
  const CityHeld how = Get().how;
  if (how != g_does) {
    g_does = how;
    g_next = 0;
    constexpr Why kCity = Why::kCity;
    GiveBackFor(&kCity);   // a sweep in this very step hides them again, or takes them out
  }
  if (!g_parked.load()) {
    constexpr Why kParked = Why::kParked;
    GiveBackFor(&kParked);
  }
  const bool clears = how != CityHeld::kNo || g_parked.load();
  if (clears) g_stepped.store(GetTickCount64());
  if (how != CityHeld::kNo) game::PopulationThisFrame(0.0f, 0.0f);
  if (!g_sweep_soon.exchange(false) && now_seconds < g_next && now_seconds > g_next - 2 * kEverySeconds) return;
  g_next = now_seconds + kEverySeconds;
  if (!clears && vehicles::List().empty()) return;   // the film's vehicles are kept clear in any city (vehicles::Meets)
  Sweep(now_seconds);
}

bool BringBack(const LeftHidden& one) {
  const Entity entity{one.a, one.b};
  if (!game::Exists(entity) || game::ModelOf(entity) != one.model) return false;
  if (one.how & LeftHidden::kHeld) {
    game::Ghost(entity, false);
    if (one.how & LeftHidden::kNotSolid) game::Collides(entity, false);
  } else {
    game::Show(entity, true);
  }
  if (one.how & LeftHidden::kRides) game::Invincible(entity, false);
  if (one.how & LeftHidden::kEngine) game::Engine(entity, true);
  return true;
}

void GiveBack() {
  GiveBackFor(nullptr);
  g_next = 0;   // the camera may come on again at once
}

std::vector<LeftHidden> StillHidden() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<LeftHidden> still;
  for (const Hidden& one : g_hidden) still.push_back({one.entity.a, one.entity.b, one.model, one.how});
  return still;
}

}  // namespace gta6d::population
