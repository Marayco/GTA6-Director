#include "plugin/film_puffs.h"

#include <algorithm>
#include <map>

#include "core/protocol.h"
#include "plugin/game.h"

namespace gta6d::film_puffs {
namespace {

constexpr uint32_t kCore = 0xC27BFEA1u;
constexpr uint64_t kLoaded = 0x6EC70A299A448D0Dull, kRequest = 0x43F2B1700D4DCAC4ull, kUse = 0x3DCB22ED5EF24F80ull;
constexpr uint64_t kLoopAt = 0x98DF1D7AC33CD18Cull, kOnceAtThing = 0xECCBF9DEA3198DF7ull;
constexpr uint64_t kMove = 0x36B017C42C5B56A0ull, kStop = 0xF774ECC4DD68F0C5ull;

std::map<int, int> g_there;   // by the puff's key, the game's handle
std::vector<int> g_tried;

uint32_t HashOf(const std::string& name) {
  uint32_t hash = 0;
  for (const char c : name) {
    hash += static_cast<uint8_t>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    hash += hash << 10;
    hash ^= hash >> 6;
  }
  hash += hash << 3;
  hash ^= hash >> 11;
  return hash + (hash << 15);
}
bool Ready() {
  using natives::Args;
  if (natives::Call(kLoaded, Args().U(kCore)).Bool()) return true;
  natives::Call(kRequest, Args().U(kCore));
  return false;
}
int Loop(uint32_t effect, const natives::Vec3& at, float scale) {
  using natives::Args;
  natives::Call(kUse, Args().U(kCore));
  return std::max(0, natives::Call(kLoopAt, Args().U(effect).V(at).V({}).F(scale).I(0).I(0).I(0).I(0).I(0)).Int());
}
void Stop(int handle) {
  if (handle > 0) natives::Call(kStop, natives::Args().I(handle).B(false));
}

}  // namespace

void Keep(const std::vector<Puff>& wanted) {
  if (wanted.empty() && g_there.empty()) return;
  for (auto it = g_there.begin(); it != g_there.end();) {
    if (std::any_of(wanted.begin(), wanted.end(), [&](const Puff& one) { return one.key == it->first; })) {
      ++it;
      continue;
    }
    Stop(it->second);
    it = g_there.erase(it);
  }
  if (wanted.empty() || !Ready()) return;
  // Steam stays pale; the smoke effects have soot in them (plugin/vehicles.cpp EmitSmoke).
  static const uint32_t steam = HashOf("ent_amb_steam_manhole");
  for (const Puff& one : wanted) {
    const natives::Vec3 at = game::ToGame(one.at);
    int& handle = g_there[one.key];
    if (handle > 0) natives::Call(kMove, natives::Args().I(handle).V(at).V({}));
    else handle = Loop(steam, at, one.scale);
  }
}

void Clear() { Keep({}); }

bool Once(const char* effect, const natives::Entity& at, float scale) {
  if (!at.valid() || !Ready()) return false;
  using natives::Args;
  natives::Call(kUse, Args().U(kCore));
  natives::Call(kOnceAtThing, Args().U(HashOf(effect)).E(at).V({}).V({}).F(scale).I(0).I(0).I(0).I(0).I(0));
  return true;
}

std::string Try(const std::string& name, const float at[3], float scale, bool once) {
  if (name.empty()) {
    for (const int handle : g_tried) Stop(handle);
    g_tried.clear();
    return protocol::Reply().Bool("ok", true).Done();
  }
  if (!Ready()) return protocol::Error("the game loads its effects: ask again");
  using natives::Args;
  if (!once) {
    const int handle = Loop(HashOf(name), game::ToGame(at), scale);
    if (handle > 0) g_tried.push_back(handle);
    return protocol::Reply().Bool("ok", true).Bool("there", handle > 0).Done();
  }
  natives::Entity here = game::Player();
  const natives::Vec3 off = natives::Call(0xD3651963B68394E5ull, Args().E(here).V(game::ToGame(at))).Vector();
  natives::Call(kUse, Args().U(kCore));
  const natives::Result went = natives::Call(kOnceAtThing, Args().U(HashOf(name)).E(here).V(off).V({}).F(scale).I(0).I(0).I(0).I(0).I(0));
  return protocol::Reply().Bool("ok", true).Bool("there", went.ok && went.Bool()).Done();
}

}  // namespace gta6d::film_puffs
