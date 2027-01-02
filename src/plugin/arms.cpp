#include "plugin/arms.h"
#include "core/packed_resource.h"

#include <windows.h>

#include <map>
#include <mutex>

#include "core/gun_setups.h"
#include "core/weapon_names.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/log.h"
#include "plugin/spawn.h"

namespace gta6d::arms {
namespace {

using natives::Args;
using natives::Call;

constexpr uint64_t kIsPedCarryingWeapon = 0x2BD74AAD0D65E791ull;   // (ped, weapon) -> bool
constexpr uint64_t kSetCurrentPedWeapon = 0xAB6883F352096D4Dull;   // (ped, weapon, true, place, false, false, 0)
constexpr uint32_t kUnarmed = 0x5595784Fu;                         // the game's "Unarmed"
constexpr uint64_t kGiveAgainMs = 1500;   // the game takes some frames to put a given weapon on the body
constexpr uint64_t kLookInHandMs = 200;   // how often a held weapon is looked for in the hand
constexpr uint64_t kLookAwaitedMs = 50;   // ... and one that was told to be there and is not yet
constexpr int kNextGives = 2;             // how often one that is drawn later is given ahead of that
constexpr int kInItsSetup = 2;            // so many of the gives are in the setup, the rest plain: nobody is to stay without

struct Part {
  natives::Entity ped;
  uint32_t wish = 0;
  uint32_t held = 0;
  int place = kAtTheRightHand;   // where that was told to be
  uint32_t ticket = 0;      // the give that runs (plugin/spawn.h)
  WeaponGives gives;
  uint64_t given_at = 0;
  uint32_t carried = 0;     // the weapon it was last found to have on it with empty hands (Keep's `carry`)
  uint64_t looked_at = 0;   // when the hand was last looked at
  WeaponWait wait;          // when the game is told of it again, and what a standing world does for it
  std::string problem;
  uint32_t next = 0;        // the weapon it changes that in its hand for (Keep's `next`), found on it or given ahead
  bool next_there = false;
  int next_gives = 0;
  uint32_t next_ticket = 0;
  uint64_t next_at = 0;     // when that was last looked at
  GivenSetups setups;       // how its weapons were given (Keep's `setup`)
  bool comes_off = false;   // the one it is to have goes, to be given in another
  uint32_t tinted_weapon = 0;
  int tinted_value = 0;
  uint32_t parts_weapon = 0;
  std::vector<uint32_t> parts_synced;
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
    arm.gives = part.gives.count();
    arm.problem = part.problem;
    seen.push_back(arm);
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_seen = std::move(seen);
}

// Puts a weapon it carries in its hand (SET_CURRENT_PED_WEAPON): the right one, or the left (core/gun_place.h).
void Hold(const natives::Entity& ped, uint32_t weapon, int place = kAtTheRightHand) {
  Call(kSetCurrentPedWeapon, Args().E(ped).U(weapon).B(true).I(place).B(false).B(false).I(0));
}

bool Carries(const natives::Entity& ped, uint32_t weapon) {
  return (Call(kIsPedCarryingWeapon, Args().E(ped).U(weapon)).Int() & 0xFF) != 0;
}

// True while `weapon` is on it in another setup than the film wants now: it is taken off, to be given anew.
bool ComesOff(Part* part, const natives::Entity& ped, uint32_t weapon, uint32_t setup, uint64_t now) {
  if (weapon == 0 || !part->setups.Differs(weapon, setup)) return false;
  // While few script references are left it could not be given anew: better the other setup than an empty hand.
  if (!natives::RoomToMake()) return false;
  const GivenSetups::Do todo = part->setups.Look(weapon, setup, Carries(ped, weapon), now);
  if (todo == GivenSetups::Do::TakeOff) {
    const bool asked = game::TakeOffWeapon(ped, weapon);
    log::Line("arms: 0x%08X is on somebody in another setup than 0x%08X: %s", weapon, setup,
              asked ? "it is taken off and given anew" : "it is at no place it could be taken from, and is drawn as it is");
    if (!asked) {
      part->setups.NotAtAPlace(weapon);
      return false;
    }
  }
  return todo != GivenSetups::Do::Nothing;
}

// The weapon the part draws after the one in its hand is on it before that, for the game takes up to half a minute to load one.
// Given, it hangs on the body, where the game shows it on nobody a film makes. Not in the place of another, and what is given
// for a hand goes before it.
void GiveAhead(Part* part, const natives::Entity& ped, uint32_t next, uint32_t setup, uint64_t now) {
  if (part->next_ticket) {
    if (spawn::Look(part->next_ticket, true).stage == spawn::Stage::kRunning) return;
    part->next_ticket = 0;
  }
  if (part->next != next) {
    part->next = next;
    part->next_there = false;
    part->next_gives = 0;
    part->next_at = 0;
  }
  if (!part->ticket && ComesOff(part, ped, next, setup, now)) {
    part->next_there = false;
    part->next_gives = 0;
    part->next_at = 0;
    return;
  }
  if (next == 0 || part->next_there || part->ticket || now - part->next_at < kGiveAgainMs) return;
  part->next_at = now;
  part->next_there = Carries(ped, next);
  if (part->next_there || part->next_gives >= kNextGives || spawn::Busy()) return;
  ++part->next_gives;
  std::string error;
  part->next_ticket = spawn::AskItem(ped, next, 1, spawn::Fit::kKeep, &error, setup);
  part->setups.Given(next, setup);
}

}  // namespace

void Init() {
  HMODULE module = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&Init), &module);
  const std::string text = module ? LoadTextResource(module, L"WEAPONS") : std::string();
  if (text.empty()) {
    log::Line("arms: the list of weapons is not in the plugin");
    return;
  }
  g_list = ParseWeaponList(text);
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

void Keep(int key, const natives::Entity& ped, uint32_t wish, uint32_t carry, bool hands_free, int seat, int place, uint32_t next, uint32_t setup, uint32_t next_setup, int tint, const std::vector<uint32_t>& parts) {
  Part& part = g_parts[key];
  if (part.ped.a != ped.a || part.ped.b != ped.b) {
    // Another ped plays the part: it holds what the game gave it.
    if (part.next_ticket) g_orphans.push_back(part.next_ticket);
    const uint32_t ticket = part.ticket;
    part = Part{};
    part.ped = ped;
    part.ticket = ticket;   // a give that still runs is waited for before the next one
  }
  const uint64_t now = GetTickCount64();
  const double world = game_clock::WorldSeconds();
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
  part.wait.Asks(wish, seat);
  if (!hands_free) part.wait.HandsTaken();
  // What it must have on it: what it holds, or with empty hands what it draws later.
  const uint32_t need = wish != 0 ? wish : carry;
  if (part.wish != need) {
    part.wish = need;
    part.gives = WeaponGives{};
    part.given_at = 0;
    part.problem.clear();
    changed = true;
  }
  // When exact component hashes (`parts`) are recorded, SyncWeaponParts modifies the live weapon object in place
  // without needing to drop and re-give the gun when a preset setup differs. Keep legacy ComesOff for older films.
  part.comes_off = parts.empty() && ComesOff(&part, ped, need, setup, now);
  if (part.comes_off) {
    part.held = part.carried = 0;
    part.gives = WeaponGives{};
    part.given_at = 0;
    part.wait.HandsTaken();
    Tell();
    return;
  }
  if (wish == 0) place = part.place;
  if (part.held != 0 && place != part.place) {   // from one hand into the other: out of the first
    Hold(ped, kUnarmed, part.place);
    part.held = 0;
  }
  part.place = place;
  GiveAhead(&part, ped, wish != 0 && wish == part.held && next != wish ? next : 0, next_setup, now);
  if (wish == part.held && (need == 0 || wish != 0 || part.carried == need)) {
    // Held, as far as it was told: a scene the game played put it away (the person's C Actor, its pistol gone after a
    // map was read and stood empty-handed from then on), so with its hands free again it goes back in them.
    const uint64_t awaited = part.wait.told_at();
    const uint64_t every = awaited != 0 && now - awaited < WeaponWait::kComesWithinMs ? kLookAwaitedMs : kLookInHandMs;
    if (hands_free && wish != 0 && now - part.looked_at >= every) {
      part.looked_at = now;
      // Not the one the game only wants there, which it is from the moment it was told, nor one that hangs on the back: that is
      // told until it is in the hand (core/gun_place.h HasCome).
      const GunAnswers has = game::HandsOf(ped);
      const uint32_t in_the_hand = InTheHands(has);
      const bool come = HasCome(has, wish, place == kAtTheLeftHand), on_it = !come && Carries(ped, wish);
      const uint64_t told = part.wait.first_told();   // the first time, whoever has waited for it anew since
      if (part.gives.Look(now, come || on_it)) {
        log::Line("arms: part %d has lost 0x%08X: it is given anew", key, wish);
        part.held = 0;   // from the next tick on
        Tell();
        return;
      }
      if (come && parts.empty() && part.setups.Unknown(wish)) {
        const uint32_t is = game::SilencedSetup(ped, place, wish);
        part.setups.IsIn(wish, is);
        log::Line("arms: part %d has 0x%08X its model came with: its parts are those of the setup 0x%08X, and the film has it in 0x%08X", key, wish, is, setup);
        if (is != setup && setup != 0 && natives::RoomToMake()) part.setups.RetryInHand(wish);
      }
      if (come && !parts.empty() && (part.parts_weapon != wish || part.parts_synced != parts)) {
        if (game::SyncWeaponParts(ped, place, parts)) {
          part.parts_weapon = wish;
          part.parts_synced = parts;
        }
      }
      if (come && tint > 0 && (part.tinted_weapon != wish || part.tinted_value != tint)) {
        game::SetWeaponTint(ped, place, tint);
        part.tinted_weapon = wish;
        part.tinted_value = tint;
      }
      switch (part.wait.Look(now, world, come, on_it)) {
        case WeaponWait::Do::Nothing:
          if (told && come) log::Line("arms: part %d has 0x%08X in its hand %.1f s after it was told", key, wish, static_cast<double>(now - told) / 1000.0);
          break;
        case WeaponWait::Do::Tell:
          Hold(ped, wish, place);
          if (!told) log::Line("arms: part %d had put 0x%08X away: back in its hand", key, wish);
          break;
        case WeaponWait::Do::Empty:
          log::Line("arms: part %d sits, and the game did not put 0x%08X in its hand there (it had 0x%08X): the hand is emptied, and the game told once more", key, wish, in_the_hand);
          if (in_the_hand != 0) Hold(ped, kUnarmed);
          break;
      }
    } else if (wish == 0 && part.gives.count() > 0 && now - part.looked_at >= kLookInHandMs) {
      part.looked_at = now;
      part.gives.Look(now, Carries(ped, need));
    }
    if (changed) Tell();
    return;
  }
  if (wish == 0 && part.held != 0) {   // put away at once, not only when what is drawn next has come
    Hold(ped, kUnarmed, place);
    part.held = 0;
    part.wait.HandsTaken();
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
    if (!part.gives.May()) {
      if (part.problem.empty()) {
        part.problem = "the game did not put it on the ped";
        log::Line("arms: part %d does not carry 0x%08X after %d gives", key, need, part.gives.count());
        changed = true;
      }
    } else if (now - part.given_at >= kGiveAgainMs && !part.next_ticket && !spawn::Busy()) {   // it may be the one given ahead
      // Where there is room first; then in the place of one of its kind, which is removed, not
      // dropped (Kerosene's order: nothing lands on the ground and no weapon is thrown away).
      std::string error;
      part.ticket = spawn::AskItem(ped, need, 1, part.gives.count() == 0 ? spawn::Fit::kKeep : spawn::Fit::kSwapRemove, &error,
                                   part.gives.count() < kInItsSetup ? setup : 0);
      part.setups.Given(need, setup);
      part.given_at = now;
      part.gives.Given();
      if (!part.ticket) part.problem = error;
      changed = true;
    }
    if (changed) Tell();
    return;
  }
  Hold(ped, wish != 0 ? wish : kUnarmed, place);
  if (wish != 0 && tint > 0) {
    game::SetWeaponTint(ped, place, tint);
    part.tinted_weapon = wish;
    part.tinted_value = tint;
  } else {
    part.tinted_weapon = 0;
    part.tinted_value = 0;
  }
  part.wait.Told(now, world);
  if (wish == 0 || !hands_free) part.wait.HandsTaken();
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
  if (found->second.next_ticket) g_orphans.push_back(found->second.next_ticket);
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

void WaitAnew(int key) {
  const auto found = g_parts.find(key);
  if (found != g_parts.end()) found->second.wait.Anew(GetTickCount64(), game_clock::WorldSeconds());
}

bool StillOwes(int key) {
  const auto found = g_parts.find(key);
  return found != g_parts.end() && found->second.wait.Owes(GetTickCount64());
}

bool Awaited(int key, bool picture) {
  const auto found = g_parts.find(key);
  if (found == g_parts.end()) return false;
  Part& part = found->second;
  const uint32_t asked = part.wait.asked();
  const bool being_given = asked != 0 && (part.ticket != 0 || (part.held != asked && part.gives.May()));
  return part.wait.Awaited(GetTickCount64(), being_given, picture);
}

bool InTheHand(int key) {
  const auto found = g_parts.find(key);
  return found != g_parts.end() && found->second.wait.in_the_hand();
}

float RunsTheWorld(int key, bool awaited, bool for_good) {
  const auto found = g_parts.find(key);
  if (found == g_parts.end()) return 0;
  WeaponWait& wait = found->second.wait;
  return wait.Runs(GetTickCount64(), game_clock::WorldSeconds(), found->second.ticket != 0 || found->second.comes_off, awaited, for_good);
}

std::vector<Arm> State() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_seen;
}

}  // namespace gta6d::arms
