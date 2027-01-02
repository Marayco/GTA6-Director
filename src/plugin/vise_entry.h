#pragma once
#include <cstdint>

namespace gta6d::vise_entry {

struct Target { uintptr_t base; uint64_t size; uint32_t timestamp; };
Target TargetImage();

// Director's row in the game's pause menu goes, when VISE put it there: this copy does not serve, or no longer.
void TakeRowOut();

}  // namespace gta6d::vise_entry
