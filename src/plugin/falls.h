#pragma once

// Those who fall dead, kept from being flung away in the frames of a standing world (core/fall_motion.h).

#include "plugin/natives.h"

namespace gta6d::falls {

void Init();
// Somebody who is killed now. The script thread's.
void Begin(const natives::Entity& ped);

}  // namespace gta6d::falls
