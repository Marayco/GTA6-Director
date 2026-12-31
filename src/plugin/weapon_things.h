#pragma once

// Weapons, and what is thrown or shot, in the game as things by themselves (spawn::AskWeaponThing). Each is held where it was
// asked for, met by nothing, not to be hurt and not drawn, from the tick it comes in. One that is of another model than was
// wanted goes again at once, and is not asked for any more.
//
// The command `prop weapon` asks for one. The film's guns on backs (core/back_gun_play.h) are plugin/props.h's; what is thrown or
// shot in it is made here (KeepThrown).

#include <cstdint>
#include <string>
#include <vector>

#include "core/back_gun_play.h"
#include "core/left_behind.h"
#include "plugin/natives.h"

namespace gta6d::weapon_things {

// The command is there. Off in every release: turned on by hand for the build of a trial.
inline constexpr bool kTrial = true;

// On the script thread, `place` in the director's space: by the hash of a weapon or by that of ammunition, the other 0. `model`:
// what it has to be, 0 for whatever comes. Its number, or 0 with the reason.
uint32_t Make(uint32_t weapon, uint32_t ammo, uint64_t model, const float place[3], std::string* error);
// One that has just come, whoever asked for it: held where it is, met by nothing, not to be hurt and not drawn.
void AsItComes(const natives::Entity& entity);
// ... and out of the game, let go of whom it is fastened to first.
void TakeOut(natives::Entity* entity);
// Every tick, after spawn::Step.
void Step();
// Whether this object is one of them. For any thread.
bool Owns(const natives::Entity& object);
// All of them out of the game now; what cannot be taken out is written to `left`. Not on the script thread.
void RemoveAllNow(std::vector<LeftEntity>* left);
// A thrown weapon or a launcher's round shown along its recorded flight path (plugin/director.cpp).
struct ThrownPose {
  uint64_t key = 0;         // unique per (actor item_id, shot.frame)
  uint32_t weapon = 0;      // weapon hash
  bool round = false;       // of a launcher: made by `ammo`, never by the weapon, which would show a flying launcher
  uint32_t ammo = 0;        // 0 while the game has not said it
  bool visible = false;     // true inside the flight window; false while pre-spawned or after the blast
  float at[3] = {};
  float turn[3] = {};
};
// On the script thread: spawns, moves, hides and cleans up the film's flying thrown weapons. One that does not come, or goes again, is
// asked for twice more (core/weapon_thing.h AsksForOne), and what stands in the way is in the log, once for each weapon.
void KeepThrown(const std::vector<ThrownPose>& wanted);
// Script thread: the entity of a flying thrown weapon or round by its ThrownPose::key; invalid while not spawned.
natives::Entity ObjectOf(uint64_t key);
// Whether launchers' rounds are shown: `prop weapon rounds on|off`. For any thread.
bool Rounds();
// Whose guns on the back are shown: `prop weapon backs all|recorded|off`. For any thread.
BackGunsPlay BackGuns();
// `prop weapon ...`, its words from "prop" on. Not on the script thread.
std::string Command(const std::vector<std::string>& words);

}  // namespace gta6d::weapon_things
