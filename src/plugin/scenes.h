#pragma once

// The game's scenes on a ped: its scenario animations (core/scene_list.h).
//
// A ped told to start a scenario plays its clips where it stands, the way the game's own people do
// (it sits down, dances, leans), until it is told to stop. That scenarios are the way to play the
// game's animations from outside its scripts, and the list of them, are Kerosene's
// (src/animations.cpp; see THIRD_PARTY_NOTICES.md). Play, Stop and Active call natives: on the
// game's script thread only.

#include <cstdint>
#include <string>
#include <vector>

#include "core/scene_list.h"
#include "plugin/natives.h"

namespace gta6d::scenes {

// Reads the list that came inside the plugin's file. Once, before anything else here.
void Init();
// Every scene, in the list's order. The same from Init on: read from any thread.
const std::vector<Scene>& All();
// A scene's scenario by its path; 0 for a path the list does not have.
uint32_t HashOf(const std::string& path);

// The ped leaves what it does and plays the scenario where it stands.
void Play(const natives::Entity& ped, uint32_t scenario);
// The ped leaves the scenario and stands still again.
void Stop(const natives::Entity& ped);
// The game says the ped is in a scenario.
bool Active(const natives::Entity& ped);

}  // namespace gta6d::scenes
