#pragma once

// Has the game break one of the world's doors off its joint, as something that drives through it does, and makes it whole again. All of
// it on the game's script thread. When: core/world_doors.h DoorBreaks.

#include <cstdint>
#include <vector>

#include "core/scene_props.h"
#include "core/world_doors.h"
#include "plugin/natives.h"
#include "plugin/world_doors.h"

namespace gta6d::door_breaks {

// What Break does of all it can, a bit each: for a trial only (`film doors <bits>`).
enum How : uint32_t {
  kMayBreak = 1,    // nothing keeps it from breaking
  kGlass = 2,       // its panes
  kPieces = 4,      // each of its pieces is damaged
  kThrown = 8,      // and pushed the way the vehicle went
  kEasily = 16,     // it breaks at less
  kLoose = 32,      // it is told to be moved by the game's physics
};
void Do(uint32_t how);
uint32_t Does();

// Once, as the film gets there. False when the game has no object for it just now: ask again.
bool Break(const world_doors::Door& door, const DoorWanted& wanted);
// Right before a door breaks (~0.08 s lead): cracks intact panes and pops an initial glass/dust puff so the
// intact-to-rubble facade swap never snaps cleanly in a single frame.
bool PreCrack(const world_doors::Door& door, const DoorWanted& wanted);
// One that broke or was pre-cracked in the film, whose playhead is before that again or which is closed. False when it is not there.
bool Mend(uint64_t id);
bool Broken(uint64_t id);
bool PreCracked(uint64_t id);
// All that are broken or pre-cracked.
std::vector<uint64_t> All();

// A leaf of its own that flies in the place of one that breaks (core/door_pieces.h): what the game's door is and how it stands shut, kept
// from the first look at it there on, for its object goes with the front.
struct Leaf {
  uint64_t model = 0;
  float at[3] = {};    // its joint, the director's space
  float heading = 0;   // degrees
};
void Know(const world_doors::Door& door);
const Leaf* LeafOf(uint64_t id);
// The panes of a leaf that flies, pushed the way it goes, once for `item`; when `bursts` is true also fires impact glass and dust effects.
bool Shatter(int item, const natives::Entity& leaf, const float at[3], float heading, const float tilt[2],
             const PropBox* box, const float push[3], bool bursts);
void Whole(int item);

}  // namespace gta6d::door_breaks
