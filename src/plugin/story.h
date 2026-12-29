#pragma once

// How much somebody around the person belongs to the game's story (core/story.h): by the names of the plugin's own list of the game's
// people (plugin/cast_list.h), and by what the game says of them.

#include <cstdint>

#include "core/story.h"
#include "plugin/natives.h"

namespace gta6d::story {

// By the key of their model alone (core/model_key.h). Any thread.
int OfModel(uint64_t model);
// On the script thread only: natives.
struct Read {
  int level = kOfTheStreet;
  uint32_t population = 0;   // for the log, as long as nobody has measured it (core/story.h kScriptsOwnCount)
  uint32_t script = 0;
};
Read Of(const natives::Entity& ped, uint64_t model);
// Its level, which asks the game nothing while the models alone say it.
int LevelOf(const natives::Entity& ped, uint64_t model);

}  // namespace gta6d::story
