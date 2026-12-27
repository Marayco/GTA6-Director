#include "plugin/population.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <windows.h>

#include "core/city_sweep.h"
#include "core/leads.h"
#include "core/model_key.h"
#include "core/parked_cars.h"
#include "core/ride.h"
#include "plugin/actors.h"
#include "plugin/fly.h"
#include "plugin/game.h"
#include "plugin/keys.h"
#include "plugin/log.h"
#include "plugin/pools.h"
#include "plugin/props.h"
#include "plugin/script_gate.h"
#include "plugin/spawn.h"
#include "plugin/vehicles.h"

namespace gta6d::population {
namespace {

using game::Entity;

// How far from the person's character or the camera a sweep reaches, metres (Kerosene's: 100).
constexpr float kReach = 120.0f;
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

const Hidden* HiddenOne(const Entity& entity) {
  const auto one = std::find_if(g_hidden.begin(), g_hidden.end(), [&](const Hidden& hidden) { return Same(hidden.entity, entity); });
  return one == g_hidden.end() ? nullptr : &*one;
}
bool IsHidden(const Entity& entity) { return HiddenOne(entity) != nullptr; }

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

CityKey KeyOf(const Entity& entity) { return {entity.a, entity.b}; }
Entity EntityOf(const CityKey& key) {
  Entity entity;
  entity.a = key.first;
  entity.b = key.second;
  return entity;
}

void AddOnce(std::vector<Entity>* list, const Entity& entity) {
  if (!entity.valid()) return;
  for (const Entity& had : *list) {
    if (Same(had, entity)) return;
  }
  list->push_back(entity);
}

bool Has(const std::vector<Entity>& list, const Entity& entity) {
  return std::any_of(list.begin(), list.end(), [&](const Entity& one) { return Same(one, entity); });
}

// Metres from the camera; below 0 for one that is out of reach of both the camera and the person's character.
float Away(const Entity& entity, const float me[3], const float eye[3]) {
  float at[3] = {};
  if (!game::Where(entity, at, nullptr)) return -1;
  const auto from = [&](const float c[3]) { return std::hypot(at[0] - c[0], at[1] - c[1], at[2] - c[2]); };
  const float away = from(eye);
  return away <= kReach || from(me) <= kReach ? away : -1;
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

// A sweep on its way: over as many steps as it takes (core/city_sweep.h).
struct Round {
  CityRound of;
  uint64_t asked = 0;      // SweepSoon's
  CityHeld held = CityHeld::kNo;
  bool parked = false;
  bool free = true;        // nobody of a script's was found; what is deleted goes by it
  size_t owners = 0;       // of so many it is known
  bool owners_known = false;
  int came_back = 0;
  int people_gone = 0, cars_gone = 0, people_hidden = 0, cars_hidden = 0;
};
std::unique_ptr<Round> g_round;   // on the script thread only

// What a step of it goes by.
struct Around {
  Entity player;
  float me[3] = {}, eye[3] = {};
  std::vector<Entity> kept_people, kept_vehicles;   // the person's and the film's, never taken
};

bool LookAround(Around* around) {
  const Entity player = game::Player();
  if (!game::Exists(player) || !game::Where(player, around->me, nullptr)) return false;
  around->player = player;
  const fly::State camera = fly::Get();
  std::copy_n(camera.flying ? camera.position : around->me, 3, around->eye);
  std::vector<Entity>& people = around->kept_people;
  AddOnce(&people, player);
  for (const actors::Actor& actor : actors::List()) AddOnce(&people, actor.ped);
  for (const Entity& stand_in : props::StandIns()) AddOnce(&people, stand_in);   // what floor cash is fastened to
  for (const Entity& made : spawn::Unclaimed()) AddOnce(&people, made);  // made, not yet taken by who asked
  AddOnce(&around->kept_vehicles, game::VehicleOf(player));
  AddOnce(&around->kept_vehicles, game::LastVehicle());
  for (const vehicles::Vehicle& vehicle : vehicles::List()) AddOnce(&around->kept_vehicles, vehicle.entity);
  return true;
}

// Everybody near from the game's own stores. False where they cannot be read (plugin/pools.h).
bool CollectFromTheStores(Round* round, const Around& around) {
  if (!pools::Known(around.player)) return false;
  std::vector<pools::Near> near_it;
  const bool apart = std::hypot(around.me[0] - around.eye[0], around.me[1] - around.eye[1], around.me[2] - around.eye[2]) > 1.0f;
  for (const pools::Kind kind : {pools::Kind::Vehicles, pools::Kind::People}) {
    for (const float* place : {around.eye, around.me}) {
      if (place == around.me && !apart) continue;
      if (!pools::Around(kind, place, kReach, &near_it, nullptr, pools::kMostAtAll)) return false;
      for (const pools::Near& one : near_it) {
        // Those near the character alone are out of the camera's reach.
        if (!round->of.Met(KeyOf(one.entity))) round->of.Add(KeyOf(one.entity), kind == pools::Kind::Vehicles, one.away + (place == around.me ? kReach : 0));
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
      if (Has(cars ? around.kept_vehicles : around.kept_people, one) || round->of.Met(KeyOf(one))) continue;
      budget->Spend(2);
      const float away = Away(one, around.me, around.eye);
      if (away < 0) continue;
      round->of.Add(KeyOf(one), cars, away);
      // A driver's own lists reach further along the road: traffic queued at a crossing out of the person's list (filled
      // with parked cars) was found that way.
      const Entity next = cars ? game::InSeat(one, -1) : one;
      if (next.valid() && !Has(around.kept_people, next)) round->of.Source(KeyOf(next), !IsHidden(next));
    }
  }
}

// A vehicle with one of the street's at its wheel goes, with its people.
void LookAtVehicle(Round* round, const Around& around, Entity car, CityBudget* budget) {
  budget->Spend(1);
  if (Has(around.kept_vehicles, car) || vehicles::Owns(car) || IsHidden(car) || !game::Exists(car)) return;
  budget->Spend(20);
  const bool free = round->free;
  const uint64_t model = game::ModelOf(car);
  const uint32_t kind = game::PopulationOf(car);
  if (Train(model)) return;
  const bool scripts = !script_gate::Nobodys(car);
  // Never one the person's character has sat in: the game makes it again and again (core/parked_cars.h).
  float at[3] = {}, heading = 0;
  if (!game::Where(car, at, &heading)) return;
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
  one.under = std::min(around.me[1], around.eye[1]) - at[1];
  if (!driver.valid()) {
    if (!round->parked && met == 0) return;
    one.someone = !RidersOf(car, model).empty();
    const ParkedStays stays = g_parked_cars.Ask(one);
    // A script's stays while one is at work; else only an aircraft or a boat of the place can be one, and is hidden.
    const bool goes = stays == ParkedStays::kGoes && (free || (!scripts && StreetsOwn(kind)));
    if (met != 0) SayInTheWay(car, model, kind, met, touches, goes);
    if (!goes) {
      if (stays == ParkedStays::kGoes) g_parked_cars.PutBack(one.model, one.place);
      return;
    }
    if (free && !scripts && StreetsOwn(kind)) {
      game::DeleteVehicle(&car);
      ++round->cars_gone;
    } else if (Hide(car, LeftHidden::kVehicle | LeftHidden::kHeld, met != 0 ? Why::kInTheWay : Why::kParked)) {
      ++round->cars_hidden;
    }
    if (met != 0) vehicles::LandAgain(met);
    return;
  }
  if (sat_in) return;
  if ((round->held == CityHeld::kNo && met == 0) || Has(around.kept_people, driver) || game::IsPlayer(driver)) return;
  // One that stands in a film's vehicle is hidden whatever is held; a script's stays.
  CityAct act = WhatBecomes(round->held == CityHeld::kNo ? CityHeld::kHidden : round->held, kind, scripts, free);
  bool carries_ours = false;
  const std::vector<Entity> riders = RidersOf(car, model);
  for (const Entity& rider : riders) {
    if (Has(around.kept_people, rider) || game::IsPlayer(rider) || IsLeadModel(game::ModelOf(rider))) carries_ours = true;
    if (!StreetsOwn(game::PopulationOf(rider)) || !script_gate::Nobodys(rider)) act = act == CityAct::kStays ? act : CityAct::kNotDrawn;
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
    for (const Entity& rider : riders) round->people_hidden += Hide(rider, whole ? LeftHidden::kRides : 0, why) ? 1 : 0;
  }
  if (met != 0 && act != CityAct::kNotDrawn) vehicles::LandAgain(met);
}

// People on foot go, and who is in a hidden vehicle and was on none of the seats asked for; those in a vehicle that stays
// (parked with someone in it, a mission's) stay.
void LookAtPerson(Round* round, const Around& around, Entity ped, CityBudget* budget) {
  budget->Spend(1);
  if ((round->held == CityHeld::kNo && g_hidden.empty()) || Has(around.kept_people, ped) || IsHidden(ped) || !game::Exists(ped)) return;
  budget->Spend(8);
  if (game::IsPlayer(ped) || IsLeadModel(game::ModelOf(ped))) return;
  if (const Entity car = game::VehicleOf(ped); car.valid()) {
    const Hidden* with = HiddenOne(car);
    if (!with) return;
    const CityAct vehicle = with->how & LeftHidden::kHeld ? CityAct::kHide : CityAct::kNotDrawn;
    const CityAct act = WhatBecomesOfARider(vehicle, game::PopulationOf(ped), !script_gate::Nobodys(ped));
    if (act != CityAct::kStays && Hide(ped, act == CityAct::kHide ? LeftHidden::kRides : 0, with->why)) ++round->people_hidden;
    return;
  }
  if (round->held == CityHeld::kNo || !game::Human(ped)) return;   // animals stay: no traffic
  const CityAct act = WhatBecomes(round->held, game::PopulationOf(ped), !script_gate::Nobodys(ped), round->free);
  if (act == CityAct::kStays) return;
  budget->Spend(8);
  if (act == CityAct::kTakeOut) {
    game::DeletePed(&ped);
    ++round->people_gone;
  } else if (Hide(ped, act == CityAct::kHide ? LeftHidden::kHeld : 0, Why::kCity)) {
    ++round->people_hidden;
  }
}

void BeginRound(uint64_t asked, const Around& around) {
  g_round = std::make_unique<Round>();
  g_round->asked = asked;
  g_round->held = g_does;
  g_round->parked = g_parked.load();
  g_round->came_back = g_parked_cars.came_back();
  g_parked_cars.BeginSweep();
  if (CollectFromTheStores(g_round.get(), around)) g_round->of.Collected();
  else StartFromTheLists(g_round.get(), around);
}

void EndRound(double now) {
  const Round round = std::move(*g_round);
  g_round.reset();
  g_next = now + kEverySeconds;
  if (g_parked_cars.came_back() != round.came_back) {
    log::Line("population: %d parked cars taken out were there again: they are left there", g_parked_cars.came_back());
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_hidden.erase(std::remove_if(g_hidden.begin(), g_hidden.end(), [](const Hidden& one) { return !game::Exists(one.entity); }), g_hidden.end());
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
  CityBudget budget;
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
  if (!round->owners_known) {
    if (round->held == CityHeld::kOut || round->parked || !vehicles::List().empty()) {
      const std::vector<CityRound::Found>& found = round->of.found();
      for (; round->free && round->owners < found.size(); ++round->owners) {
        if (!more()) return;
        budget.Spend(2);
        const Entity one = EntityOf(found[round->owners].who);
        const bool ours = Has(found[round->owners].vehicle ? around.kept_vehicles : around.kept_people, one) || vehicles::Owns(one);
        round->free = ours || !game::Exists(one) || script_gate::Nobodys(one);
      }
    }
    round->owners_known = true;
  }
  CityRound::Found one;
  while (more()) {
    if (!round->of.Next(&one)) return EndRound(now);
    if (one.vehicle) LookAtVehicle(round, around, EntityOf(one.who), &budget);
    else LookAtPerson(round, around, EntityOf(one.who), &budget);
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

void Step(double now_seconds) {
  // The person's last choice (Settings::hold_people), taken once as the plugin comes.
  if (!g_wish_read.exchange(true) && keys::Get().hold_people) {
    std::lock_guard<std::mutex> lock(g_mutex);
    Wish([] { g_wish.setting = true; });
  }
  const CityHeld how = Get().how;
  const bool parked = g_parked.load();
  if (how != g_does) {
    g_does = how;
    g_next = 0;
    constexpr Why kCity = Why::kCity;
    GiveBackFor(&kCity);   // a sweep hides them again, or takes them out
  }
  if (!parked) {
    constexpr Why kParked = Why::kParked;
    GiveBackFor(&kParked);
  }
  if (g_round && (g_round->held != how || g_round->parked != parked)) g_round.reset();
  const bool clears = how != CityHeld::kNo || parked;
  if (clears) g_stepped.store(GetTickCount64());
  if (how != CityHeld::kNo) game::PopulationThisFrame(0.0f, 0.0f);
  static uint64_t answers = 0;   // the last ask a sweep was begun for
  const uint64_t asked = g_asked.load();
  if (asked != answers) g_round.reset();
  else if (!g_round && now_seconds < g_next && now_seconds > g_next - 2 * kEverySeconds) return;
  Around around;
  // The film's vehicles are kept clear in any city (vehicles::Meets).
  if ((!clears && vehicles::List().empty()) || !LookAround(&around)) {
    g_round.reset();
    answers = asked;
    g_next = now_seconds + kEverySeconds;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_state.answered = asked;
    return;
  }
  if (!g_round) {
    answers = asked;
    g_next = now_seconds + kEverySeconds;
    BeginRound(asked, around);
  }
  GoOn(now_seconds, around);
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
  g_round.reset();
  g_next = 0;   // the camera may come on again at once
}

std::vector<LeftHidden> StillHidden() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<LeftHidden> still;
  for (const Hidden& one : g_hidden) still.push_back({one.entity.a, one.entity.b, one.model, one.how});
  return still;
}

}  // namespace gta6d::population
