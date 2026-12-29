#pragma once

// What somebody has in their hands and on them, for a recording: the game's own objects that are fastened to a bone of theirs, and
// how each sits on it (core/held_things.h), just as the game has it (plugin/pools.h). Which of it all a recording keeps is
// core/worn_things.h's.
//
// On the script thread.

#include <vector>

#include "core/worn_things.h"
#include "plugin/body_rig.h"

namespace gta6d::held_objects {

// Of somebody whose skeleton is read, those that are shown. False when nothing could be read, which is not the same as nothing. A
// bone may have no id: such a thing has none either, and cannot be kept (core/worn_things.h HandsTold).
bool On(const body_rig::Rig& rig, std::vector<FastenedThing>* out);

}  // namespace gta6d::held_objects
