#include "plugin/games_cars.h"

#include <algorithm>
#include <mutex>
#include <string>

#include "core/games_car.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/script_gate.h"
#include "plugin/script_tick.h"
#include "plugin/vehicles.h"

namespace gta6d::games_cars {
namespace {

using game::Entity;

struct Seen {
  Entity car;
  uint64_t model = 0;
  GamesCarOwner owner;
  std::vector<VehiclePart> look;
};
std::mutex g_mutex;
std::vector<Seen> g_seen;   // of the last recording

// Those they sat in, once each.
std::vector<Entity> SatIn(const record::Played& played) {
  std::vector<Entity> cars;
  const auto add = [&](const Entity& car) {
    if (car.valid() && std::find(cars.begin(), cars.end(), car) == cars.end()) cars.push_back(car);
  };
  Entity last;
  const auto add_again = [&](const Entity& car) {   // a sample a tick: mostly the same
    if (!(car == last)) add(car);
    last = car;
  };
  for (const record::CarSample& sample : played.car) add_again(sample.car);
  for (const record::Other& other : played.others) {
    if (!other.with) continue;
    if (other.vehicle) add(other.entity);
    for (const record::OtherSample& sample : other.samples) add_again(sample.car);
  }
  return cars;
}

Seen Read(const Entity& car) {
  Seen one;
  one.car = car;
  one.model = game::ModelOf(car);
  one.owner.script = script_gate::OwnerOf(car);
  one.owner.read = one.owner.script != 0 || script_gate::Nobodys(car);
  if (FilmMayHave(one.owner)) return one;
  one.look = vehicles::ReadLook(car);
  log::Line("games cars: the vehicle %016llX the recording had somebody in is of the script %d: the film makes its own",
            static_cast<unsigned long long>(one.model), one.owner.script);
  return one;
}

}  // namespace

void SeeThem(const record::Played& played) {
  constexpr uint32_t kWaitMs = 500;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_seen.clear();
  }
  const std::vector<Entity> cars = SatIn(played);
  if (cars.empty()) return;
  std::vector<Seen> seen;
  std::string error;
  const bool ran = script_tick::Run(
      [&] {
        for (const Entity& car : cars) {
          if (game::Exists(car) && vehicles::IdOf(car) == 0) seen.push_back(Read(car));
        }
      },
      kWaitMs, &error);
  if (!ran) {
    log::Line("games cars: whose the %zu vehicles of the recording are is not known, the film makes its own: %s", cars.size(), error.c_str());
    return;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_seen = std::move(seen);
}

bool FilmMayHave(const Entity& car) {
  std::lock_guard<std::mutex> lock(g_mutex);
  return std::any_of(g_seen.begin(), g_seen.end(), [&](const Seen& one) { return one.car == car && gta6d::FilmMayHave(one.owner); });
}

std::vector<VehiclePart> LookOf(const Entity& car) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Seen& one : g_seen) {
    if (one.car == car) return one.look;
  }
  return {};
}

}  // namespace gta6d::games_cars
