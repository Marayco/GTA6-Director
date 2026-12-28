#include "plugin/throws.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/throw_watch.h"
#include "plugin/game.h"

namespace gta6d::throws {
namespace {

using natives::Args;
using natives::Call;

// Named as in ViceHook's natives.h; what they take is read from their handlers (1.0.2.1).
// (whose, weapon, metres from them, place out*, entity out*, only one that lies still, only their own) -> whether there is one.
// Both are written as 16 bytes at once. The handler: game+0x3E86F10.
constexpr uint64_t kGetProjectileWithinDistance = 0x9EFA59526A876795ull;
// (its number, -1 for any, place, metres) -> whether one of the 32 that go on is there: game+0x25499C0.
constexpr uint64_t kIsExplosionInSphere = 0x27D3446F29D227B9ull;
// (owner, place, its number, how large, heard, unseen, how much the camera shakes)
constexpr uint64_t kAddOwnedExplosion = 0x9B2B2FE927B56E85ull;

constexpr int kAnyBlast = -1, kLastBlast = 67;   // the numbers IS_EXPLOSION_IN_SPHERE takes
// How far from them it can be: at an arm's length as it is let go, and on at the speed of a hard throw.
constexpr float kAtTheHand = 5.0f, kFliesAt = 40.0f, kFarthest = 150.0f;   // metres, metres a second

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
  game::FromGame(place, at);
  return true;
}

}  // namespace

bool CanSee() {
  static const bool can = natives::HandlerOf(kGetProjectileWithinDistance) != 0 && natives::HandlerOf(kIsExplosionInSphere) != 0;
  return can;
}

bool Look(const natives::Entity& thrower, uint32_t weapon, double since, const std::vector<natives::Entity>& others, natives::Entity* it, float at[3]) {
  if (!CanSee() || !game::Exists(thrower)) return false;
  const float within = it->valid() ? kFarthest : std::min(kFarthest, kAtTheHand + kFliesAt * static_cast<float>(std::max(0.0, since)));
  // The one with their name on it first: one may lose it when they are gone or dead.
  for (const bool own : {true, false}) {
    natives::Entity found;
    float place[3];
    if (!Seen(thrower, weapon, within, own, &found, place)) continue;
    if (it->valid() ? !(found == *it) : std::find(others.begin(), others.end(), found) != others.end()) continue;
    *it = found;
    std::memcpy(at, place, sizeof place);
    return true;
  }
  // The native tells of one: where there are two, the other is asked for by itself, while it moves on.
  if (!it->valid() || !game::Exists(*it) || !game::Origin(*it, at)) return false;
  float speed[3] = {};
  return game::Velocity(*it, speed) && std::hypot(speed[0], speed[1], speed[2]) > 0.5f;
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
  if (kind < 0 || kind > kLastBlast || !game::Exists(owner)) return false;
  return Call(kAddOwnedExplosion, Args().E(owner).V(game::ToGame(place)).I(kind).F(1.0f).B(true).B(false).F(1.0f)).ok;
}

}  // namespace gta6d::throws
