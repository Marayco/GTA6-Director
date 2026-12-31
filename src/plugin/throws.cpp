#include "plugin/throws.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <set>
#include <utility>

#include <kinhook/core/memory.hpp>

#include "core/flying_things.h"
#include "core/world_blasts.h"
#include "plugin/blasts.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/pools.h"
#include "plugin/props.h"
#include "plugin/scene_props.h"

namespace gta6d::throws {
namespace {

using natives::Args;
using natives::Call;

// Verified on build 1.0.2.1.
// (whose, weapon, metres from them, place out*, entity out*, only one that lies still, only their own) -> whether there is one.
constexpr uint64_t kGetProjectileWithinDistance = 0x9EFA59526A876795ull;
// (its number, -1 for any, place, metres) -> whether one of the active explosions is there.
constexpr uint64_t kIsExplosionInSphere = 0x27D3446F29D227B9ull;
// (owner, place, its number, how large, heard, unseen, how much the camera shakes)
constexpr uint64_t kAddOwnedExplosion = 0x9B2B2FE927B56E85ull;
// (place, its number, how large, heard, unseen, how much the camera shakes): fallback when owner is gone.
constexpr uint64_t kAddExplosion = 0x6256DACF8290A709ull;

// (place, metres): REMOVE_PARTICLE_FX_IN_RANGE, by its place in the lists of the game's natives; not called yet by anybody here.
constexpr uint64_t kRemoveParticlesInRange = 0x359DC497784A6FA1ull;
std::atomic<bool> g_ends_clouds{false};

constexpr int kAnyBlast = -1;   // of the numbers IS_EXPLOSION_IN_SPHERE takes
// How far from them it can be: at an arm's length as it is let go, and on at the speed of a hard throw.
constexpr float kAtTheHand = 5.0f, kFliesAt = 40.0f, kFarthest = 150.0f;   // metres, metres a second

// Projectile object models observed via GET_PROJECTILE_WITHIN_DISTANCE so multi-throw fallback and scrub cleanup can
// identify live grenades/molotovs in the object pool.
std::set<uint64_t> g_projectile_models;

struct SetBlast {
  float at[3] = {};
  int kind = 0;
  float size = 1, shake = 1;
  int ticks = 0;
  bool again = false;
};
std::vector<SetBlast> g_set;
constexpr int kComesWithin = 3;        // ticks
constexpr float kIsThatOne = 2.0f;     // metres
constexpr size_t kMostSet = 32;        // as many as the game has at a time

bool BlastOf(int kind, const float place[3], float within) {
  return Call(kIsExplosionInSphere, Args().I(kind).V(game::ToGame(place)).F(within)).Bool();
}
bool ByNobody(const float place[3], int kind, float size, float shake) {
  return Call(kAddExplosion, Args().V(game::ToGame(place)).I(kind).F(size).B(true).B(false).F(shake)).ok;
}

bool Seen(const natives::Entity& thrower, uint32_t weapon, float within, bool own, natives::Entity* it, float at[3]) {
  alignas(16) natives::Vec3 place;
  alignas(16) uint64_t entity[2] = {};
  const natives::Result found = Call(kGetProjectileWithinDistance, Args()
                                                                       .E(thrower)
                                                                       .U(weapon)
                                                                       .F(within)
                                                                       .U(reinterpret_cast<uint64_t>(&place))
                                                                       .U(reinterpret_cast<uint64_t>(entity))
                                                                       .B(false)
                                                                       .B(own));
  *it = natives::Entity{entity[0], entity[1]};
  if (!found.ok || !found.Bool() || !it->valid()) return false;
  if (!std::isfinite(place.x) || !std::isfinite(place.y) || !std::isfinite(place.z)) return false;
  if (const uint64_t model = game::ModelOf(*it); model != 0) g_projectile_models.insert(model);
  game::FromGame(place, at);
  return true;
}

}  // namespace

bool CanSee() {
  static const bool can = natives::HandlerOf(kGetProjectileWithinDistance) != 0 && natives::HandlerOf(kIsExplosionInSphere) != 0;
  return can;
}

bool Look(const natives::Entity& thrower, uint32_t weapon, double since, const std::vector<natives::Entity>& others, natives::Entity* it, float at[3]) {
  if (!CanSee()) return false;
  // Once we already have the projectile entity handle, keep tracking it directly even if the thrower died or another
  // projectile is closer, and even after it lands and stops rolling while waiting on its fuse.
  if (it->valid() && game::Exists(*it) && game::Origin(*it, at)) {
    return true;
  }
  if (!game::Exists(thrower)) return false;
  const float within = it->valid() ? kFarthest : std::min(kFarthest, kAtTheHand + kFliesAt * static_cast<float>(std::max(0.0, since)));
  // The one with their name on it first: one may lose it when they are gone or dead.
  bool blocked_by_other = false;
  for (const bool own : {true, false}) {
    natives::Entity found;
    float place[3];
    if (!Seen(thrower, weapon, within, own, &found, place)) continue;
    if (it->valid() ? !(found == *it) : std::find(others.begin(), others.end(), found) != others.end()) {
      blocked_by_other = true;
      continue;
    }
    *it = found;
    std::memcpy(at, place, sizeof place);
    return true;
  }
  // When multiple grenades are in flight, GET_PROJECTILE_WITHIN_DISTANCE only reports the single nearest one.
  // If that was already claimed by an earlier throw, scan the object pool near the thrower for another unattached
  // projectile of a known projectile model.
  if (!it->valid() && blocked_by_other && !g_projectile_models.empty()) {
    float origin[3] = {};
    if (game::Where(thrower, origin, nullptr)) {
      std::vector<pools::Near> near;
      if (pools::Around(pools::Kind::Objects, origin, std::min(within, 60.0f), &near, nullptr, 128)) {
        for (const pools::Near& one : near) {
          if (one.fastened || g_projectile_models.count(one.model) == 0) continue;
          const natives::Entity thing = pools::ReferenceTo(one.number);
          if (!game::Exists(thing) || std::find(others.begin(), others.end(), thing) != others.end()) continue;
          if (scene_props::ItemOf(thing) != 0 || props::Owns(thing)) continue;
          if (game::Origin(thing, at)) {
            *it = thing;
            return true;
          }
        }
      }
    }
  }
  return false;
}

bool LookForRound(const natives::Entity& shooter, uint32_t weapon, double since, const std::vector<uint32_t>& taken, Round* out) {
  constexpr uint32_t kBuild = 1794606036;   // Xbox Series 1.0.2.1
  constexpr float kRoundsFlyAt = 150.0f;    // metres a second, at most
  const game_image::Image& image = game_image::Get();
  float from[3];
  if (image.timestamp != kBuild || !game::Exists(shooter) || !game::Where(shooter, from, nullptr)) return false;
  static const ReadGame read = [](uint64_t at, void* to, size_t size) { return at >= 0x10000 && kinhook::memory::ReadSafe(at, to, size); };
  std::vector<FlyingThing> flying;
  if (!ThingsLetGo(image.base, read, &flying)) {
    static bool told = false;
    if (!std::exchange(told, true)) log::Line("throws: the game's store of what flies cannot be read: no round of a launcher is followed");
    return false;
  }
  std::vector<uint32_t> numbers;
  for (const FlyingThing& one : flying) {
    if (std::find(taken.begin(), taken.end(), one.number) == taken.end()) numbers.push_back(one.number);
  }
  std::vector<pools::ThingSample> things;
  if (numbers.empty() || !pools::ObjectsByNumber(numbers, &things)) return false;
  const uint32_t ammo = game::AmmoOf(shooter, weapon);
  const uint64_t model = ModelInTheAir(weapon);
  float nearest = kAtTheHand + kRoundsFlyAt * static_cast<float>(std::max(0.0, since));
  const pools::ThingSample* its = nullptr;
  for (const pools::ThingSample& thing : things) {
    const auto is = std::find_if(flying.begin(), flying.end(), [&](const FlyingThing& one) { return one.number == thing.number; });
    if (is == flying.end() || (ammo != 0 && is->ammo != 0 ? is->ammo != ammo : thing.model != model)) continue;
    natives::Vec3 place;
    place.x = thing.at[0];
    place.y = thing.at[1];
    place.z = thing.at[2];
    float at[3];
    game::FromGame(place, at);
    const float away = std::hypot(at[0] - from[0], at[1] - from[1], at[2] - from[2]);
    if (!(away <= nearest)) continue;
    nearest = away;
    its = &thing;
    out->ammo = is->ammo;
    std::copy_n(at, 3, out->at);
  }
  if (!its) return false;
  out->number = its->number;
  out->model = its->model;
  out->it = pools::ReferenceTo(its->number);
  return game::Exists(out->it);
}

bool AnyBlastAt(const float place[3], float within) { return CanSee() && BlastOf(kAnyBlast, place, within); }

bool Blast(const natives::Entity& owner, const float place[3], int kind, float size, float shake) {
  if (kind < 0 || kind > kLastBlastKind) return false;
  const bool owned = owner.valid() && game::Exists(owner);
  const bool told = owned ? Call(kAddOwnedExplosion, Args().E(owner).V(game::ToGame(place)).I(kind).F(size).B(true).B(false).F(shake)).ok
                          : ByNobody(place, kind, size, shake);
  if (told && CanSee() && g_set.size() < kMostSet) {
    SetBlast& one = g_set.emplace_back();
    std::copy_n(place, 3, one.at);
    one.kind = kind;
    one.size = size;
    one.shake = shake;
    one.again = !owned;
  }
  return told;
}

void KeepBlasts() {
  // While the world stands, as between the pictures of a video, none comes.
  static double had = -1;
  const double world = game_clock::Total().world;
  if (std::exchange(had, world) == world) return;
  for (size_t i = 0; i < g_set.size();) {
    SetBlast& one = g_set[i];
    const bool there = BlastOf(one.kind, one.at, kIsThatOne);
    if (!there && ++one.ticks < kComesWithin) {
      ++i;
      continue;
    }
    if (!there && !std::exchange(one.again, true)) {
      log::Line("throws: the explosion %d set at (%.2f, %.2f, %.2f) did not come: it is set once more, by nobody", one.kind, one.at[0], one.at[1], one.at[2]);
      one.ticks = 0;
      ByNobody(one.at, one.kind, one.size, one.shake);
      ++i;
      continue;
    }
    log::Line("throws: the explosion %d set at (%.2f, %.2f, %.2f) %s; %s", one.kind, one.at[0], one.at[1], one.at[2], there ? "is there" : "did not come",
              blasts::Room().c_str());
    g_set.erase(g_set.begin() + static_cast<std::ptrdiff_t>(i));
  }
}

void ForgetBlasts() { g_set.clear(); }

void EndCloud(const float place[3], float within) { Call(kRemoveParticlesInRange, Args().V(game::ToGame(place)).F(within)); }
void EndClouds(bool on) { g_ends_clouds.store(on, std::memory_order_relaxed); }
bool EndsClouds() { return g_ends_clouds.load(std::memory_order_relaxed); }

void CleanUp(const float* center, float radius) {
  if (!center || g_projectile_models.empty()) return;
  std::vector<pools::Near> near;
  if (!pools::Around(pools::Kind::Objects, center, radius, &near, nullptr, 128)) return;
  for (const pools::Near& one : near) {
    if (one.fastened || g_projectile_models.count(one.model) == 0) continue;
    natives::Entity dead = pools::ReferenceTo(one.number);
    if (scene_props::ItemOf(dead) != 0 || props::Owns(dead) || !game::Exists(dead)) continue;
    game::DeleteObject(&dead);
  }
}

}  // namespace gta6d::throws
