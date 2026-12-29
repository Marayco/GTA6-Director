#pragma once

// Weapons, and what is thrown or shot, in the game as things by themselves (spawn::AskWeaponThing). Each is held where it was
// asked for, met by nothing, not to be hurt and not drawn, from the tick it comes in. One that is of another model than was
// wanted goes again at once, and is not asked for any more.
//
// Nothing of a film asks for one yet: only the command `prop weapon` does, and only in a build made for a trial.

#include <cstdint>
#include <string>
#include <vector>

#include "core/left_behind.h"
#include "plugin/natives.h"

namespace gta6d::weapon_things {

// The command is there. Off in every release: turned on by hand for the build of a trial.
inline constexpr bool kTrial = false;

// On the script thread, `place` in the director's space: by the hash of a weapon or by that of ammunition, the other 0. `model`:
// what it has to be, 0 for whatever comes. Its number, or 0 with the reason.
uint32_t Make(uint32_t weapon, uint32_t ammo, uint64_t model, const float place[3], std::string* error);
// Every tick, after spawn::Step.
void Step();
// Whether this object is one of them. For any thread.
bool Owns(const natives::Entity& object);
// All of them out of the game now; what cannot be taken out is written to `left`. Not on the script thread.
void RemoveAllNow(std::vector<LeftEntity>* left);
// `prop weapon ...`, its words from "prop" on. Not on the script thread.
std::string Command(const std::vector<std::string>& words);

}  // namespace gta6d::weapon_things
