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

#include "plugin/natives.h"

namespace gta6d::arms {

// Reads the list. Before the script tick goes in.
void Init();
// The weapons there are, as paths. Empty when the list could not be read.
const std::vector<std::string>& List();

// On the script thread, every tick, for each ped that is to hold something or was told to before:
// `wish` is the weapon's hash, or 0 for empty hands. The weapon is given once (again when the ped
// is found without it), then put in its hands. `key` is the caller's number for the ped's part (the
// film's actor); a new ped under the same key starts anew. `carry`, with empty hands: a weapon it is to have on
// it, given and not drawn (it draws it later in the film: a recording's gun, core/gunplay.h). `hands_free`: nothing
// else has its hands (no scene, act or ride): what it holds is looked at now and then and put back in its hand, since
// the game puts a weapon away for a scene and leaves it away when the scene is cleared (2026-12-17).
void Keep(int key, const natives::Entity& ped, uint32_t wish, uint32_t carry = 0, bool hands_free = false);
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

// Puts a weapon it carries in its hands at once (SET_CURRENT_PED_WEAPON). On the script thread.
void Hold(const natives::Entity& ped, uint32_t weapon);

// Whether the ped carries the weapon on its body now. On the script thread.
bool Carries(const natives::Entity& ped, uint32_t weapon);

}  // namespace gta6d::arms
