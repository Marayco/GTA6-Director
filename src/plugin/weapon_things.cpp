#include "plugin/weapon_things.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <set>

#include "core/flying_things.h"
#include "core/protocol.h"
#include "core/weapon_thing.h"
#include "kinhook/core/memory.hpp"
#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/script_tick.h"
#include "plugin/spawn.h"

namespace gta6d::weapon_things {
namespace {

using natives::Args;
using natives::Call;

constexpr uint64_t kIsEntityAttached = 0x40A63F48119529C5ull;
constexpr uint64_t kDetachEntity = 0x4071352C9B321629ull;   // (entity, false, false)
constexpr uint64_t kSetEntityAsMissionEntity = 0xF7D1A79123E63D77ull;

struct Thing {
  uint32_t number = 0;
  const char* by = "";       // "weapon", "ammo" or "plain"
  uint64_t hash = 0;         // it was asked for by: a plain one's is its model
  uint64_t wanted = 0;       // the model it has to be, 0 for any
  bool drawn = false;        // as soon as it is there
  uint32_t ticket = 0;       // the ask while the game makes it
  natives::Entity entity;
  uint64_t model = 0;
  int frames = 0;
  uint32_t state = 0;        // the task's, as the game last had it
  std::string why;           // it is not there
};

struct ThrownItem {
  uint64_t key = 0;
  uint32_t weapon = 0;
  uint32_t ammo = 0;   // of a round: what it is made by
  uint32_t ticket = 0;
  AsksForOne asks;
  natives::Entity entity;
  uint64_t model = 0;
  bool said = false;   // that it is seen, or that it is given up
  bool want_visible = false;
  bool shown = false;
  float at[3] = {};
  float turn[3] = {};
};

// On: they are made, shown and taken away as the other things of the film are (plugin/props.cpp), and nobody has seen one in a film yet.
std::atomic<BackGunsPlay> g_back_guns{BackGunsPlay::All};

// Seen to be made by its ammunition, and to fly, in the running game (2026-12-31).
std::atomic<bool> g_rounds{true};

std::mutex g_mutex;   // Owns, the command and RemoveAllNow read from other threads
std::vector<Thing> g_things;
std::vector<ThrownItem> g_thrown_items;
std::vector<uint32_t> g_orphans;   // asks whose thing is not wanted any more: what they make goes at once
uint32_t g_numbers = 0;

// Whatever is done with one that was made: with the first fault no more are asked for.
template <typename Do>
void Watched(const Do& what) {
  const uint32_t faults = natives::Faults();
  what();
  if (natives::Faults() != faults) spawn::WeaponThingsOff("the game faulted over one it had made");
}

void LetGo(natives::Entity* entity) {
  if (entity->valid() && game::Exists(*entity)) {
    if (Call(kIsEntityAttached, Args().E(*entity)).Bool()) Call(kDetachEntity, Args().E(*entity).B(false).B(false));
    game::DeleteObject(entity);
  }
  *entity = natives::Entity{};
}

// What is said of the film's things in the air: each once, and no more than so many of a session.
void SayOnce(const std::string& what) {
  constexpr size_t kMostSaid = 200;
  static std::set<std::string> said;
  if (said.size() < kMostSaid && said.insert(what).second) log::Line("weapon things: %s", what.c_str());
}
std::string Hex(uint64_t number, int digits) {
  char text[24];
  std::snprintf(text, sizeof text, "0x%0*llX", digits, static_cast<unsigned long long>(number));
  return text;
}
std::string Named(const ThrownItem& item) {
  return "the " + std::string(item.ammo ? "round of " : "thrown ") + Hex(item.weapon, 8) + " of actor " + std::to_string(item.key >> 32) + ", frame " +
         std::to_string(static_cast<uint32_t>(item.key));
}

// The ask has ended.
void Take(Thing& thing, const spawn::Ticket& ticket) {
  thing.ticket = 0;
  if (ticket.stage != spawn::Stage::kDone || !ticket.entity.valid()) {
    thing.why = ticket.error.empty() ? "the game did not make it" : ticket.error;
    log::Line("weapon things: %u, by %s 0x%llX, not made: %s", thing.number, thing.by, static_cast<unsigned long long>(thing.hash), thing.why.c_str());
    return;
  }
  thing.entity = ticket.entity;
  AsItComes(thing.entity);
  thing.model = game::ModelOf(thing.entity);
  if (!RightThing(thing.model, thing.wanted)) {
    log::Line("weapon things: %u, by %s 0x%llX, is of the model 0x%016llX and not 0x%016llX: taken out, and not asked for again", thing.number, thing.by,
              static_cast<unsigned long long>(thing.hash), static_cast<unsigned long long>(thing.model), static_cast<unsigned long long>(thing.wanted));
    thing.why = "it is of another model than was wanted";
    spawn::NeverAgain(static_cast<uint32_t>(thing.hash));
    LetGo(&thing.entity);
    return;
  }
  log::Line("weapon things: %u, by %s 0x%llX, is there after %d frames, of the model 0x%016llX", thing.number, thing.by,
            static_cast<unsigned long long>(thing.hash), thing.frames, static_cast<unsigned long long>(thing.model));
  if (thing.drawn) game::Show(thing.entity, true);
}

uint32_t Add(const char* by, uint64_t hash, uint64_t wanted, bool drawn, const float place[3], std::string* error) {
  const std::string way = by;
  const natives::Vec3 at = game::ToGame(place);
  Thing thing;
  thing.ticket = way == "plain"    ? spawn::AskObject(hash, at, error)
                 : way == "weapon" ? spawn::AskWeaponThing(static_cast<uint32_t>(hash), 0, at, error)
                                   : spawn::AskWeaponThing(0, static_cast<uint32_t>(hash), at, error);
  if (!thing.ticket) {
    log::Line("weapon things: by %s 0x%llX not asked for: %s", by, static_cast<unsigned long long>(hash), error->c_str());
    return 0;
  }
  thing.by = by;
  thing.hash = hash;
  thing.wanted = wanted;
  thing.drawn = drawn;
  std::lock_guard<std::mutex> lock(g_mutex);
  thing.number = ++g_numbers;
  g_things.push_back(thing);
  return thing.number;
}

// On the script thread: how many went.
size_t LetAllGo() {
  std::lock_guard<std::mutex> lock(g_mutex);
  size_t gone = 0;
  for (Thing& thing : g_things) {
    if (thing.ticket) g_orphans.push_back(thing.ticket);
    if (thing.entity.valid()) ++gone;
    Watched([&] { LetGo(&thing.entity); });
  }
  g_things.clear();
  for (ThrownItem& item : g_thrown_items) {
    if (item.ticket) g_orphans.push_back(item.ticket);
    if (item.entity.valid()) ++gone;
    Watched([&] { LetGo(&item.entity); });
  }
  g_thrown_items.clear();
  return gone;
}

// What a trial compares before and after: how much of the game's stores is taken, each -1 where it cannot be read, and what
// went wrong so far. Only read, for any thread.
std::string Numbers() {
  constexpr uintptr_t kWeapons = 0xABBE940, kObjects = 0xABBE2E8, kOrders = 0x926A9A0;   // a store's address each: +0x10 how many are taken
  constexpr uintptr_t kRecords = 0x76472E0, kFlying = 0x99AAF70;                         // +0x3C how many; a store, counted
  const uintptr_t base = game_image::Get().base;
  const ReadGame read = [](uint64_t at, void* out, size_t size) { return at >= 0x10000 && kinhook::memory::ReadSafe(at, out, size); };
  const auto store = [&](uintptr_t rva) {
    uint64_t at = 0;
    return base && read(base + rva, &at, sizeof at) ? at : 0;
  };
  const auto number = [&](uintptr_t rva, uint64_t offset) {
    const uint64_t at = store(rva);
    uint32_t value = 0;
    return at && read(at + offset, &value, sizeof value) ? std::to_string(value) : std::string("-1");
  };
  return protocol::Reply()
      .Raw("weapons", number(kWeapons, 0x10))
      .Raw("objects", number(kObjects, 0x10))
      .Raw("orders", number(kOrders, 0x10))
      .Raw("records", number(kRecords, 0x3C))
      .Raw("flying", std::to_string(PlacesTaken(store(kFlying), read)))
      .U64("held_tasks", spawn::Get().left_pinned)
      .U64("faults", script_tick::Faults())
      .U64("native_faults", natives::Faults())
      .Done();
}

// On the script thread.
std::string Told(const Thing& thing) {
  float at[3] = {};
  const bool there = thing.entity.valid() && game::Exists(thing.entity);
  const bool placed = there && game::Origin(thing.entity, at);
  protocol::Reply out;
  out.U64("number", thing.number).Str("by", thing.by).Addr("hash", thing.hash);
  out.Str("is", there ? "there" : thing.entity.valid() ? "gone" : thing.ticket ? "asked for" : "not made");
  out.Str("entity", there ? "e:" + std::to_string(thing.entity.a) + "," + std::to_string(thing.entity.b) : std::string());
  out.Addr("model", thing.model).U64("frames", static_cast<uint64_t>(thing.frames)).U64("state", thing.state);
  if (placed) out.Raw("at", "[" + std::to_string(at[0]) + "," + std::to_string(at[1]) + "," + std::to_string(at[2]) + "]");
  if (!thing.why.empty()) out.Str("why", thing.why);
  return out.Done();
}

// Everything there is, or the one with this number.
std::string State(uint32_t only) {
  constexpr DWORD kWaitMs = 5000;
  std::string error, list, why;
  bool known = false;
  if (!script_tick::Run(
          [&] {
            known = spawn::KnowsWeaponThings(&why);
            std::lock_guard<std::mutex> lock(g_mutex);
            for (const Thing& thing : g_things) {
              if (only == 0 || thing.number == only) list += (list.empty() ? "" : ",") + Told(thing);
            }
          },
          kWaitMs, &error)) {
    return protocol::Error(error);
  }
  protocol::Reply out;
  out.Bool("ok", true).Bool("known", known);
  if (!known) out.Str("why", why);
  const BackGunsPlay backs = BackGuns();
  out.Str("backs", backs == BackGunsPlay::All ? "all" : backs == BackGunsPlay::Recorded ? "recorded" : "off").Str("rounds", Rounds() ? "on" : "off");
  return out.Raw("things", "[" + list + "]").Raw("numbers", Numbers()).Done();
}

bool Number(const std::string& text, float* out) {
  char* end = nullptr;
  *out = std::strtof(text.c_str(), &end);
  return end != text.c_str() && *end == 0 && std::isfinite(*out);
}

}  // namespace

void AsItComes(const natives::Entity& entity) {
  Call(kSetEntityAsMissionEntity, Args().E(entity).B(true).B(true));
  game::Freeze(entity, true);
  game::Collides(entity, false);
  game::Invincible(entity, true);
  game::Show(entity, false);
}

void TakeOut(natives::Entity* entity) {
  Watched([&] { LetGo(entity); });
}

uint32_t Make(uint32_t weapon, uint32_t ammo, uint64_t model, const float place[3], std::string* error) {
  if ((weapon != 0) == (ammo != 0)) {
    *error = "either a weapon or ammunition is asked for";
    return 0;
  }
  return Add(weapon ? "weapon" : "ammo", weapon ? weapon : ammo, model, false, place, error);
}

void Step() {
  if constexpr (kTrial) {
    std::string why;
    spawn::KnowsWeaponThings(&why);   // the log says at the start whether it can be tried
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Thing& thing : g_things) {
    if (!thing.ticket) continue;
    spawn::Ticket ticket = spawn::Look(thing.ticket, false);
    thing.frames = ticket.frames;
    thing.state = ticket.state;
    if (ticket.stage == spawn::Stage::kRunning) continue;
    spawn::Look(thing.ticket, true);
    Watched([&] { Take(thing, ticket); });
  }
  for (ThrownItem& item : g_thrown_items) {
    if (!item.ticket) continue;
    spawn::Ticket ticket = spawn::Look(item.ticket, false);
    if (ticket.stage == spawn::Stage::kRunning) continue;
    spawn::Look(item.ticket, true);
    item.ticket = 0;
    if (ticket.stage != spawn::Stage::kDone || !ticket.entity.valid()) {
      item.asks.DidNotCome();
      SayOnce(Named(item) + ", did not come: " + (ticket.error.empty() ? std::string("the game did not make it") : ticket.error) + " (ask " +
              std::to_string(item.asks.asks()) + " of " + std::to_string(AsksForOne::kMost) + ")");
    } else {
      item.entity = ticket.entity;
      item.asks.Came();
      Watched([&] {
        AsItComes(item.entity);
        item.model = game::ModelOf(item.entity);
        const uint64_t known = ModelInTheAir(item.weapon);
        if (!RightThing(item.model, known)) {
          // By the hash of ammunition it may be a box of it, which is not shown. By that of the weapon it is the weapon.
          SayOnce(Hex(item.weapon, 8) + " came as the model " + Hex(item.model, 16) + ", and in the air it was " + Hex(known, 16) +
                  (item.ammo ? ": not shown, and not asked for again" : ": shown all the same"));
          if (item.ammo) {
            spawn::NeverAgain(item.ammo);
            LetGo(&item.entity);
            item.asks.DidNotCome();
            return;
          }
        } else {
          SayOnce(Hex(item.weapon, 8) + " is there, of the model " + Hex(item.model, 16) + (item.ammo ? ", by its ammunition " + Hex(item.ammo, 8) : std::string()));
        }
        if (item.want_visible) {
          game::PutOrigin(item.entity, item.at, item.turn[2]);
          game::SetTurn(item.entity, item.turn);
          game::Show(item.entity, true);
          item.shown = true;
        }
      });
    }
  }
  for (size_t i = 0; i < g_orphans.size();) {
    spawn::Ticket ticket = spawn::Look(g_orphans[i], false);
    if (ticket.stage == spawn::Stage::kRunning) {
      ++i;
      continue;
    }
    spawn::Look(g_orphans[i], true);
    Watched([&] { LetGo(&ticket.entity); });
    g_orphans.erase(g_orphans.begin() + static_cast<std::ptrdiff_t>(i));
  }
}

bool Owns(const natives::Entity& object) {
  if (!object.valid()) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  return std::any_of(g_things.begin(), g_things.end(), [&](const Thing& thing) { return thing.entity == object; }) ||
         std::any_of(g_thrown_items.begin(), g_thrown_items.end(), [&](const ThrownItem& item) { return item.entity == object; });
}

bool Rounds() { return g_rounds.load(); }
BackGunsPlay BackGuns() { return g_back_guns.load(); }

void KeepThrown(const std::vector<ThrownPose>& wanted) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (size_t i = 0; i < g_thrown_items.size();) {
    ThrownItem& item = g_thrown_items[i];
    const auto match = std::find_if(wanted.begin(), wanted.end(),
                                    [&](const ThrownPose& w) { return w.key == item.key && w.weapon == item.weapon; });
    if (match == wanted.end()) {
      if (item.ticket) g_orphans.push_back(item.ticket);
      Watched([&] { LetGo(&item.entity); });
      g_thrown_items.erase(g_thrown_items.begin() + static_cast<std::ptrdiff_t>(i));
      continue;
    }
    ++i;
  }
  if (wanted.empty()) return;
  std::string why;
  const bool can_spawn = spawn::KnowsWeaponThings(&why);
  for (const ThrownPose& want : wanted) {
    auto it = std::find_if(g_thrown_items.begin(), g_thrown_items.end(),
                           [&](const ThrownItem& item) { return item.key == want.key && item.weapon == want.weapon; });
    if (it == g_thrown_items.end()) {
      if (g_thrown_items.size() >= 12) continue;
      ThrownItem fresh;
      fresh.key = want.key;
      fresh.weapon = want.weapon;
      it = g_thrown_items.insert(g_thrown_items.end(), fresh);
    }
    ThrownItem& item = *it;
    if (want.round) item.ammo = want.ammo;
    if (!item.ticket && !item.entity.valid() && item.asks.May()) {
      std::string err;
      if (!can_spawn) {
        SayOnce(Hex(item.weapon, 8) + " is not shown in the air: " + why);
      } else if (want.round && want.ammo == 0) {
        SayOnce("the round of " + Hex(item.weapon, 8) + " is not shown: the game does not say its ammunition of the actor, who has not got the launcher");
      } else if (item.ticket = want.round ? spawn::AskWeaponThing(0, want.ammo, game::ToGame(want.at), &err) : spawn::AskWeaponThing(want.weapon, 0, game::ToGame(want.at), &err);
                 item.ticket) {
        item.asks.Asked();
      } else {
        SayOnce(Hex(item.weapon, 8) + " is not asked for: " + err);   // it may be for this tick alone, and is tried again in the next
      }
    } else if (item.asks.GivenUp() && !std::exchange(item.said, true)) {
      SayOnce(Named(item) + ", is given up: asked for " + std::to_string(AsksForOne::kMost) + " times");
    }
    item.want_visible = want.visible;
    std::memcpy(item.at, want.at, sizeof item.at);
    std::memcpy(item.turn, want.turn, sizeof item.turn);
    if (!item.entity.valid()) continue;
    if (!game::Exists(item.entity)) {
      SayOnce(Named(item) + ", is gone from the game: it is asked for again");
      item.entity = natives::Entity{};
      item.asks.DidNotCome();
      item.shown = false;
      continue;
    }
    if (want.visible && !std::exchange(item.said, true)) {
      SayOnce(Named(item) + ", is seen at (" + std::to_string(want.at[0]) + ", " + std::to_string(want.at[1]) + ", " + std::to_string(want.at[2]) + ")");
    }
    Watched([&] {
      if (want.visible) {
        game::PutOrigin(item.entity, want.at, want.turn[2]);
        game::SetTurn(item.entity, want.turn);
        if (!item.shown) {
          game::Show(item.entity, true);
          item.shown = true;
        }
      } else if (item.shown) {
        game::Show(item.entity, false);
        item.shown = false;
      }
    });
  }
}

natives::Entity ObjectOf(uint64_t key) {
  for (const ThrownItem& item : g_thrown_items) {
    if (item.key == key && item.entity.valid() && game::Exists(item.entity)) return item.entity;
  }
  return natives::Entity{};
}

void RemoveAllNow(std::vector<LeftEntity>* left) {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_things.empty() && g_thrown_items.empty()) return;
  }
  std::string error;
  if (script_tick::Run([] { log::Line("weapon things: %zu taken out of the game", LetAllGo()); }, script_tick::kLeavingWaitMs, &error)) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Thing& thing : g_things) {
    if (!thing.entity.valid()) continue;
    LeftEntity entity;
    entity.object = true;
    entity.a = thing.entity.a;
    entity.b = thing.entity.b;
    entity.model = thing.model;
    left->push_back(entity);
  }
  for (const ThrownItem& item : g_thrown_items) {
    if (!item.entity.valid()) continue;
    LeftEntity entity;
    entity.object = true;
    entity.a = item.entity.a;
    entity.b = item.entity.b;
    entity.model = item.model;
    left->push_back(entity);
  }
  log::Line("weapon things: they stay in the game (for the next plugin to take out): %s", error.c_str());
}

// prop weapon | prop weapon weapon|ammo|plain <hash> <x> <y> <z> [is <model>] | ... <hash> here [<metres to the right>]
// [is <model>] | prop weapon backs all|recorded|off | prop weapon rounds on|off | prop weapon off: makes one, drawn at once, and says what came of it. `plain` makes a plain object of a model,
// to be seen beside it; `here` is two metres in front of the picture's camera, at its height. Places in the director's space.
std::string Command(const std::vector<std::string>& words) {
  constexpr DWORD kWaitMs = 5000;
  constexpr ULONGLONG kMakingMs = 20000;   // from the command on: gta6d waits 30 s for the answer, and meanwhile nothing else gets in
  const ULONGLONG until = GetTickCount64() + kMakingMs;
  const std::string usage = "usage: prop weapon | prop weapon weapon|ammo|plain <hash> <x> <y> <z> | here [<metres to the right>] [is <model>] | prop weapon backs all|recorded|off | prop weapon rounds on|off | prop weapon off";
  std::string error;
  if (words.size() == 2) return State(0);
  if (words[2] == "backs" || words[2] == "rounds") {
    const std::string to = words.size() == 4 ? words[3] : std::string();
    if (words[2] == "rounds" && (to == "on" || to == "off")) g_rounds.store(to == "on");
    else if (words[2] == "backs" && (to == "all" || to == "recorded" || to == "off")) {
      g_back_guns.store(to == "all" ? BackGunsPlay::All : to == "recorded" ? BackGunsPlay::Recorded : BackGunsPlay::Off);
    } else {
      return protocol::Error(usage);
    }
    log::Line("weapon things: %s %s", words[2] == "rounds" ? "launchers' rounds in the film are" : "guns on backs in the film are", to.c_str());
    return State(0);
  }
  if (words.size() == 3 && words[2] == "off") {
    if (!script_tick::Run([] { LetAllGo(); }, kWaitMs, &error)) return protocol::Error(error);
    return State(0);
  }
  std::vector<std::string> t = words;
  uint64_t hash = 0, model = 0;
  if (t.size() > 6 && t[t.size() - 2] == "is") {
    if (!protocol::ParseU64(t.back(), &model)) return protocol::Error(usage);
    t.resize(t.size() - 2);
  }
  if (t.size() < 5 || !protocol::ParseU64(t[3], &hash) || hash == 0) return protocol::Error(usage);
  const char* by = t[2] == "weapon" ? "weapon" : t[2] == "ammo" ? "ammo" : t[2] == "plain" ? "plain" : nullptr;
  const bool plain = t[2] == "plain", here = t[4] == "here";
  if (!by || (!plain && hash > 0xFFFFFFFFull)) return protocol::Error(usage);
  float given[3] = {};
  if (here ? t.size() > 6 || (t.size() == 6 && !Number(t[5], &given[0])) : t.size() != 7 || !Number(t[4], &given[0]) || !Number(t[5], &given[1]) || !Number(t[6], &given[2])) {
    return protocol::Error(usage);
  }
  uint32_t number = 0;
  const auto make = [&] {
    float place[3] = {given[0], given[1], given[2]};
    if (here) {
      game::View view;
      if (!game::RenderedView(&view)) {
        error = "the game's view cannot be read";
        return;
      }
      const float c = std::cos(view.yaw), s = std::sin(view.yaw);
      place[0] = view.position[0] - s * 2.0f + c * given[0];
      place[1] = view.position[1];
      place[2] = view.position[2] - c * 2.0f - s * given[0];
    }
    number = Add(by, hash, model, true, place, &error);
  };
  if (std::string late; !script_tick::Run(make, kWaitMs, &late)) return protocol::Error(late);
  if (!number) return protocol::Error(error);
  for (; GetTickCount64() < until; Sleep(20)) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto one = std::find_if(g_things.begin(), g_things.end(), [&](const Thing& thing) { return thing.number == number; });
    if (one == g_things.end() || !one->ticket) break;
  }
  return State(number);
}

}  // namespace gta6d::weapon_things
