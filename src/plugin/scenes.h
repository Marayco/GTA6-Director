#pragma once

// The game's scenes on a ped: its scenario animations (core/scene_list.h).
//
// A ped told to start a scenario plays its clips where it stands, the way the game's own people do
// (it sits down, dances, leans), until it is told to stop. That scenarios are the way to play the
// game's animations from outside its scripts, and the list of them, are Kerosene's
// (src/animations.cpp; see THIRD_PARTY_NOTICES.md). Play, Stop, Active and HasTask call natives: on the
// game's script thread only.

#include <cstdint>
#include <string>
#include <vector>

#include "core/duo_list.h"
#include "core/scene_list.h"
#include "plugin/natives.h"

namespace gta6d::scenes {

// Reads the list that came inside the plugin's file. Once, before anything else here.
void Init();
// Every scene, in the list's order. The same from Init on: read from any thread.
const std::vector<Scene>& All();
// The scenes for two (core/duo_list.h; data/duos.txt came inside the plugin's file too): the pairs
// whose two scenes the list has. The same from Init on.
const std::vector<Duo>& Duos();
// A scene's scenario by its path; 0 for a path the list does not have.
uint32_t HashOf(const std::string& path);
// A scenario's name in the list ("Sofa Interested Left (Female, Male)"); empty for one it does not have.
const std::string& NameOf(uint32_t scenario);

// The ped leaves what it does and plays the scenario where it stands: with its way in (`enter`, as Kerosene's
// animations.cpp offers it), or straight into it. `leave_ms`: the game's time after which the ped leaves it by its own
// way out (a scene clip's ease out, core/scene_ease.h; as Kerosene's lab gives a scenario a time); below 0, never.
void Play(const natives::Entity& ped, uint32_t scenario, bool enter = true, int leave_ms = -1);
// The ped leaves what it does and plays the scenario at a place (the director's space; a seat's top
// for a scene made for a seat: the game puts the ped's middle there), facing `heading` (radians).
void PlayAt(const natives::Entity& ped, uint32_t scenario, const float place[3], float heading);
// The ped leaves the scenario and stands still again.
void Stop(const natives::Entity& ped);
// The game says the ped is in a scenario.
bool Active(const natives::Entity& ped);
// The ped has a scenario's task: on its way in, or in it (a tell the game dropped leaves none).
bool HasTask(const natives::Entity& ped);
// What the game is seen to make the ped do instead, for the log: "ragdoll", "fleeing" or "nothing seen".
std::string Doing(const natives::Entity& ped);

}  // namespace gta6d::scenes
