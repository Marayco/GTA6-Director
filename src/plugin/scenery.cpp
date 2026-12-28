#include "plugin/scenery.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <utility>

#include "core/scenery_watch.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/pools.h"
#include "plugin/props.h"
#include "plugin/scene_props.h"

namespace gta6d::scenery {
namespace {

using natives::Args;
using natives::Call;

// Verified on build 1.0.2.1.
constexpr uint64_t kFixObjectFragment = 0xB83742EA063E97ECull;              // (object)
constexpr uint64_t kHasObjectBeenBroken = 0xB633BC1D754048F3ull;            // (object, check_invisible) -> bool
constexpr uint64_t kGetObjectFragmentDamageHealth = 0x6472FA69490402F8ull;  // (object, bool, bool) -> float
constexpr uint64_t kRemoveDecalsFromObject = 0x1FFECEBF04768D45ull;         // (object)
constexpr uint64_t kRemoveDecalsInRange = 0xFD6FD4BF7921A605ull;            // (place, radius)
constexpr uint64_t kStopFireInRange = 0x42BDE8F724C70DB8ull;                // (place, radius)
constexpr uint64_t kSetObjectBurnLevel = 0x2324453AD86839CCull;             // (object, level, bool)

constexpr float kWatchRadius = 100.0f;
constexpr size_t kMostIntactWatched = 384;
constexpr float kCenterMergeDistance = 40.0f;

struct IntactPose {
  uint64_t model = 0;
  float at[3] = {};
  float turn[3] = {};
  bool has_turn = false;
};

using Key = std::pair<uint64_t, uint64_t>;
std::map<Key, IntactPose> g_intact;

bool OursOrAttached(const pools::Near& one) {
  if (one.on.valid()) return true;
  if (scene_props::ItemOf(one.entity) != 0) return true;
  if (props::Owns(one.entity)) return true;
  return false;
}

bool ObjectBroken(const natives::Entity& entity) {
  const natives::Result r = Call(kHasObjectBeenBroken, Args().E(entity).B(false));
  return r.ok && r.Bool();
}

float FragmentHealth(const natives::Entity& entity) {
  const natives::Result r = Call(kGetObjectFragmentDamageHealth, Args().E(entity).B(false).B(false));
  return r.ok ? r.Float() : -1.0f;
}

}  // namespace

void Watch(const float center[3]) {
  if (!center) return;
  if (g_intact.size() >= kMostIntactWatched) return;
  std::vector<pools::Near> near;
  if (!pools::Around(pools::Kind::Objects, center, kWatchRadius, &near, nullptr, 256)) return;
  for (const pools::Near& one : near) {
    if (g_intact.size() >= kMostIntactWatched) break;
    if (!one.entity.valid() || OursOrAttached(one)) continue;
    const Key key{one.entity.a, one.entity.b};
    if (g_intact.find(key) != g_intact.end()) continue;
    if (!game::Exists(one.entity)) continue;
    if (ObjectBroken(one.entity)) continue;
    const float health = FragmentHealth(one.entity);
    if (health >= 0.0f && health < kSceneryIntactHealth) continue;
    IntactPose pose;
    pose.model = game::ModelOf(one.entity);
    if (pose.model == 0 || !game::Origin(one.entity, pose.at)) continue;
    pose.has_turn = game::Turn(one.entity, pose.turn);
    g_intact.emplace(key, pose);
  }
}

RestoreStats Restore(const std::vector<std::array<float, 3>>& centers, float radius) {
  RestoreStats stats;
  if (centers.empty()) return stats;
  std::vector<std::array<float, 3>> unique;
  for (const auto& c : centers) {
    bool close = false;
    for (const auto& u : unique) {
      if (std::hypot(c[0] - u[0], c[1] - u[1], c[2] - u[2]) < kCenterMergeDistance) {
        close = true;
        break;
      }
    }
    if (!close) unique.push_back(c);
  }
  const float zero[3] = {0.0f, 0.0f, 0.0f};
  for (const auto& c : unique) {
    const natives::Vec3 game_pos = game::ToGame(c.data());
    Call(kStopFireInRange, Args().V(game_pos).F(radius));
    Call(kRemoveDecalsInRange, Args().V(game_pos).F(radius));
    ++stats.areas_cleared;
    std::vector<pools::Near> near;
    if (!pools::Around(pools::Kind::Objects, c.data(), radius, &near, nullptr, 512)) continue;
    for (const pools::Near& one : near) {
      if (!one.entity.valid() || OursOrAttached(one) || !game::Exists(one.entity)) continue;
      const Key key{one.entity.a, one.entity.b};
      const auto snap_it = g_intact.find(key);
      const bool has_snap = snap_it != g_intact.end() && snap_it->second.model == game::ModelOf(one.entity);
      float cur_at[3] = {}, cur_turn[3] = {};
      const bool have_at = has_snap && game::Origin(one.entity, cur_at);
      const bool have_turn = has_snap && snap_it->second.has_turn && game::Turn(one.entity, cur_turn);
      const bool broken = ObjectBroken(one.entity);
      const float health = FragmentHealth(one.entity);
      const float dummy[3] = {};
      if (!SceneryObjectDisturbed(broken, health, have_at && have_turn, have_at ? snap_it->second.at : dummy, have_at ? cur_at : dummy,
                                  have_turn ? snap_it->second.turn : dummy, have_turn ? cur_turn : dummy)) {
        continue;
      }
      if (broken || (health >= 0.0f && health < kSceneryIntactHealth)) {
        Call(kFixObjectFragment, Args().E(one.entity));
        ++stats.broken_fixed;
      }
      Call(kSetObjectBurnLevel, Args().E(one.entity).F(0.0f).B(false));
      Call(kRemoveDecalsFromObject, Args().E(one.entity));
      if (have_at) {
        game::SetVelocity(one.entity, zero);
        game::SetSpin(one.entity, zero);
        const float heading = have_turn ? snap_it->second.turn[2] : 0.0f;
        game::PutOrigin(one.entity, snap_it->second.at, heading);
        if (have_turn) game::SetTurn(one.entity, snap_it->second.turn);
        ++stats.moved_reset;
      }
    }
  }
  // Drop stale snapshots for entities that no longer exist.
  for (auto it = g_intact.begin(); it != g_intact.end();) {
    natives::Entity e{it->first.first, it->first.second};
    if (!game::Exists(e)) it = g_intact.erase(it);
    else ++it;
  }
  if (stats.broken_fixed > 0 || stats.moved_reset > 0) {
    log::Line("scenery: restored %d broken object(s), %d moved object(s), cleared fire/decals in %d area(s)", stats.broken_fixed, stats.moved_reset,
              stats.areas_cleared);
  }
  return stats;
}

void Clear() { g_intact.clear(); }

}  // namespace gta6d::scenery
