#include "plugin/throws.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

#include "core/throw_watch.h"
#include "plugin/game.h"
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

constexpr int kAnyBlast = -1, kLastBlast = 67;   // the numbers IS_EXPLOSION_IN_SPHERE takes
// How far from them it can be: at an arm's length as it is let go, and on at the speed of a hard throw.
constexpr float kAtTheHand = 5.0f, kFliesAt = 40.0f, kFarthest = 150.0f;   // metres, metres a second

// Projectile object models observed via GET_PROJECTILE_WITHIN_DISTANCE so multi-throw fallback and scrub cleanup can
// identify live grenades/molotovs in the object pool.
std::set<uint64_t> g_projectile_models;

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
          if (!one.entity.valid() || one.on.valid()) continue;
          if (std::find(others.begin(), others.end(), one.entity) != others.end()) continue;
          if (scene_props::ItemOf(one.entity) != 0 || props::Owns(one.entity)) continue;
          if (!game::Exists(one.entity)) continue;
          const uint64_t model = game::ModelOf(one.entity);
          if (g_projectile_models.count(model) == 0) continue;
          if (game::Origin(one.entity, at)) {
            *it = one.entity;
            return true;
          }
        }
      }
    }
  }
  return false;
}

int BlastAt(const float place[3], float within) {
  const auto there = [&](int kind) { return Call(kIsExplosionInSphere, Args().I(kind).V(game::ToGame(place)).F(within)).Bool(); };
  if (!CanSee() || !there(kAnyBlast)) return kNoBlast;
  for (int kind = 0; kind <= kLastBlast; ++kind) {
    if (there(kind)) return kind;
  }
  return kNoBlast;
}

bool Blast(const natives::Entity& owner, const float place[3], int kind) {
  if (kind < 0 || kind > kLastBlast) return false;
  if (owner.valid() && game::Exists(owner)) {
    return Call(kAddOwnedExplosion, Args().E(owner).V(game::ToGame(place)).I(kind).F(1.0f).B(true).B(false).F(1.0f)).ok;
  }
  return Call(kAddExplosion, Args().V(game::ToGame(place)).I(kind).F(1.0f).B(true).B(false).F(1.0f)).ok;
}

void CleanUp(const std::vector<natives::Entity>& tracked, const float* center, float radius) {
  for (natives::Entity entity : tracked) {
    if (entity.valid() && game::Exists(entity)) game::DeleteObject(&entity);
  }
  if (!center || g_projectile_models.empty()) return;
  std::vector<pools::Near> near;
  if (!pools::Around(pools::Kind::Objects, center, radius, &near, nullptr, 128)) return;
  for (const pools::Near& one : near) {
    if (!one.entity.valid() || one.on.valid()) continue;
    if (scene_props::ItemOf(one.entity) != 0 || props::Owns(one.entity)) continue;
    if (!game::Exists(one.entity)) continue;
    if (g_projectile_models.count(game::ModelOf(one.entity)) == 0) continue;
    natives::Entity dead = one.entity;
    game::DeleteObject(&dead);
  }
}

}  // namespace gta6d::throws
