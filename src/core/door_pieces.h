#pragma once

// The leaves of doors that something drives through (core/world_doors.h DoorBreaks). The game's own door goes with the front it is part
// of, or stays on its joint: so the film has a leaf of its own fly in with what hit it, fall flat, slide and lie there. Where it is
// says the film's time alone: played, exported and rewound it is the same. Nothing here touches the game.

#include <vector>

#include "core/world_doors.h"

namespace gta6d {

inline constexpr double kLeafReady = 10.0;   // seconds before its door breaks it is asked for
inline constexpr double kLeafLies = 60.0;    // ... and after, until it goes

struct DoorLeafNow {
  bool wanted = false;      // the film has it now, also while its door is whole
  bool flies = false;       // its door is broken: it is seen
  float position[3] = {};   // its lowest point, as a prop's (core/scene_props.h); far below the ground while it is not seen
  float heading = 0;        // degrees
  float tilt[2] = {};
};
// The leaf of a door whose joint is at `at` and that faces `heading` (degrees, shut), `seconds` after it broke; `which` it is of those
// that break together, for no two fly alike.
DoorLeafNow DoorLeafAt(const DoorBreak& door, const float at[3], float heading, int which, double seconds);

// The front round doors that are broken in: pieces of its glass and frame burst from it with what hit it, tumble, come down and lie.
inline constexpr int kFrontPieces = 36;
struct Front {
  double frame = 0;         // the first of its doors breaks
  float middle[3] = {};     // on the ground, between its doors
  float along[2] = {1, 0};  // x and z, the way it runs
  float half = 0;           // metres from the middle to either end
  float push[3] = {};
};
struct FrontDoor {
  double frame = 0;
  float at[3] = {};
  float heading = 0;
  float push[3] = {};
};
// Doors within a second and eight metres of each other, hit hard enough to break what is round them, are one front.
std::vector<Front> FrontsOf(const std::vector<FrontDoor>& doors, int fps);
// Where piece `which` is `seconds` after its front broke; the farther from the middle, the later it goes.
DoorLeafNow FrontPieceAt(const Front& front, int which, double seconds);

}  // namespace gta6d
