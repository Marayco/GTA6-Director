#include "plugin/arms.h"

#include <windows.h>

#include <map>
#include <mutex>

#include "core/weapon_names.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/spawn.h"

namespace gta6d::arms {
namespace {

using natives::Args;
using natives::Call;

constexpr uint64_t kIsPedCarryingWeapon = 0x2BD74AAD0D65E791ull;   // (ped, weapon) -> bool
constexpr uint64_t kSetCurrentPedWeapon = 0xAB6883F352096D4Dull;   // (ped, weapon, true, 0, false, false, 0)
constexpr uint32_t kUnarmed = 0x5595784Fu;                         // the game's "Unarmed"
constexpr int kMostGives = 4;
constexpr uint64_t kGiveAgainMs = 1500;   // the game takes some frames to put a given weapon on the body
constexpr uint64_t kLookInHandMs = 200;   // how often a held weapon is looked for in the hand
// Told to put a weapon in the hand the game does so once it has read the weapon and its moves in: 0.3 to 1 s, and 3 to 18 s
// while it is still reading the place in around the camera, however often it is told (12 films opened, 2026-12-22).
constexpr uint64_t kTellAgainMs = 5000;
constexpr uint64_t kFirstTellAgainMs = 400;   // once, for one that was dropped with what they did as it was told
// For so long it is waited for all the time, and then for a moment each time it is told again.
constexpr uint64_t kComesWithinMs = 25000;
constexpr uint64_t kStillComesMs = 120000;
constexpr uint64_t kLooksAgainMs = 600;

struct Part {
  natives::Entity ped;
  uint32_t wish = 0;
  uint32_t held = 0;
  uint32_t ticket = 0;      // the give that runs (plugin/spawn.h)
  int gives = 0;
  uint64_t given_at = 0;
  uint32_t carried = 0;     // the weapon it was last found to have on it with empty hands (Keep's `carry`)
  uint64_t looked_at = 0;   // when the hand was last looked at
  uint64_t told_at = 0;     // when the game was first told to put it there; 0 once it was seen there
  uint64_t again_at = 0;    // ... and when last
  bool told_twice = false;  // ... again so soon after the first time (kFirstTellAgainMs)
  std::string problem;
};

std::vector<std::string> g_list;
std::map<int, Part> g_parts;   // owned by the script thread
std::vector<uint32_t> g_orphans;   // gives of parts that are gone: taken when they end
std::mutex g_mutex;            // g_seen is read from other threads
std::vector<Arm> g_seen;

void Tell() {
  std::vector<Arm> seen;
  for (const auto& [key, part] : g_parts) {
    Arm arm;
    arm.key = key;
    arm.wish = part.wish;
    arm.held = part.held;
    arm.gives = part.gives;
    arm.problem = part.problem;
    seen.push_back(arm);
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_seen = std::move(seen);
}

// Puts a weapon it carries in its hands (SET_CURRENT_PED_WEAPON).
void Hold(const natives::Entity& ped, uint32_t weapon) {
  Call(kSetCurrentPedWeapon, Args().E(ped).U(weapon).B(true).I(0).B(false).B(false).I(0));
}

bool Carries(const natives::Entity& ped, uint32_t weapon) {
  return (Call(kIsPedCarryingWeapon, Args().E(ped).U(weapon)).Int() & 0xFF) != 0;
}

}  // namespace

void Init() {
  HMODULE module = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&Init), &module);
  const HRSRC found = module ? FindResourceW(module, L"WEAPONS", MAKEINTRESOURCEW(10)) : nullptr;
  const HGLOBAL loaded = found ? LoadResource(module, found) : nullptr;
  const char* text = loaded ? static_cast<const char*>(LockResource(loaded)) : nullptr;
  if (!text) {
    log::Line("arms: the list of weapons is not in the plugin");
    return;
  }
  g_list = ParseWeaponList(std::string_view(text, SizeofResource(module, found)));
  log::Line("arms: %zu weapons listed", g_list.size());
}

const std::vector<std::string>& List() { return g_list; }

namespace {
const std::map<uint32_t, WeaponGroup>& Kinds() {
  static const std::map<uint32_t, WeaponGroup> kinds = [] {
    std::map<uint32_t, WeaponGroup> out;
    for (const std::string& path : g_list) {
      uint32_t hash = 0;
      WeaponName name;
      if (CityWeapon(path, &hash) && ParseWeapon(path, &name)) out.emplace(hash, name.group);
    }
    return out;
  }();
  return kinds;
}
}  // namespace

const WeaponGroup* KindOf(uint32_t weapon) {
  const auto found = Kinds().find(weapon);
  return found == Kinds().end() ? nullptr : &found->second;
}

std::vector<uint32_t> CarriedBy(const natives::Entity& ped) {
  std::vector<uint32_t> out;
  for (const auto& [weapon, kind] : Kinds()) {
    if (Carries(ped, weapon)) out.push_back(weapon);
  }
  return out;
}

bool Thrown(uint32_t weapon) {
  const WeaponGroup* kind = KindOf(weapon);
  return kind && *kind == WeaponGroup::Thrown;
}

void Keep(int key, const natives::Entity& ped, uint32_t wish, uint32_t carry, bool hands_free) {
  Part& part = g_parts[key];
  if (part.ped.a != ped.a || part.ped.b != ped.b) {
    // Another ped plays the part: it holds what the game gave it.
    const uint32_t ticket = part.ticket;
    part = Part{};
    part.ped = ped;
    part.ticket = ticket;   // a give that still runs is waited for before the next one
  }
  const uint64_t now = GetTickCount64();
  bool changed = false;
  if (part.ticket) {
    const spawn::Ticket look = spawn::Look(part.ticket, true);
    if (look.stage == spawn::Stage::kRunning) return;
    part.ticket = 0;
    if (look.stage == spawn::Stage::kFailed) {
      part.problem = look.error;
      log::Line("arms: part %d was not given 0x%08X: %s", key, part.wish, look.error.c_str());
      changed = true;
    }
  }
  if (!hands_free) part.told_at = 0;   // looked at once they are
  // What it must have on it: what it holds, or with empty hands what it draws later.
  const uint32_t need = wish != 0 ? wish : carry;
  if (part.wish != need) {
    part.wish = need;
    part.gives = 0;
    part.given_at = 0;
    part.problem.clear();
    changed = true;
  }
  if (wish == part.held && (need == 0 || wish != 0 || part.carried == need)) {
    // Held, as far as it was told: a scene the game played put it away (the person's C Actor, its pistol gone after a
    // map was read and stood empty-handed from then on), so with its hands free again it goes back in them.
    if (hands_free && wish != 0 && now - part.looked_at >= kLookInHandMs) {
      part.looked_at = now;
      if (game::CarriedWeapon(ped) == wish) {
        if (part.told_at) log::Line("arms: part %d has 0x%08X in its hand %.1f s after it was told", key, wish, static_cast<double>(now - part.told_at) / 1000.0);
        part.told_at = 0;
      } else if (Carries(ped, wish) && now - part.again_at >= (part.told_at && !part.told_twice ? kFirstTellAgainMs : kTellAgainMs)) {
        Hold(ped, wish);
        part.again_at = now;
        part.told_twice = part.told_at != 0;
        if (!part.told_at) {
          part.told_at = now;
          log::Line("arms: part %d had put 0x%08X away: back in its hand", key, wish);
        }
      }
    }
    if (changed) Tell();
    return;
  }
  if (wish == 0 && part.held != 0) {   // put away at once, not only when what is drawn next has come
    Hold(ped, kUnarmed);
    part.held = 0;
    part.told_at = 0;
    changed = true;
  }
  if (wish == 0 && (need == 0 || Carries(ped, need))) {
    Hold(ped, kUnarmed);
    part.held = 0;
    part.carried = need;
    Tell();
    return;
  }
  if (!Carries(ped, need)) {
    if (part.gives >= kMostGives) {
      if (part.problem.empty()) {
        part.problem = "the game did not put it on the ped";
        log::Line("arms: part %d does not carry 0x%08X after %d gives", key, need, part.gives);
        changed = true;
      }
    } else if (now - part.given_at >= kGiveAgainMs && !spawn::Busy()) {
      // Where there is room first; then in the place of one of its kind, which is removed, not
      // dropped (Kerosene's order: nothing lands on the ground and no weapon is thrown away).
      std::string error;
      part.ticket = spawn::AskItem(ped, need, 1, part.gives == 0 ? spawn::Fit::kKeep : spawn::Fit::kSwapRemove, &error);
      part.given_at = now;
      ++part.gives;
      if (!part.ticket) part.problem = error;
      changed = true;
    }
    if (changed) Tell();
    return;
  }
  Hold(ped, wish != 0 ? wish : kUnarmed);
  part.told_at = wish != 0 && hands_free ? now : 0;
  part.again_at = now;
  part.told_twice = false;
  part.held = wish;
  part.carried = need;
  part.problem.clear();
  Tell();
}

void Forget(int key) {
  const auto found = g_parts.find(key);
  if (found == g_parts.end()) return;
  // A give that still runs is taken when it ends (Step), so the spawner is free for the next ask.
  if (found->second.ticket) g_orphans.push_back(found->second.ticket);
  g_parts.erase(found);
  Tell();
}

void Step() {
  for (size_t i = 0; i < g_orphans.size();) {
    if (spawn::Look(g_orphans[i], true).stage == spawn::Stage::kRunning) {
      ++i;
    } else {
      g_orphans.erase(g_orphans.begin() + static_cast<std::ptrdiff_t>(i));
    }
  }
}

bool Comes(int key) {
  const auto found = g_parts.find(key);
  if (found == g_parts.end()) return false;
  const Part& part = found->second;
  if (part.ticket != 0 || part.told_at == 0) return part.ticket != 0;
  const uint64_t now = GetTickCount64(), waited = now - part.told_at;
  return waited < kComesWithinMs || (waited < kStillComesMs && now - part.again_at < kLooksAgainMs);
}

std::vector<Arm> State() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_seen;
}

}  // namespace gta6d::arms
