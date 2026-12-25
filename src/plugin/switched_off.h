#pragma once

// The parts switched-off.txt keeps from being used (core/switched_off.h).

#include "core/switched_off.h"

namespace gta6d::switched_off {

// Once, before anything of the plugin's goes into the game: reads the file and says in the log what is off.
void Load();
// From any thread.
bool Is(SwitchedPart part);

}  // namespace gta6d::switched_off
