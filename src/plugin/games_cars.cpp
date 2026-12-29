#include "plugin/games_cars.h"

#include <algorithm>
#include <mutex>
#include <string>

#include "core/games_car.h"
#include "plugin/actors.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/population.h"
#include "plugin/record.h"
#include "plugin/script_gate.h"
#include "plugin/script_tick.h"
#include "plugin/vehicles.h"

namespace gta6d::games_cars {
namespace {

using game::Entity;
using natives::Args;
using natives::Call;

// As plugin/game.cpp and plugin/vehicles.cpp call them.
constexpr uint64_t kSetEntityAsMissionEntity = 0xF7D1A79123E63D77ull;   // (entity, bool, whether also from another script)
constexpr uint64_t kSetVehicleEngineOn = 0x3465D18749B305EBull;        // (vehicle, on, at once, no start by itself)
// (where the entity's two cells are): only for the script that has it, and the cells are empty after it. Read in the game's code.
constexpr uint64_t kSetEntityAsNoLongerNeeded = 0xE9D4698BB68E2D07ull;

struct Known {
  Entity car;
  uint64_t model = 0;
  GamesCarOwner owner;
  std::vector<VehiclePart> look;
  GamesCarHome home;
  GamesCarHome from;       // where BringHome had it from
  bool came = false;       // ... and it can go back there
  bool out = false;        // the film has it, or it is not home yet
  int32_t claimed_in = 0;  // the game's thread the Director's claim on it is in, 0 for none
  CarSince since = CarSince::kFilms;
  float since_at[3] = {};
};
// Changed on the script thread, but for Taken. Nothing of another part of the plugin is called under its lock.
std::mutex g_mutex;
std::vector<Known> g_known;

bool Find(const Entity& car, Known* out) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto one = std::find_if(g_known.begin(), g_known.end(), [&](const Known& known) { return known.car == car; });
  if (one == g_known.end()) return false;
  *out = *one;
  return true;
}
void Keep(const Known& known) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto one = std::find_if(g_known.begin(), g_known.end(), [&](const Known& had) { return had.car == known.car; });
  if (one == g_known.end()) g_known.push_back(known);
  else *one = known;
}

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

// How it is now. False where the game does not say where it is.
bool ReadHome(const Entity& car, GamesCarHome* home) {
  GamesCarHome now;
  if (!game::Origin(car, now.at) || !game::Turn(car, now.turn)) return false;
  if (!game::Velocity(car, now.velocity) || !game::Spin(car, now.spin)) {
    std::fill_n(now.velocity, 3, 0.0f);
    std::fill_n(now.spin, 3, 0.0f);
  }
  now.over = GroundBelow(now.at);
  now.engine = game::EngineRuns(car);
  const Entity player = game::Player();
  if (player.valid() && game::VehicleOf(player) == car) {
    const int places = std::clamp(game::PlacesOn(game::ModelOf(car)), 2, 32);
    for (int seat = 0; seat < places && now.seat < 0; ++seat) {
      if (game::InSeat(car, seat - 1) == player) now.seat = seat;
    }
  }
  *home = now;
  return true;
}

// One the film has not.
Known Read(const Entity& car, int32_t claimed_in) {
  Known one;
  one.car = car;
  one.model = game::ModelOf(car);
  one.claimed_in = claimed_in;
  one.owner.script = script_gate::OwnerOf(car);
  one.owner.ours = ClaimIsOurs(claimed_in, one.owner.script);
  one.owner.read = (one.owner.script != 0 || script_gate::Nobodys(car)) && ReadHome(car, &one.home);
  if (gta6d::FilmMayHave(one.owner)) return one;
  one.look = vehicles::ReadLook(car);
  log::Line("games cars: the vehicle %016llX the recording had somebody in is of the script %d: the film makes its own",
            static_cast<unsigned long long>(one.model), one.owner.script);
  return one;
}

// Where the recording last saw one the person drove, at rest: for when the game cannot be asked as it ends.
bool LastSeen(const record::Played& played, const Entity& car, GamesCarHome* home) {
  GamesCarHome seen;
  seen.over = kAnyGround;
  const auto take = [&](const auto& sample) {
    std::copy_n(sample.place, 3, seen.at);
    std::copy_n(sample.turn, 3, seen.turn);
    seen.engine = sample.engine;
    *home = seen;
    return true;
  };
  for (auto sample = played.car.rbegin(); sample != played.car.rend(); ++sample) {
    if (!(sample->car == car)) continue;
    // They sit in it still, if that was the last there was of them.
    if (sample == played.car.rbegin() && (played.body.empty() || sample->seconds >= played.body.back().seconds)) seen.seat = sample->seat;
    return take(*sample);
  }
  for (const record::Other& other : played.others) {
    if (other.vehicle && other.entity == car && !other.samples.empty()) return take(other.samples.back());
  }
  return false;
}

void PutAt(const Entity& car, const GamesCarHome& place) {
  game::SetTurn(car, place.turn);
  game::PutOrigin(car, place.at, place.turn[2]);
  game::SetTurn(car, place.turn);
}

}  // namespace

float GroundBelow(const float at[3]) {
  constexpr float kOver = 1.5f;   // metres: a jump's height, or a wheel in the road
  float ground = 0;
  return game::Ground(at, &ground, at[1] + kOver) ? std::max(0.0f, at[1] - ground) : -1.0f;
}

void SeeThem(const record::Played& played) {
  constexpr uint32_t kWaitMs = 500;
  const auto forget = [](bool may_ask) {   // the last recording's, but for those that are out or still claimed
    std::lock_guard<std::mutex> lock(g_mutex);
    g_known.erase(std::remove_if(g_known.begin(), g_known.end(),
                                 [&](const Known& one) { return (!one.out && one.claimed_in == 0) || (may_ask && !game::Exists(one.car)); }),
                  g_known.end());
    for (Known& one : g_known) one.owner = {};
  };
  const std::vector<Entity> cars = SatIn(played);
  std::string error;
  const bool ran = script_tick::Run(
      [&] {
        forget(true);
        for (const Entity& car : cars) {
          if (!game::Exists(car)) continue;
          Known had;
          const bool known = Find(car, &had);
          if (known && had.out) TakenBack(car);
          else if (vehicles::IdOf(car) == 0) Keep(Read(car, known ? had.claimed_in : 0));
        }
      },
      kWaitMs, &error);
  if (ran) return;
  forget(false);
  {
    // Those the film had already it has again, and is about to move: that is no driving of the person's (TakenBack).
    std::lock_guard<std::mutex> lock(g_mutex);
    for (Known& one : g_known) {
      GamesCarHome seen;
      if (!one.out || one.since != CarSince::kPersons || !LastSeen(played, one.car, &seen)) continue;
      one.home = HomeTakenBack(one.home, one.since, one.since_at, seen);
      one.since = CarSince::kFilms;
    }
  }
  if (!cars.empty()) log::Line("games cars: whose the %zu vehicles of the recording are is not known, the film makes its own: %s", cars.size(), error.c_str());
}

bool FilmMayHave(const Entity& car) {
  Known one;
  return Find(car, &one) && gta6d::FilmMayHave(one.owner);
}

std::vector<VehiclePart> LookOf(const Entity& car) {
  Known one;
  return Find(car, &one) ? one.look : std::vector<VehiclePart>{};
}

void Taken(const Entity& car) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Known& one : g_known) {
    if (!(one.car == car) || !gta6d::FilmMayHave(one.owner)) continue;
    one.out = true;
    one.since = CarSince::kFilms;
  }
}

void Claim(const Entity& car) {
  Known one;
  if (!Find(car, &one) || !one.out) return;
  const int32_t here = script_gate::ThisThread();
  // Not from a script that has it: one may have taken it since the recording ended.
  Call(kSetEntityAsMissionEntity, Args().E(car).B(true).B(false));
  if (script_gate::Nobodys(car)) Call(kSetEntityAsMissionEntity, Args().E(car).B(true).B(true));
  if (here != 0 && script_gate::OwnerOf(car) == here) one.claimed_in = here;
  Keep(one);
}

void LetGo(const Entity& car) {
  Known one;
  if (!Find(car, &one) || !one.out || !game::Origin(car, one.since_at)) return;
  one.since = CarSince::kPersons;
  Keep(one);
}

void TakenBack(const Entity& car) {
  Known one;
  GamesCarHome now;
  if (!Find(car, &one) || !one.out || one.since != CarSince::kPersons) return;
  if (ReadHome(car, &now)) one.home = HomeTakenBack(one.home, one.since, one.since_at, now);
  one.since = CarSince::kFilms;
  Keep(one);
}

void PutOut(const Entity& car) {
  Known one;
  if (!Find(car, &one) || !one.out || !game::Where(game::Player(), one.since_at, nullptr)) return;
  one.since = CarSince::kPutOut;
  Keep(one);
}

bool BringHome(const Entity& car, bool leaving) {
  Known one;
  if (!Find(car, &one) || !one.out) return false;
  float now[3] = {};
  const bool there = game::Origin(car, now);
  if (!there || DrivenOn(one.since, one.since_at, now)) {
    log::Line("games cars: %016llX %s", static_cast<unsigned long long>(one.model), there ? "stays where the person drove it" : "is gone from the game");
    Release(car);
    return false;
  }
  if (!GoesHome(leaving, GroundIsLoaded(one.home.over, GroundBelow(one.home.at)))) {
    log::Line("games cars: %016llX stays here as the Director goes: no ground is loaded where it was, %.1f m away", static_cast<unsigned long long>(one.model),
              static_cast<double>(FarFrom(now, one.home.at)));
    Release(car);
    return false;
  }
  one.came = ReadHome(car, &one.from);
  if (one.from.over < 0) one.from.over = kAnyGround;   // the camera may be elsewhere, and the ground there with it
  const Entity player = game::Player();
  float stands[3] = {};
  const bool sits = game::VehicleOf(player).valid();
  const bool with_it = game::Where(player, stands, nullptr) && DriverGoesHome(one.home.seat, one.since, sits, one.since_at, stands);
  PutAt(car, one.home);
  population::ComesHome(car, one.home);
  if (!one.home.engine) Call(kSetVehicleEngineOn, Args().E(car).B(false).B(true).B(false));   // who gets in can start it
  bool seated = false;
  if (with_it) {
    const Entity theirs = game::InSeat(car, one.home.seat - 1);
    if (theirs.valid() && !(theirs == player)) {   // the film's: out of it first, to where the person stands
      const float feet[3] = {stands[0], stands[1] - actors::kMiddleOverFeet, stands[2]};
      game::LetGoFromSeat(theirs, false);
      game::Put(theirs, feet, one.from.turn[2]);
    }
    game::Seat(player, car, one.home.seat - 1);
    seated = game::InSeat(car, one.home.seat - 1) == player;
  }
  one.since = CarSince::kFilms;
  Keep(one);
  log::Line("games cars: %016llX goes back to where it was, %.1f m from here%s", static_cast<unsigned long long>(one.model),
            static_cast<double>(FarFrom(now, one.home.at)),
            seated ? ", with the person at their place in it" : with_it ? "; the person was told into it and does not sit there yet" : "");
  return true;
}

bool TurnBack(const Entity& car, float* over) {
  Known one;
  if (!Find(car, &one) || !one.came) return false;
  one.came = false;
  NotInTheAir(&one.from);
  PutAt(car, one.from);
  one.home = one.from;
  *over = one.from.over;
  Keep(one);
  log::Line("games cars: no ground came where %016llX was: it is back where the film had it", static_cast<unsigned long long>(one.model));
  return true;
}

void Release(const Entity& car) {
  Known one;
  if (!Find(car, &one)) return;
  one.out = one.came = false;
  const int32_t has_it = game::Exists(car) ? script_gate::OwnerOf(car) : 0;
  if (ClaimIsOurs(one.claimed_in, has_it)) {
    // Made in the name of another of the game's scripts, whose tick the plugin ran in then: only the one that has it lets go.
    if (has_it != script_gate::ThisThread()) Call(kSetEntityAsMissionEntity, Args().E(car).B(true).B(true));
    alignas(16) uint64_t reference[2] = {car.a, car.b};
    Call(kSetEntityAsNoLongerNeeded, Args().U(reinterpret_cast<uint64_t>(reference)));
    const int32_t left = script_gate::OwnerOf(car);
    if (left != 0) log::Line("games cars: %016llX is still claimed, by the script %d", static_cast<unsigned long long>(one.model), left);
    one.claimed_in = left;
  } else {
    one.claimed_in = 0;
  }
  Keep(one);
}

std::vector<LeftHome> Left() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<LeftHome> left;
  for (const Known& one : g_known) {
    if (!one.out) continue;
    LeftHome home;
    home.a = one.car.a;
    home.b = one.car.b;
    home.model = one.model;
    home.script = one.claimed_in;
    home.how = (one.home.engine ? LeftHome::kEngine : 0) | (one.since == CarSince::kPutOut ? LeftHome::kPutOut : 0) |
               (one.since == CarSince::kPersons ? LeftHome::kPersons : 0);
    home.seat = one.home.seat;
    std::copy_n(one.home.at, 3, home.at);
    std::copy_n(one.home.turn, 3, home.turn);
    std::copy_n(one.home.velocity, 3, home.velocity);
    std::copy_n(one.since_at, 3, home.since);
    home.over = one.home.over;
    left.push_back(home);
  }
  return left;
}

void TakeOver(const std::vector<LeftHome>& left) {
  for (const LeftHome& home : left) {
    Known one;
    one.car.a = home.a;
    one.car.b = home.b;
    if (!game::Exists(one.car) || game::ModelOf(one.car) != home.model) continue;
    one.model = home.model;
    one.claimed_in = home.script;
    one.out = true;
    one.since = home.how & LeftHome::kPersons ? CarSince::kPersons : home.how & LeftHome::kPutOut ? CarSince::kPutOut : CarSince::kFilms;
    one.home.engine = (home.how & LeftHome::kEngine) != 0;
    one.home.seat = home.seat;
    std::copy_n(home.at, 3, one.home.at);
    std::copy_n(home.turn, 3, one.home.turn);
    std::copy_n(home.velocity, 3, one.home.velocity);
    std::copy_n(home.since, 3, one.since_at);
    one.home.over = home.over;
    Keep(one);
    BringHome(one.car, false);
  }
}

}  // namespace gta6d::games_cars
