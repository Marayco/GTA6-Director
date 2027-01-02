#pragma once

// What a ped of the film holds.
//
// In GTA VI a weapon is an item of a ped's inventory: the game's task VI_GIVE_ITEM_TO_PED_ASYNC adds
// one (plugin/spawn.h AskItem: held and waited for), a ped carries two long guns, two handguns and
// one melee weapon on its body, and SET_CURRENT_PED_WEAPON puts a carried one in its hands. The
// peds the director makes have an inventory as the story's characters do (measured 2026-12-15 on
// cs_lucia_dad: a Kozlov KZ-59 given, carried and held). All of it is Kerosene's
// finding (src/weapons.cpp, research/weapons/NOTES.md, MIT), checked on this build.
//
// The weapons are the game's own, by their names in the game (data/weapons.txt, packed into the
// plugin): a path "Weapons/<kind>/<title>/0x<hash>" for each (core/weapon_names.h).

#include <cstdint>
#include <string>
#include <vector>

#include "core/gun_place.h"
#include "core/weapon_names.h"
#include "core/weapon_wait.h"
#include "plugin/natives.h"

namespace gta6d::arms {

// Reads the list. Before the script tick goes in.
void Init();
// The weapons there are, as paths. Empty when the list could not be read.
const std::vector<std::string>& List();
// The kind of a weapon of the list, by its hash; null for another thing somebody may hold.
const WeaponGroup* KindOf(uint32_t weapon);
bool Thrown(uint32_t weapon);
// The weapons of the list a ped has on it, in its hand or put away. Script thread.
std::vector<uint32_t> CarriedBy(const natives::Entity& ped);

// On the script thread, every tick, for each ped that is to hold something or was told to before:
// `wish` is the weapon's hash, or 0 for empty hands. The weapon is given once (again when the ped
// is found without it), then put in its hands. `key` is the caller's number for the ped's part (the
// film's actor); a new ped under the same key starts anew. `carry`, with empty hands: a weapon it is to have on
// it, given and not drawn (it draws it later in the film: a recording's gun, core/gunplay.h). `hands_free`: nothing
// else has its hands (no scene, act or ride): what it holds is looked at now and then and put back in its hand, since
// the game puts a weapon away for a scene and leaves it away when the scene is cleared (2026-12-17). `seat`: the
// one of a vehicle it is held on, where the game takes some weapons and others never: then the hand is empty. `place`: which
// hand `wish` goes into (core/gun_place.h). `next`, with a weapon in the hand: another that it changes that for later, given
// meanwhile where there is room for it, so that the game has loaded it by then. `setup`, `next_setup`: the game's setup that what is
// to be on it, and `next`, is given in (core/gun_setups.h); 0 the plain one. One that is on
// it in another is taken off and given anew.
void Keep(int key, const natives::Entity& ped, uint32_t wish, uint32_t carry = 0, bool hands_free = false, int seat = WeaponWait::kNoSeat,
          int place = kAtTheRightHand, uint32_t next = 0, uint32_t setup = 0, uint32_t next_setup = 0, int tint = 0,
          const std::vector<uint32_t>& parts = {});
// The part is gone (its actor left the film, its ped went).
void Forget(int key);
// Once a tick, before the parts are kept.
void Step();

// How a part stands, for the commands and the log.
struct Arm {
  int key = 0;
  uint32_t wish = 0;
  uint32_t held = 0;      // what the ped was last told to hold
  int gives = 0;          // how often the wish was given to it
  std::string problem;    // why it does not hold it, when it does not
};
std::vector<Arm> State();

// The world stands and does not run for anything: for how many seconds it is to run for the part's weapon, that is being
// given, or that the game was told to put in its hand and has not yet; 0 for none. That counts as one of the times it may
// (core/weapon_wait.h), so it is asked only by who then lets it run. `awaited`: the place is read in, or a picture waits for
// it. `for_good`: the world stands until it is asked to run. Script thread.
float RunsTheWorld(int key, bool awaited, bool for_good);
// A picture is not to be made yet: the part's weapon is not in the hand, and what there is to try for it is not over
// (WeaponWait::Owes). Script thread.
bool StillOwes(int key);
// The part's weapon is to be in the hand and is not there yet, and what begins now waits for it (WeaponWait::Awaited; `picture`:
// a still or a video, which waits for so long only once). And whether it was there at the last look. Script thread.
bool Awaited(int key, bool picture);
bool InTheHand(int key);
// A picture is about to be made, the part's ped has come into it, or its moment is held no longer: a weapon that is not in
// the hand yet is waited for from now on, whatever time went by before. Once for each. Script thread.
void WaitAnew(int key);

}  // namespace gta6d::arms
