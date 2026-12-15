#pragma once

// The game's scenes: its scenario animations (GTA VI), as the animation browser lists them.
//
// The game plays its ambient and character animations through scenarios: a ped told to start one
// by its hash plays that scenario's clips (it sits down, dances, leans on a wall) until it is told
// to stop. The list is data/scenarios.txt, one scenario a line:
//
//     <group>|0x<hash>|<name>
//
// and a scene's name in the film and in the browser is "Scenes/<group>/<name>" (core/anim_names.h
// IsScenePath).

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

struct Scene {
  uint32_t hash = 0;       // the scenario's, as the game's natives take it
  std::string group;       // "Dance"
  std::string name;        // "Stand Dance Techno Med (Female, Male)"
  std::string path;        // "Scenes/Dance/Stand Dance Techno Med (Female, Male)"
};

// Reads the list. Lines that are empty, begin with '#' or do not have the three parts are left out,
// and so is a scenario whose path the list already has.
std::vector<Scene> ParseScenes(std::string_view text);
// The scene of that path; null for a path the list does not have.
const Scene* FindScene(const std::vector<Scene>& scenes, const std::string& path);

}  // namespace gta6d
