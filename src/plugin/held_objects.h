#pragma once

// What somebody has in their hands, for a recording: the game's own objects that are fastened to a bone of a hand, and how
// each sits on it (core/held_things.h), just as the game has it (plugin/pools.h).
//
// On the script thread.

#include <vector>

#include "core/held_things.h"
#include "plugin/body_rig.h"

namespace gta6d::held_objects {

// Of somebody whose skeleton is read. False when it could not be told what is in the hands, which is not the same as
// nothing. `elsewhere`: how many things are fastened to other bones of theirs, and `on_bone` one of those.
bool In(const body_rig::Rig& rig, std::vector<HeldThing>* out, int* elsewhere, int* on_bone);

}  // namespace gta6d::held_objects
