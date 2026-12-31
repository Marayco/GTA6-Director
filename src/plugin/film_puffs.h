#pragma once

// The film's own smoke and dust (core/puffs.h) by the game's effects. On the script thread.

#include <string>
#include <vector>

#include "core/puffs.h"
#include "plugin/natives.h"

namespace gta6d::film_puffs {

// Those there now; one that is not among them any more gives no more smoke, and what it gave thins out.
void Keep(const std::vector<Puff>& wanted);
void Clear();
// An effect of the game once, at a thing of the film (and optionally offset in its local axes): false while the game loads its effects.
bool Once(const char* effect, const natives::Entity& at, float scale);
bool OnceAt(const char* effect, const natives::Entity& at, const float offset[3], float scale);
// For a trial: `effect loop|once <name> <x> <y> <z> [<scale>]` | `effect off`: whether the game has it.
std::string Try(const std::string& name, const float at[3], float scale, bool once);

}  // namespace gta6d::film_puffs
