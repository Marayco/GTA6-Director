#include "plugin/door_breaks.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <set>

#include "plugin/film_puffs.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/pools.h"
#include "plugin/scene_props.h"

namespace gta6d::door_breaks {
namespace {

constexpr uint64_t kSetDisableBreaking = 0x9DF182A4A313E57Bull;    // (object, on)
constexpr uint64_t kSetDisableFragDamage = 0xDE3E9304FE45C512ull;  // (object, on)
constexpr uint64_t kBreakGlass = 0x091CF70CD19B72E9ull;            // (object, place, radius, way, force, kind, on)
constexpr uint64_t kDamagePiece = 0x406466F555530CC3ull;           // (object, piece)
constexpr uint64_t kBreakScale = 0xE809A77600466002ull;            // (object, scale)
constexpr uint64_t kDynamic = 0x09931CBB0403BB8Cull;               // (object, on)
constexpr uint64_t kActivate = 0x0F1DF8CF8EFCEE52ull;              // (object)
constexpr uint64_t kPush = 0xCCC0F63B0EA170A2ull;                  // (object, kind, force, off its middle, piece, five more)
constexpr uint64_t kFix = 0xB83742EA063E97ECull;                   // (object)
constexpr int kMostPieces = 12;

std::atomic<uint32_t> g_does{kMayBreak | kGlass | kPieces | kThrown | kEasily | kLoose};
std::map<uint64_t, uint32_t> g_broken;   // the door, and the number of its object then
std::map<uint64_t, uint32_t> g_precracked;
int g_said = 0;
std::map<uint64_t, Leaf> g_leaves;       // by the door
std::set<int> g_shattered;
std::set<int> g_burst;

}  // namespace

void Do(uint32_t how) { g_does = how; }
uint32_t Does() { return g_does; }

bool Break(const world_doors::Door& door, const DoorWanted& wanted) {
  if (!door.now.there) return false;
  const natives::Entity object = pools::ReferenceTo(door.number);
  if (!object.valid()) return false;
  const uint32_t how = g_does;
  using natives::Args;
  if (how & kMayBreak) {
    natives::Call(kSetDisableBreaking, Args().E(object).B(false));
    natives::Call(kSetDisableFragDamage, Args().E(object).B(false));
  }
  if (how & kEasily) natives::Call(kBreakScale, Args().E(object).F(0.01f));
  if (how & kLoose) {
    natives::Call(kDynamic, Args().E(object).B(true));
    natives::Call(kActivate, Args().E(object));
  }
  // The way it is driven through; straight up where that is not known.
  const float fast = std::hypot(wanted.push[0], wanted.push[1], wanted.push[2]);
  const float way[3] = {fast > 0 ? wanted.push[0] / fast : 0, fast > 0 ? wanted.push[1] / fast : 1, fast > 0 ? wanted.push[2] / fast : 0};
  if (how & kGlass) {
    const float pane[3] = {door.look.at[0], door.look.at[1] + 1.2f, door.look.at[2]};
    natives::Call(kBreakGlass, Args().E(object).V(game::ToGame(pane)).F(3.0f).V(game::ToGame(way)).F(std::max(200.0f, fast * 40)).I(0).B(true));
  }
  if (how & kPieces) {
    for (int i = 0; i < kMostPieces; ++i) natives::Call(kDamagePiece, Args().E(object).I(i));
  }
  if (how & kThrown) {
    const float force[3] = {way[0] * std::max(4.0f, fast), way[1] * fast + 1.5f, way[2] * std::max(4.0f, fast)}, off[3] = {0, 0.4f, 0};
    natives::Call(kPush, Args().E(object).I(1).V(game::ToGame(force)).V(game::ToGame(off)).I(0).B(false).B(true).B(true).B(false).B(true));
  }
  // A leaf of its own flies in its place.
  if (LeafOf(door.look.id)) {
    game::Show(object, false);
    game::Collides(object, false);
  }
  g_broken[door.look.id] = door.number;
  if (g_said++ < 40) {
    log::Line("doors: %s breaks in the film at %.2f, driven through at %.1f m/s", DoorIdText(door.look.id).c_str(), door.now.open, fast);
  }
  return true;
}

bool PreCrack(const world_doors::Door& door, const DoorWanted& wanted) {
  if (!door.now.there || g_broken.count(door.look.id) != 0 || !g_precracked.emplace(door.look.id, door.number).second) return false;
  const natives::Entity object = pools::ReferenceTo(door.number);
  if (!object.valid()) {
    g_precracked.erase(door.look.id);
    return false;
  }
  const float fast = std::hypot(wanted.push[0], wanted.push[1], wanted.push[2]);
  const float way[3] = {fast > 0 ? wanted.push[0] / fast : 0, fast > 0 ? wanted.push[1] / fast : 1,
                        fast > 0 ? wanted.push[2] / fast : 0};
  using natives::Args;
  natives::Call(kSetDisableBreaking, Args().E(object).B(false));
  natives::Call(kSetDisableFragDamage, Args().E(object).B(false));
  natives::Call(kBreakScale, Args().E(object).F(0.01f));
  const float pane[3] = {door.look.at[0], door.look.at[1] + 1.15f, door.look.at[2]};
  natives::Call(kBreakGlass, Args().E(object).V(game::ToGame(pane)).F(2.2f).V(game::ToGame(way)).F(std::max(300.0f, fast * 45.0f)).I(0).B(true));
  const float off[3] = {0.0f, 0.0f, 1.1f};
  film_puffs::OnceAt("glass_breakable_tempered", object, off, 2.2f);
  film_puffs::OnceAt("col_bang_concrete_dust", object, off, 2.0f);
  return true;
}

bool Mend(uint64_t id) {
  uint32_t number = 0;
  bool was_broken = false;
  if (const auto broken = g_broken.find(id); broken != g_broken.end()) {
    number = broken->second;
    was_broken = true;
    g_broken.erase(broken);
  }
  if (const auto precracked = g_precracked.find(id); precracked != g_precracked.end()) {
    if (!was_broken) number = precracked->second;
    g_precracked.erase(precracked);
  }
  if (number == 0) return false;
  const natives::Entity object = pools::ReferenceTo(number);
  if (!object.valid()) return false;   // the game makes it whole as it brings it again
  natives::Call(kFix, natives::Args().E(object));
  if (was_broken && LeafOf(id)) {
    game::Show(object, true);
    game::Collides(object, true);
  }
  return true;
}

void Know(const world_doors::Door& door) {
  constexpr float kShut = 0.02f;
  if (!door.now.there || door.now.off || !(std::fabs(door.now.open) < kShut) || g_leaves.count(door.look.id)) return;
  const natives::Entity object = pools::ReferenceTo(door.number);
  float turn[3] = {};
  if (!object.valid() || !game::Turn(object, turn)) return;
  Leaf leaf;
  leaf.model = game::ModelOf(object);
  std::copy_n(door.look.at, 3, leaf.at);
  leaf.heading = turn[2] * 57.2957795f;
  if (leaf.model != 0) g_leaves[door.look.id] = leaf;
}
const Leaf* LeafOf(uint64_t id) {
  const auto found = g_leaves.find(id);
  return found == g_leaves.end() ? nullptr : &found->second;
}

bool Shatter(int item, const natives::Entity& leaf, const float at[3], float heading, const float tilt[2],
             const PropBox* box, const float push[3], bool bursts) {
  if (!leaf.valid()) return false;
  bool did = false;
  if (g_shattered.insert(item).second) {
    const float fast = std::hypot(push[0], push[1], push[2]);
    const float way[3] = {fast > 0 ? push[0] / fast : 0, fast > 0 ? push[1] / fast : 1, fast > 0 ? push[2] / fast : 0};
    using natives::Args;
    natives::Call(kSetDisableBreaking, Args().E(leaf).B(false));
    natives::Call(kSetDisableFragDamage, Args().E(leaf).B(false));
    natives::Call(kBreakScale, Args().E(leaf).F(0.01f));
    const float force = std::max(1500.0f, fast * 120.0f);
    if (box && UsableBox(*box)) {
      float corners[8][3] = {};
      PropCorners(*box, at, heading, tilt, corners);
      float low_mid[3] = {}, high_mid[3] = {};
      for (int i = 0; i < 4; ++i) {
        for (int c = 0; c < 3; ++c) {
          low_mid[c] += corners[i][c] * 0.25f;
          high_mid[c] += corners[i + 4][c] * 0.25f;
        }
      }
      for (const float u : {0.25f, 0.50f, 0.75f}) {
        const float pane[3] = {low_mid[0] + (high_mid[0] - low_mid[0]) * u,
                               low_mid[1] + (high_mid[1] - low_mid[1]) * u,
                               low_mid[2] + (high_mid[2] - low_mid[2]) * u};
        natives::Call(kBreakGlass, Args().E(leaf).V(game::ToGame(pane)).F(3.0f).V(game::ToGame(way)).F(force).I(0).B(true));
      }
    } else {
      for (const float up : {0.5f, 1.2f, 1.9f}) {
        const float pane[3] = {at[0], at[1] + up, at[2]};
        natives::Call(kBreakGlass, Args().E(leaf).V(game::ToGame(pane)).F(3.0f).V(game::ToGame(way)).F(force).I(0).B(true));
      }
    }
    did = true;
  }
  if (bursts && g_burst.insert(item).second) {
    float off[3] = {0.0f, 0.0f, 1.1f};   // local game axes: across, along, up
    if (box && UsableBox(*box)) {
      off[0] = 0.5f * (box->low[0] + box->high[0]);
      off[1] = 0.5f * (box->low[1] + box->high[1]);
      off[2] = 0.5f * (box->low[2] + box->high[2]);
    }
    // Instant building-smash dust, debris, and glittering tempered glass bursts right at impact
    // across both door center and upper transom so the doorway-to-rubble transition is seamless.
    film_puffs::OnceAt("col_bang_concrete_dust", leaf, off, 3.0f);
    film_puffs::OnceAt("col_bang_concrete_debris", leaf, off, 2.2f);
    film_puffs::OnceAt("glass_breakable_tempered", leaf, off, 3.2f);
    film_puffs::OnceAt("mtl_exp_glass", leaf, off, 2.6f);
    const float high_off[3] = {off[0], off[1], off[2] + 0.95f};
    film_puffs::OnceAt("col_bang_concrete_dust", leaf, high_off, 3.2f);
    film_puffs::OnceAt("glass_breakable_tempered", leaf, high_off, 3.4f);
    const float header_off[3] = {off[0], off[1], off[2] + 1.55f};
    film_puffs::OnceAt("col_bang_concrete_dust", leaf, header_off, 3.0f);
    film_puffs::OnceAt("mtl_exp_glass", leaf, header_off, 2.5f);
    did = true;
  }
  return did;
}

void Whole(int item) {
  g_burst.erase(item);
  if (g_shattered.erase(item) == 0) return;
  scene_props::MakeAnew(scene_props::ObjectOf(item));
}

bool Broken(uint64_t id) { return g_broken.count(id) != 0; }

bool PreCracked(uint64_t id) { return g_precracked.count(id) != 0; }

std::vector<uint64_t> All() {
  std::vector<uint64_t> ids;
  for (const auto& [id, number] : g_broken) {
    (void)number;
    ids.push_back(id);
  }
  for (const auto& [id, number] : g_precracked) {
    (void)number;
    if (g_broken.count(id) == 0) ids.push_back(id);
  }
  return ids;
}

}  // namespace gta6d::door_breaks
